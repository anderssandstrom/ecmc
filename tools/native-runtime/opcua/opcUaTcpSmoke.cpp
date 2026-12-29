#include "opcUaScalar.h"
#include "opcUaLimits.h"
#include <open62541/client_subscriptions.h>
#include "ecmcNativePort.h"
#include "ecmcConfigInterpreter.h"
#include "../core/nativeYamlConfig.h"
#include <fstream>
#include "ecmcCom.h"
#include "ecmcCmdParser.h"
#include "ecmcPLC.h"
#include "ecmcMainThread.h"
#include <open62541/client.h>
#include <open62541/client_config_default.h>
#include <open62541/client_highlevel.h>
#include <open62541/server_config_default.h>
#include <atomic>
#include <chrono>
#include <thread>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <cmath>

static int run(const char *path, const char *axisConfig) {
  auto *port = new ecmcNativePort;
  if (ecmcInit(port)) return 1;
  ecmcOutputBufferType output{};
  output.bufferSize = sizeof(output.buffer);
  for (const char *cfg : {"Cfg.CreateStorage(1,4,0)", "Cfg.ClearStorage(1)",
                          "Cfg.CreateStorage(2,4,1)", "Cfg.ClearStorage(2)",
                          "Cfg.CreateStorage(3,4,2)", "Cfg.ClearStorage(3)"}) {
    output = {};
    output.bufferSize = sizeof(output.buffer);
    if (ecmcCmdParser(cfg, std::strlen(cfg), &output) ||
        std::strncmp(output.buffer, "OK", 2)) return 58;
  }
  output = {};
  output.bufferSize = sizeof(output.buffer);
  const char *cmd = "Cfg.CreatePLC(0)";
  if (ecmcCmdParser(cmd, std::strlen(cmd), &output) || std::strncmp(output.buffer, "OK", 2)) return 2;
  output = {};
  output.bufferSize = sizeof(output.buffer);
  cmd = "Cfg.CreateAxis(1,2)";
  const std::string configPath = axisConfig ? axisConfig : "";
  if (configPath.size() >= 5 && configPath.substr(configPath.size()-5) == ".yaml") {
    try {
      const auto error = ecmcNativeConfig::configure(ecmcNativeConfig::loadYaml(configPath));
      if (!error.empty()) { std::fprintf(stderr, "%s\n", error.c_str()); return 31; }
    } catch (const std::exception &error) {
      std::fprintf(stderr, "%s\n", error.what()); return 31;
    }
  } else if (axisConfig) {
    std::ifstream input(axisConfig);
    if (!input) return 31;
    ecmcConfigInterpreter interpreter;
    std::string line;
    unsigned number = 0;
    while (std::getline(input, line)) {
      ++number;
      const auto result = interpreter.statement(line);
      if (result.status) {
        std::fprintf(stderr, "ECB axis config line %u: %s: %s\n",
                     number, line.c_str(), result.response.c_str());
        return 31;
      }
    }
    if (input.bad()) return 31;
  } else if (ecmcCmdParser(cmd, std::strlen(cmd), &output) ||
             std::strncmp(output.buffer, "OK", 2)) return 31;
  // Hardware-free virtual axis: explicitly configure simulated limit sources.
  for (const char *cfg : {"Cfg.SetAxisLimitSwitchBwdPLCOverride(1,1)",
                          "Cfg.SetAxisLimitSwitchFwdPLCOverride(1,1)",
                          "Cfg.SetAxisHomeSwitchPLCOverride(1,1)",
                          "Cfg.SetAxisEncSourceType(1,1)",
                          "Cfg.SetAxisAllowCommandsFromPLC(1,1)",
                          "Cfg.SetAxisMonPosLagTol(1,0.02)",
                          "Cfg.SetAxisMonPosLagTime(1,100)"}) {
    output = {};
    output.bufferSize = sizeof(output.buffer);
    if (ecmcCmdParser(cfg, std::strlen(cfg), &output) ||
        std::strncmp(output.buffer, "OK", 2)) return 36;
  }
  std::string fixturePath(path);
  char limits[] = "ax1.mon.lowlim:=global.buffer[0]>=0; ax1.mon.highlim:=global.buffer[0]>=0; ax1.enc.actpos:=ax1.traj.setpos; ds1.append:=123; ds2.append:=static.counter; ds3.append:=static.counter;";
  if (loadPLCFile(0, fixturePath.data()) || appendPLCExpr(0, limits) || compilePLCExpr(0) || setPLCEnable(0, 1) ||
      setPLCStartAfterEpics(0, 1)) return 3;
  // Explicit read-only fixture; PLC counter itself is writable by design.
  double readOnlyFixture = 42;
  auto *fixture = port->add("test.readonly", reinterpret_cast<uint8_t *>(&readOnlyFixture),
                            sizeof(readOnlyFixture), ECMC_EC_F64);
  if (!fixture) return 20;
  fixture->setAllowWriteToEcmc(false);
  UA_Server *server = UA_Server_new();
  if (!server) return 4;
  auto *cfg = UA_Server_getConfig(server);
  ecmcOpcUaApplyLimits(*cfg);
  UA_Array_delete(cfg->serverUrls, cfg->serverUrlsSize, &UA_TYPES[UA_TYPES_STRING]);
  cfg->serverUrls = static_cast<UA_String *>(UA_Array_new(1, &UA_TYPES[UA_TYPES_STRING]));
  cfg->serverUrlsSize = cfg->serverUrls ? 1 : 0;
  if (!cfg->serverUrls) { UA_Server_delete(server); return 4; }
  cfg->serverUrls[0] = UA_STRING_ALLOC("opc.tcp://127.0.0.1:48481");
  const auto ns = UA_Server_addNamespace(server, "urn:ecmc");
  size_t added = 0;
  if (ecmcOpcUaDiscoverScalars(server, ns, *port, added) || !added) {
    UA_Server_delete(server); return 5;
  }
  ecmcNotifyIocRunning();
  if (setAppMode(1)) { UA_Server_delete(server); return 6; }
  if (UA_Server_run_startup(server)) { setAppMode(0); UA_Server_delete(server); return 7; }
  std::atomic<bool> stop{false};
  std::thread worker([&] { while (!stop.load()) UA_Server_run_iterate(server, true); });
  UA_Client *client = UA_Client_new();
  int result = 0;
  if (!client) result = 8;
  else {
    UA_ClientConfig_setDefault(UA_Client_getConfig(client));
    UA_Client_getConfig(client)->timeout = 2000;
    if (UA_Client_connect(client, "opc.tcp://127.0.0.1:48481")) result = 9;
    else {
      UA_UInt16 clientNs = 0;
      UA_String uri = UA_STRING(const_cast<char *>("urn:ecmc"));
      if (UA_Client_NamespaceGetIndex(client, &uri, &clientNs)) result = 10;
      // Browse the root and require the generated PLC folder.
      UA_BrowseRequest request;
      UA_BrowseRequest_init(&request);
      UA_BrowseDescription desc;
      UA_BrowseDescription_init(&desc);
      desc.nodeId = UA_NODEID_NUMERIC(0, UA_NS0ID_OBJECTSFOLDER);
      desc.browseDirection = UA_BROWSEDIRECTION_FORWARD;
      desc.resultMask = UA_BROWSERESULTMASK_ALL;
      request.nodesToBrowse = &desc;
      request.nodesToBrowseSize = 1;
      auto response = UA_Client_Service_browse(client, request);
      bool found = false;
      UA_String plcs = UA_STRING(const_cast<char *>("plcs"));
      if (response.responseHeader.serviceResult == UA_STATUSCODE_GOOD && response.resultsSize == 1) {
        const auto &browse = response.results[0];
        for (size_t i = 0; i < browse.referencesSize; ++i) {
          const auto &ref = browse.references[i];
          if (ref.browseName.namespaceIndex == clientNs && UA_String_equal(&ref.browseName.name, &plcs)) found = true;
        }
      }
      UA_BrowseResponse_clear(&response);
      if (!result && !found) result = 17;
      char name[] = "plcs.plc0.static.counter";
      auto id = UA_NODEID_STRING(clientNs, name);
      auto read = [&](double &out) {
        UA_Variant v;
        UA_Variant_init(&v);
        auto status = UA_Client_readValueAttribute(client, id, &v);
        bool ok = !status && UA_Variant_hasScalarType(&v, &UA_TYPES[UA_TYPES_DOUBLE]);
        if (ok) out = *static_cast<UA_Double *>(v.data);
        UA_Variant_clear(&v);
        return ok;
      };
      double before = 0, after = 0;
      if (!result && !read(before)) result = 11;
      const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(6);
      while (!result && after <= before && std::chrono::steady_clock::now() < deadline) {
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        if (!read(after)) result = 12;
      }
      if (!result && after <= before) result = 13;
      UA_Variant v;
      UA_Variant_init(&v);
      UA_Double requested = -100;
      UA_Variant_setScalar(&v, &requested, &UA_TYPES[UA_TYPES_DOUBLE]);
      if (!result && UA_Client_writeValueAttribute(client, id, &v) != UA_STATUSCODE_GOOD) result = 14;
      char roName[] = "test.readonly";
      auto roId = UA_NODEID_STRING(clientNs, roName);
      if (!result && UA_Client_writeValueAttribute(client, roId, &v) == UA_STATUSCODE_GOOD) result = 21;
      char weightsName[] = "plcs.plc0.static.weights";
      char bufferName[] = "plcs.global.buffer";
      auto weightsId = UA_NODEID_STRING(clientNs, weightsName);
      auto bufferId = UA_NODEID_STRING(clientNs, bufferName);
      auto arrayEquals = [&](UA_NodeId node, double a, double b, double c) {
        UA_Variant value;
        UA_Variant_init(&value);
        auto status = UA_Client_readValueAttribute(client, node, &value);
        bool ok = !status && UA_Variant_hasArrayType(&value, &UA_TYPES[UA_TYPES_DOUBLE]) &&
                  value.arrayLength == 3;
        if (ok) {
          auto *d = static_cast<UA_Double *>(value.data);
          ok = d[0] == a && d[1] == b && d[2] == c;
        }
        UA_Variant_clear(&value);
        return ok;
      };
      if (!result && !arrayEquals(weightsId, 1, 2, 3)) result = 22;
      if (!result && !arrayEquals(bufferId, 5, 22, 5)) result = 23;
      UA_Double weights[] = {4, 5, 6};
      UA_Variant_setArray(&v, weights, 3, &UA_TYPES[UA_TYPES_DOUBLE]);
      if (!result && UA_Client_writeValueAttribute(client, weightsId, &v)) result = 24;
      const auto vectorDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);
      while (!result && !arrayEquals(bufferId, 5, 40, 5)) {
        if (std::chrono::steady_clock::now() >= vectorDeadline) { result = 25; break; }
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
      }
      UA_Double buffer[] = {7, 40, 9};
      UA_Variant_setArray(&v, buffer, 3, &UA_TYPES[UA_TYPES_DOUBLE]);
      if (!result && UA_Client_writeValueAttribute(client, bufferId, &v)) result = 26;
      if (!result && !arrayEquals(bufferId, 7, 40, 9)) result = 27;
      UA_Variant_setArray(&v, weights, 2, &UA_TYPES[UA_TYPES_DOUBLE]);
      if (!result && !UA_Client_writeValueAttribute(client, weightsId, &v)) result = 28;
      if (!result && !arrayEquals(weightsId, 4, 5, 6)) result = 29;
      // Exercise the real axis registry and command callbacks over TCP.
      auto axisRead = [&](const char *name, const UA_DataType *type, void *out) {
        UA_Variant value;
        UA_Variant_init(&value);
        auto node = UA_NODEID_STRING(clientNs, const_cast<char *>(name));
        const auto status = UA_Client_readValueAttribute(client, node, &value);
        const bool ok = !status && UA_Variant_hasScalarType(&value, type);
        if (ok) std::memcpy(out, value.data, type->memSize);
        UA_Variant_clear(&value);
        return ok;
      };
      auto axisWrite = [&](const char *name, const UA_DataType *type, void *data) {
        UA_Variant value;
        UA_Variant_init(&value);
        UA_Variant_setScalar(&value, data, type);
        return UA_Client_writeValueAttribute(client,
            UA_NODEID_STRING(clientNs, const_cast<char *>(name)), &value);
      };
      UA_Double pos = 0, target = 2.5, velocity = 1.0, ramp = 10.0, actual = 0;
      UA_UInt32 statusWord = 0;
      UA_Int32 error = 0, command = 3, readCommand = 0;
      const auto *f64 = &UA_TYPES[UA_TYPES_DOUBLE];
      const auto *i32 = &UA_TYPES[UA_TYPES_INT32];
      if (!result && (!axisRead("ax1.actpos", f64, &pos) ||
                      !axisRead("ax1.status", &UA_TYPES[UA_TYPES_UINT32], &statusWord) ||
                      !axisRead("ax1.errorid", i32, &error))) result = 32;
      if (!result && (axisWrite("ax1.actpos", f64, &target) == UA_STATUSCODE_GOOD ||
                      axisWrite("ax1.errorid", i32, &command) == UA_STATUSCODE_GOOD)) result = 33;
      if (!result && (axisWrite("ax1.acc", f64, &ramp) ||
                      axisWrite("ax1.dec", f64, &ramp) ||
                      axisWrite("ax1.targvelo", f64, &velocity) ||
                      axisWrite("ax1.targpos", f64, &target) ||
                      axisWrite("ax1.command", i32, &command))) result = 34;
      if (!result && (!axisRead("ax1.targpos", f64, &actual) || actual != target ||
                      !axisRead("ax1.command", i32, &readCommand) || readCommand != command)) result = 35;
      // Preserve the existing control word options when issuing commands.
      UA_Int32 control = 0;
      if (!result && !axisRead("ax1.control", i32, &control)) result = 37;
      auto waitAxis = [&](auto predicate, int timeoutMs) {
        const auto until = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
        do {
          if (!axisRead("ax1.status", &UA_TYPES[UA_TYPES_UINT32], &statusWord) ||
              !axisRead("ax1.setpos", f64, &pos) ||
              !axisRead("ax1.errorid", i32, &error) || error) return false;
          if (predicate()) return true;
          std::this_thread::sleep_for(std::chrono::milliseconds(20));
        } while (std::chrono::steady_clock::now() < until);
        return false;
      };
      control = (control & ~15) | 1;
      if (!result && (axisWrite("ax1.control", i32, &control) ||
                      !waitAxis([&] { return (statusWord & 2u) != 0; }, 2000))) result = 38;
      control |= 2;
      if (!result && (axisWrite("ax1.control", i32, &control) ||
                      !waitAxis([&] { return (statusWord & 8u) != 0; }, 1000) ||
                      !waitAxis([&] { return !(statusWord & 8u) && std::abs(pos-target)<1e-6; }, 5000))) result = 39;
      // Check the simulated encoder independently of the trajectory.
      auto settled = [&](double expected) {
        return !(statusWord & 8u) && std::abs(pos - expected) < 1e-6 &&
               axisRead("ax1.actpos", f64, &actual) &&
               std::abs(actual - expected) < 0.002;
      };
      if (!result && !waitAxis([&] { return settled(2.5); }, 2000)) result = 41;
      // Relative moves require a fresh execute edge for each command.
      auto relative = [&](double distance, double expected) {
        control &= ~2;
        command = 2;
        return !axisWrite("ax1.control", i32, &control) &&
               !axisWrite("ax1.command", i32, &command) &&
               !axisWrite("ax1.targpos", f64, &distance) &&
               ((control |= 2), !axisWrite("ax1.control", i32, &control)) &&
               waitAxis([&] { return (statusWord & 8u) != 0; }, 1000) &&
               waitAxis([&] { return settled(expected); }, 4000);
      };
      if (!result && !relative(0.5, 3.0)) result = 42;
      if (!result && !relative(-0.75, 2.25)) result = 43;
      // Exercise continuous velocity motion and a controlled stop.
      if (!result) {
        control &= ~2;
        command = 1;
        velocity = 0.5;
        const double startPos = pos;
        if (axisWrite("ax1.control", i32, &control) ||
            axisWrite("ax1.command", i32, &command) ||
            axisWrite("ax1.targvelo", f64, &velocity)) result = 44;
        control |= 2;
        if (!result && (axisWrite("ax1.control", i32, &control) ||
            !waitAxis([&] { return (statusWord & 8u) && pos > startPos + 0.1; }, 3000)))
          result = 45;
        const double stopRequestPos = pos;
        control = (control & ~2) | 4;
        if (!result && (axisWrite("ax1.control", i32, &control) ||
            !waitAxis([&] {
              double actualVelocity = 0;
              return !(statusWord & 8u) &&
                     axisRead("ax1.actvel", f64, &actualVelocity) &&
                     std::abs(actualVelocity) < 1e-3;
            }, 3000))) result = 46;
        if (!result) {
          const double stoppedPos = pos;
          // Allow communication and PLC feedback latency in the stopping bound.
          if (stoppedPos < stopRequestPos || stoppedPos - stopRequestPos > 0.25 ||
              !(statusWord & 2u) || !waitAxis([&] { return settled(stoppedPos); }, 2000)) result = 47;
          std::this_thread::sleep_for(std::chrono::milliseconds(100));
          if (!result && (!axisRead("ax1.setpos", f64, &pos) ||
                          std::abs(pos - stoppedPos) > 1e-6)) result = 48;
        }
      }
      control &= ~15;
      if (!result && (axisWrite("ax1.control", i32, &control) ||
                      !waitAxis([&] { return !(statusWord & 2u); }, 2000))) result = 40;
      // Disabled motion requests are intentionally ignored by the core,
      // not necessarily rejected at the transport layer.
      if (!result) {
        const double disabledPos = pos;
        command = 3;
        target = disabledPos + 1.0;
        control |= 2;
        if (axisWrite("ax1.command", i32, &command) ||
            axisWrite("ax1.targpos", f64, &target)) result = 49;
        if (!result) {
          axisWrite("ax1.control", i32, &control);
          for (int i = 0; i < 10 && !result; ++i) {
            if (!axisRead("ax1.status", &UA_TYPES[UA_TYPES_UINT32], &statusWord) ||
                !axisRead("ax1.setpos", f64, &pos) ||
                (statusWord & (2u | 8u)) || std::abs(pos - disabledPos) > 1e-6)
              result = 50;
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
          }
        }
        // Reset must be accepted while disabled, without enabling motion.
        control = (control & ~15) | 8;
        if (!result && (axisWrite("ax1.control", i32, &control) ||
            !waitAxis([&] { return !(statusWord & (2u | 8u)); }, 2000))) result = 51;
        control &= ~15;
        if (!result && axisWrite("ax1.control", i32, &control)) result = 52;
      }
      // Inject a real monitor fault through the existing PLC vector.
      if (!result) {
        auto setLimitsHealthy = [&](bool healthy) {
          UA_Double values[] = {healthy ? 7.0 : -1.0, 40.0, 9.0};
          UA_Variant value;
          UA_Variant_init(&value);
          UA_Variant_setArray(&value, values, 3, f64);
          return UA_Client_writeValueAttribute(client, bufferId, &value) == UA_STATUSCODE_GOOD;
        };
        auto waitFault = [&](bool fault) {
          const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
          do {
            if (!axisRead("ax1.errorid", i32, &error)) return false;
            if (fault ? error == 0x14c10 : error == 0) return true;
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
          } while (std::chrono::steady_clock::now() < deadline);
          return false;
        };
        if (!setLimitsHealthy(false) || !waitFault(true)) result = 53;
        if (!setLimitsHealthy(true) && !result) result = 54;
        // Wait for both simulated limit inputs to recover before reset.
        if (!result) {
          const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
          do {
            if (!axisRead("ax1.status", &UA_TYPES[UA_TYPES_UINT32], &statusWord)) {
              result = 54; break;
            }
            if ((statusWord & 0xc0u) == 0xc0u) break;
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
          } while (std::chrono::steady_clock::now() < deadline);
          if ((statusWord & 0xc0u) != 0xc0u) result = 54;
        }
        control = (control & ~15) | 8;
        if (!result && (axisWrite("ax1.control", i32, &control) || !waitFault(false))) result = 55;
        control = (control & ~15) | 1;
        if (!result && (axisWrite("ax1.control", i32, &control) ||
            !waitAxis([&] { return (statusWord & 2u) != 0; }, 2000))) result = 56;
        control &= ~15;
        if (!result && (axisWrite("ax1.control", i32, &control) ||
            !waitAxis([&] { return !(statusWord & 2u); }, 2000))) result = 57;
      }
      if (result >= 37 && result <= 57)
        std::fprintf(stderr, "Axis motion failure: status=%u setpos=%g actpos=%g error=%d\n", statusWord, pos, actual, error);
      // Production data storage is filled by the cyclic PLC.
      if (!result) {
        UA_Int32 size = 0, index = 0;
        UA_UInt32 storageStatus = 0;
        if (!axisRead("ds1.size", i32, &size) || size != 4 ||
            !axisRead("ds1.index", i32, &index) || index != 4 ||
            !axisRead("ds1.status", &UA_TYPES[UA_TYPES_UINT32], &storageStatus) ||
            !(storageStatus & 1u)) result = 59;
        auto dsId = UA_NODEID_STRING(clientNs, const_cast<char *>("ds1.data"));
        auto checkStorage = [&](const double *expected) {
          UA_Variant value;
          UA_Variant_init(&value);
          const bool ok = !UA_Client_readValueAttribute(client, dsId, &value) &&
              UA_Variant_hasArrayType(&value, f64) && value.arrayLength == 4 &&
              std::memcmp(value.data, expected, 4 * sizeof(double)) == 0;
          UA_Variant_clear(&value);
          return ok;
        };
        const double initial[] = {123,123,123,123};
        if (!result && !checkStorage(initial)) result = 60;
        double replacement[] = {1,2,3,4};
        UA_Variant value;
        UA_Variant_init(&value);
        UA_Variant_setArray(&value, replacement, 4, f64);
        if (!result && (UA_Client_writeValueAttribute(client, dsId, &value) ||
                        !checkStorage(replacement))) result = 61;
        UA_Variant_setArray(&value, replacement, 3, f64);
        if (!result && (UA_Client_writeValueAttribute(client, dsId, &value) == UA_STATUSCODE_GOOD ||
                        !checkStorage(replacement))) result = 62;
        if (!result && (axisWrite("ds1.size", i32, &size) == UA_STATUSCODE_GOOD ||
                        axisWrite("ds1.status", &UA_TYPES[UA_TYPES_UINT32], &storageStatus) == UA_STATUSCODE_GOOD))
          result = 63;
      }
      // Ring storage exposes physical order; FIFO exposes chronological order.
      for (int storage = 2; storage <= 3 && !result; ++storage) {
        const std::string prefix = "ds" + std::to_string(storage);
        UA_UInt32 status = 0;
        if (!axisRead((prefix + ".status").c_str(), &UA_TYPES[UA_TYPES_UINT32], &status) ||
            !(status & 1u) || ((status >> 16) & 15u) != static_cast<unsigned>(storage - 1)) {
          result = 64; break;
        }
        const std::string name = prefix + ".data";
        auto node = UA_NODEID_STRING(clientNs, const_cast<char *>(name.c_str()));
        UA_Variant value;
        UA_Variant_init(&value);
        if (UA_Client_readValueAttribute(client, node, &value) ||
            !UA_Variant_hasArrayType(&value, f64) || value.arrayLength != 4) {
          result = 65;
        } else {
          const auto *samples = static_cast<const double *>(value.data);
          int wraps = 0;
          for (int k = 1; k < 4; ++k) {
            const double step = samples[k] - samples[k-1];
            if (storage == 2 && step == -3) ++wraps;
            else if (step != 1) result = 66;
          }
          if (wraps > 1) result = 66;
        }
        UA_Variant_clear(&value);
      }
      std::fprintf(stderr, "OPC UA PLC counter: %g -> %g\n", before, after);
#ifdef UA_ENABLE_SUBSCRIPTIONS
      auto subReq = UA_CreateSubscriptionRequest_default();
      subReq.requestedPublishingInterval = 1;
      auto sub = UA_Client_Subscriptions_create(client, subReq, nullptr, nullptr, nullptr);
      if (!result && (sub.responseHeader.serviceResult != UA_STATUSCODE_GOOD ||
                      sub.revisedPublishingInterval < 100.0)) result = 18;
      if (sub.responseHeader.serviceResult == UA_STATUSCODE_GOOD) {
        auto monReq = UA_MonitoredItemCreateRequest_default(id);
        monReq.requestedParameters.samplingInterval = 1;
        monReq.requestedParameters.queueSize = 100;
        auto mon = UA_Client_MonitoredItems_createDataChange(client, sub.subscriptionId,
            UA_TIMESTAMPSTORETURN_NEITHER, monReq, nullptr,
            [](UA_Client *, UA_UInt32, void *, UA_UInt32, void *, UA_DataValue *) {}, nullptr);
        if (!result && (mon.statusCode != UA_STATUSCODE_GOOD ||
                        mon.revisedSamplingInterval < 100.0 || mon.revisedQueueSize > 4)) result = 19;
        UA_MonitoredItemCreateResult_clear(&mon);
        UA_Client_Subscriptions_deleteSingle(client, sub.subscriptionId);
      }
      UA_CreateSubscriptionResponse_clear(&sub);
#endif
      UA_Client_disconnect(client);
    }
    UA_Client_delete(client);
  }
  stop.store(true);
  worker.join();
  if (UA_Server_run_shutdown(server) && !result) result = 15;
  UA_Server_delete(server);
  if (setAppMode(0) && !result) result = 16;
  return result;
}
int main(int argc, char **argv) {
  if (argc != 2 && argc != 3) return 30;
  const int result = run(argv[1], argc == 3 ? argv[2] : nullptr);
  if (result) std::fprintf(stderr, "OPC UA TCP smoke failed: %d\n", result);
  std::fflush(nullptr);
  std::_Exit(result);
}
