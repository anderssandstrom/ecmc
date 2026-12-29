#include "opcUaScalar.h"
#include "ecmcNativePort.h"
#include "ecmcEcMemMap.h"
#include <cstring>
#include <cstdint>
#include <cstdio>

int main() {
  ecmcNativePort port;
  int32_t storage = -42;
  if (!port.add("test.scalar", reinterpret_cast<uint8_t *>(&storage),
                sizeof(storage), ECMC_EC_S32)) return 1;
  double position = 1.25;
  float velocity = -0.5f;
  uint32_t array[2]{};
  if (!port.add("ax1.actpos", reinterpret_cast<uint8_t *>(&position), sizeof(position), ECMC_EC_F64) ||
      !port.add("ax1.actvel", reinterpret_cast<uint8_t *>(&velocity), sizeof(velocity), ECMC_EC_F32) ||
      !port.add("test.array", reinterpret_cast<uint8_t *>(array), sizeof(array), ECMC_EC_U32) ||
      port.addParamAlias("test.scalar", "test.alias")) return 1;
  port.find("test.array")->setAllowWriteToEcmc(true);
  UA_Server *server = UA_Server_new();
  if (!server) return 2;
  const auto ns = UA_Server_addNamespace(server, "urn:ecmc:test");
  char name[] = "test.scalar";
  const auto id = UA_NODEID_STRING(ns, name);
  int result = 0;
  size_t added = 0;
  if (ecmcOpcUaDiscoverScalars(server, ns, port, added) != UA_STATUSCODE_GOOD || added != 4) result = 3;
  char arrayName[] = "test.array";
  array[0] = 12; array[1] = 34;
  UA_Variant av;
  UA_Variant_init(&av);
  if (UA_Server_readValue(server, UA_NODEID_STRING(ns, arrayName), &av) ||
      av.type != &UA_TYPES[UA_TYPES_UINT32] || av.arrayLength != 2 ||
      static_cast<UA_UInt32 *>(av.data)[0] != 12 ||
      static_cast<UA_UInt32 *>(av.data)[1] != 34) result = 13;
  UA_Variant_clear(&av);
  UA_UInt32 replacement[] = {56, 78};
  UA_Variant_setArray(&av, replacement, 2, &UA_TYPES[UA_TYPES_UINT32]);
  if (UA_Server_writeValue(server, UA_NODEID_STRING(ns, arrayName), av) || array[0] != 56 || array[1] != 78) result = 14;
  UA_Variant_setArray(&av, replacement, 1, &UA_TYPES[UA_TYPES_UINT32]);
  if (UA_Server_writeValue(server, UA_NODEID_STRING(ns, arrayName), av) == UA_STATUSCODE_GOOD || array[0] != 56 || array[1] != 78) result = 15;
  port.find("test.array")->setAllowWriteToEcmc(false);
  UA_Variant_setArray(&av, replacement, 2, &UA_TYPES[UA_TYPES_UINT32]);
  if (UA_Server_writeValue(server, UA_NODEID_STRING(ns, arrayName), av) == UA_STATUSCODE_GOOD) result = 16;
  char posName[] = "ax1.actpos";
  char velName[] = "ax1.actvel";
  UA_Variant floating;
  UA_Variant_init(&floating);
  if (UA_Server_readValue(server, UA_NODEID_STRING(ns, posName), &floating) != UA_STATUSCODE_GOOD ||
      !UA_Variant_hasScalarType(&floating, &UA_TYPES[UA_TYPES_DOUBLE]) ||
      *static_cast<UA_Double *>(floating.data) != position) result = 5;
  UA_Variant_clear(&floating);
  if (UA_Server_readValue(server, UA_NODEID_STRING(ns, velName), &floating) != UA_STATUSCODE_GOOD ||
      !UA_Variant_hasScalarType(&floating, &UA_TYPES[UA_TYPES_FLOAT]) ||
      *static_cast<UA_Float *>(floating.data) != velocity) result = 6;
  UA_Variant_clear(&floating);
  for (int32_t expected : {-42, 123}) {
    storage = expected;
    UA_Variant value;
    UA_Variant_init(&value);
    if (UA_Server_readValue(server, id, &value) != UA_STATUSCODE_GOOD ||
        !UA_Variant_hasScalarType(&value, &UA_TYPES[UA_TYPES_INT32]) ||
        *static_cast<UA_Int32 *>(value.data) != expected) result = 4;
    UA_Variant_clear(&value);
  }
  int32_t writable = 5;
  auto *item = port.add("test.writable", reinterpret_cast<uint8_t *>(&writable), sizeof(writable), ECMC_EC_S32);
  if (!item) result = 7;
  else {
    item->setAllowWriteToEcmc(true);
    char writableName[] = "test.writable";
    auto writableId = UA_NODEID_STRING(ns, writableName);
    if (ecmcOpcUaAddScalar(server, ns, port, writableName, true)) result = 8;
    UA_Int32 requested = 17;
    UA_Variant v;
    UA_Variant_init(&v);
    UA_Variant_setScalar(&v, &requested, &UA_TYPES[UA_TYPES_INT32]);
    if (UA_Server_writeValue(server, writableId, v) || writable != 17) result = 9;
    item->setAllowWriteToEcmc(false);
    requested = 19;
    if (UA_Server_writeValue(server, writableId, v) == UA_STATUSCODE_GOOD || writable != 17) result = 10;
  }
  // Discovery must use the existing permission, not a second allowlist.
  UA_Server *automatic = UA_Server_new();
  if (!automatic || !item) result = 11;
  else {
    item->setAllowWriteToEcmc(true);
    auto autoNs = UA_Server_addNamespace(automatic, "urn:ecmc:auto");
    size_t count = 0;
    char writableName[] = "test.writable";
    UA_Int32 requested = 23;
    UA_Variant v;
    UA_Variant_init(&v);
    UA_Variant_setScalar(&v, &requested, &UA_TYPES[UA_TYPES_INT32]);
    if (ecmcOpcUaDiscoverScalars(automatic, autoNs, port, count) ||
        UA_Server_writeValue(automatic, UA_NODEID_STRING(autoNs, writableName), v) ||
        writable != 23) result = 12;
    UA_Server_delete(automatic);
  }
  // Real memory-map objects, without a physical EtherCAT domain.
  // Exercise the communication binding, not EtherCAT process-image timing.
  {
    ecmcEcMemMap input(&port, 0, 1, nullptr, nullptr, 4, EC_DIR_INPUT,
                       ECMC_EC_U8, "ec0.memmap.input");
    ecmcEcMemMap output(&port, 0, 1, nullptr, nullptr, 4, EC_DIR_OUTPUT,
                        ECMC_EC_U8, "ec0.memmap.output");
    uint8_t bytes[] = {0, 127, 128, 255};
    size_t written = 0;
    if (input.getErrorID() || output.getErrorID() ||
        input.write(bytes, sizeof(bytes), &written) || written != sizeof(bytes)) result = 17;
    char inName[] = "ec0.memmap.input", outName[] = "ec0.memmap.output";
    auto inId = UA_NODEID_STRING(ns, inName), outId = UA_NODEID_STRING(ns, outName);
    if (ecmcOpcUaAddScalar(server, ns, port, inName, true) ||
        ecmcOpcUaAddScalar(server, ns, port, outName, true)) result = 18;
    UA_Variant value;
    UA_Variant_init(&value);
    if (UA_Server_readValue(server, inId, &value) ||
        !UA_Variant_hasArrayType(&value, &UA_TYPES[UA_TYPES_BYTE]) ||
        value.arrayLength != 4 || std::memcmp(value.data, bytes, 4)) result = 19;
    UA_Variant_clear(&value);
    UA_Variant_setArray(&value, bytes, 4, &UA_TYPES[UA_TYPES_BYTE]);
    if (UA_Server_writeValue(server, inId, value) == UA_STATUSCODE_GOOD ||
        UA_Server_writeValue(server, outId, value)) result = 20;
    uint8_t actual[4]{};
    size_t read = 0;
    if (output.read(actual, 4, &read) || read != 4 ||
        std::memcmp(actual, bytes, 4)) result = 21;
    UA_Server_delete(server);
  }
  if (result) std::fprintf(stderr, "OPC UA scalar smoke failed: %d\n", result);
  return result;
}
