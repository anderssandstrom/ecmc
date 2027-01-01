#include "ecmcNativePort.h"
#include "nativeAxisPlan.h"
#include "nativeMotorProfile.h"
#include "ecmcCom.h"
#include "ecmcCmdParser.h"
#include "ecmcConfigExecution.h"
#include "ecmcConfigInterpreter.h"
#include "ecmcMainThread.h"
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <string>
#include <chrono>
#include <thread>
#include <csignal>
static volatile std::sig_atomic_t stopRequested = 0;
static void stopHandler(int) { stopRequested = 1; }
#ifdef ECMC_ENABLE_OPCUA
#include "opcUaServer.h"
#endif

static bool isYaml(const std::string &filename) {
  const auto dot = filename.rfind('.');
  return dot != std::string::npos && (filename.substr(dot) == ".yaml" || filename.substr(dot) == ".yml");
}
static int run(const char *path, bool opcua, bool readOnly, bool check, const char *catalogPath = nullptr) {
  const std::string filename(path);
  const bool yaml = isYaml(filename);
  ecmcNativeConfig::System system;
  std::vector<std::string> busPlan;
  if (yaml) {
    try {
      system = ecmcNativeConfig::loadYaml(path);
      if (system.hasPhysicalAxes())
        throw std::runtime_error("Physical axis execution not implemented");
      if (catalogPath) {
        if (system.topology.empty()) throw std::runtime_error("No EtherCAT topology");
        const auto catalog = ecmcNativeConfig::loadCatalog(catalogPath);
        ecmcNativeConfig::resolveSignals(system, catalog);
        ecmcNativeConfig::requireExecutableBus(system.topology, catalog);
        busPlan = ecmcNativeConfig::planBus(system.topology, catalog);
        system.signals.clear(); // Declarations validated; no runtime consumers yet.
        system.topology.clear(); // Bus handled by the separately validated plan.
      } else if (!system.topology.empty()) {
        throw std::runtime_error("Physical EtherCAT configuration not implemented without --configure-bus");
      }
    }
    catch (const std::exception &error) { std::cerr << path << ": " << error.what() << '\n'; return 1; }
  }
  std::ifstream input(path);
  if (!input) { std::cerr << "Cannot open " << path << '\n'; return 1; }
  // Existing runtime workers and their port have process lifetime.
  auto *port = new ecmcNativePort;
  if (ecmcInit(port)) return 1;
  ecmcConfigInterpreter interpreter;
  bool running = false;
  std::string line;
  unsigned number = 0;
  int result = 0;
  if (yaml) {
    for (const auto &command : busPlan) {
      const auto execution = ecmcExecuteConfigCommand(command);
      if (execution.status) {
        std::cerr << command << ": " << execution.response << '\n';
        return 1;
      }
    }
    const auto error = ecmcNativeConfig::configure(system);
    if (!error.empty()) { std::cerr << error << '\n'; return 1; }
    if (check) return 0;
    ecmcNotifyIocRunning();
    result = setAppMode(1);
    running = result == 0;
  }
  while (!yaml && std::getline(input, line)) {
    ++number;
    const auto first = line.find_first_not_of(" \t\r");
    if (first == std::string::npos || line[first] == '#') continue;
    line = line.substr(first, line.find_last_not_of(" \t\r") - first + 1);
    if (line == "@start") {
      if (running) { result = 1; }
      else {
        ecmcNotifyIocRunning();
        result = setAppMode(1);
        running = result == 0;
      }
    } else if (line == "@stop") {
      if (!running) result = 1;
      else { result = setAppMode(0); if (!result) running = false; }
    } else if (running || line[0] == '@') {
      // First increment deliberately excludes live parser commands.
      result = 1;
    } else {
      if (line.compare(0, 8, "epicsEnv") == 0 ||
          line.compare(0, 10, "ecmcConfig") == 0 ||
          line.rfind("ecmcEpicsEnvSetCalc", 0) == 0 ||
          line.compare(0, 6, "ecmcIf") == 0 ||
          line.compare(0, 9, "ecmcEndIf") == 0 ||
          line.compare(0, 18, "ecmcLogBufferWrite") == 0 ||
          line.compare(0, 8, "ecmcExit") == 0 ||
          line.compare(0, 2, "${") == 0 ||
          line.compare(0, 2, "$(") == 0) {
        const auto execution = interpreter.statement(line);
        result = execution.status;
        if (!execution.response.empty()) std::cout << execution.response << '\n';
      } else if (line.find(';') == std::string::npos) {
        const auto execution = ecmcExecuteConfigCommand(line);
        result = execution.status;
        std::cout << execution.response << '\n';
      } else {
        // Preserve the existing restricted legacy batch path.
        ecmcOutputBufferType output{};
        output.bufferSize = sizeof(output.buffer);
        result = ecmcCmdParser(line.c_str(), line.size(), &output);
        std::cout << output.buffer << '\n';
        if (std::string(output.buffer).find("Error") == 0) result = 1;
      }
    }
    if (result) {
      std::cerr << path << ':' << number << ": command failed (" << result << "): " << line << '\n';
      break;
    }
  }
  if (input.bad()) result = 1;
#ifdef ECMC_ENABLE_OPCUA
  if (!result && opcua) {
    if (!running) {
      std::cerr << "OPC UA mode requires @start and no final @stop\n";
      result = 1;
    } else {
      result = ecmcOpcUaServe(*port, stopRequested, readOnly);
    }
  }
#endif
  if (!result && yaml && !opcua && running) {
    while (!stopRequested) std::this_thread::sleep_for(std::chrono::milliseconds(100));
  }
  if (running && setAppMode(0)) result = 1;
  return result ? 1 : 0;
}
int main(int argc, char **argv) {
  if ((argc == 5 || argc == 6) && std::string(argv[2]) == "--plan-axis-parameters" && isYaml(argv[1])) {
    try {
      const auto system = ecmcNativeConfig::loadYaml(argv[1], argv[4]);
      const auto hardware = ecmcNativeConfig::loadCatalog(argv[3]);
      ecmcNativeConfig::AxisProfileCatalog profiles;
      if (!std::filesystem::exists(std::filesystem::path(argv[4]) / "hwProfiles.index"))
        throw std::runtime_error("Expected existing ecmccfg hardware profile directory");
      {
        const auto devices = ecmcNativeConfig::indexDevices(system.topology);
        for (const auto &entry : system.axes) {
        if (!entry.hardware) continue;
        const auto axis = entry.physical();
          const auto address = ecmcNativeConfig::resolveDevice(devices, axis.device);
          const auto master = std::find_if(system.topology.begin(), system.topology.end(),
            [&address](const auto &m) { return m.id == address.master; });
          const auto &type = master->slaves.at(address.position).profile;
          if (!profiles.count(type))
            profiles.emplace(type, ecmcNativeConfig::resolveSharedAxisProfile(argv[4], type, axis.csp));
        }
      }
      const auto motors = argc == 6 ? ecmcNativeConfig::loadMotorCatalog(argv[5]) : ecmcNativeConfig::MotorCatalog{};
      if (argc == 6) ecmcNativeConfig::validateMotorBindings(system.topology, motors);
      ecmcNativeConfig::resolveSignals(system, hardware);
      std::vector<std::string> plan;
      for (const auto &entry : system.axes) {
        if (!entry.hardware) continue;
        const auto axis = entry.physical();
        const auto fragment = ecmcNativeConfig::planPhysicalAxisParameters(
          axis, system.topology, hardware, profiles, motors);
        plan.insert(plan.end(), fragment.begin(), fragment.end());
      }
      std::cout << "# Partial offline axis parameters; not a complete startup script\n";
      for (const auto &command : plan) std::cout << command << '\n';
      return 0;
    } catch (const std::exception &error) {
      std::cerr << "Axis planning failed: " << error.what() << '\n';
      return 1;
    }
  }
  if (argc == 5 && std::string(argv[2]) == "--validate-motors" && isYaml(argv[1])) {
    try {
      const auto system = ecmcNativeConfig::loadYaml(argv[1]);
      const auto hardware = ecmcNativeConfig::loadCatalog(argv[3]);
      const auto motors = ecmcNativeConfig::loadMotorCatalog(argv[4]);
      ecmcNativeConfig::validateProfiles(system.topology, hardware);
      ecmcNativeConfig::resolveSignals(system, hardware);
      ecmcNativeConfig::validateMotorBindings(system.topology, motors);
      for (const auto &master : system.topology)
        for (const auto &slave : master.slaves) {
          const auto bindings = ecmcNativeConfig::motorBindings(slave);
          for (const auto channel : ecmcNativeConfig::sdoChannels(hardware.at(slave.profile)))
            if (!bindings.count(channel))
              throw std::runtime_error("Missing mandatory motor profile: " + slave.name +
                                       " channel " + std::to_string(channel));
        }
      ecmcNativeConfig::planBus(system.topology, hardware, motors);
      std::cout << "Motor bindings validated (offline)\n";
      return 0;
    } catch (const std::exception &error) {
      std::cerr << "Motor validation failed: " << error.what() << '\n';
      return 1;
    }
  }
  // Deliberately return before creating the runtime port or requesting a master.
  if ((argc == 4 || argc == 5) && std::string(argv[2]) == "--plan-bus" && isYaml(argv[1])) {
    try {
      const auto system = ecmcNativeConfig::loadYaml(argv[1]);
      const auto catalog = ecmcNativeConfig::loadCatalog(argv[3]);
      ecmcNativeConfig::resolveSignals(system, catalog);
      const auto motors = argc == 5 ? ecmcNativeConfig::loadMotorCatalog(argv[4]) : ecmcNativeConfig::MotorCatalog{};
      const auto plan = ecmcNativeConfig::planBus(system.topology, catalog, motors);
      for (const auto &command : plan) std::cout << command << '\n';
      return 0;
    } catch (const std::exception &error) {
      std::cerr << "Bus planning failed: " << error.what() << '\n';
      return 1;
    }
  }
  const bool configureBus = argc == 4 && std::string(argv[2]) == "--configure-bus" && isYaml(argv[1]);
  const bool readOnly = argc == 3 && std::string(argv[2]) == "--opcua-read-only";
  const bool opcua = readOnly || (argc == 3 && std::string(argv[2]) == "--opcua");
  const bool check = argc == 3 && std::string(argv[2]) == "--check" && isYaml(argv[1]);
  if (argc != 2 && !opcua && !check && !configureBus) { std::cerr << "Usage: ecmc-native <script|system.yaml> [--opcua|--opcua-read-only|--check|--plan-bus catalog.yaml [motors]|--configure-bus catalog.yaml|--validate-motors hardware motors|--plan-axis-parameters hardware axes [motors]]\n"; return 2; }
#ifndef ECMC_ENABLE_OPCUA
  if (opcua) { std::cerr << "OPC UA not enabled at build time\n"; return 2; }
#endif
  if (opcua || isYaml(argv[1])) {
    std::signal(SIGINT, stopHandler);
    std::signal(SIGTERM, stopHandler);
  }
  const int result = run(argv[1], opcua, readOnly, check || configureBus, configureBus ? argv[3] : nullptr);
  std::cout.flush();
  std::cerr.flush();
  std::fflush(nullptr);
  std::_Exit(result);
}
