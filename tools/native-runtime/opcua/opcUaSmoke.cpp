#include "opcUaScalar.h"
#include "ecmcNativePort.h"
#include <cstdint>
#include <cstdio>

int main() {
  ecmcNativePort port;
  int32_t storage = -42;
  if (!port.add("test.scalar", reinterpret_cast<uint8_t *>(&storage),
                sizeof(storage), ECMC_EC_S32)) return 1;
  UA_Server *server = UA_Server_new();
  if (!server) return 2;
  const auto ns = UA_Server_addNamespace(server, "urn:ecmc:test");
  char name[] = "test.scalar";
  const auto id = UA_NODEID_STRING(ns, name);
  int result = 0;
  if (ecmcOpcUaAddScalar(server, ns, port, name) != UA_STATUSCODE_GOOD) result = 3;
  for (int32_t expected : {-42, 123}) {
    storage = expected;
    UA_Variant value;
    UA_Variant_init(&value);
    if (UA_Server_readValue(server, id, &value) != UA_STATUSCODE_GOOD ||
        !UA_Variant_hasScalarType(&value, &UA_TYPES[UA_TYPES_INT32]) ||
        *static_cast<UA_Int32 *>(value.data) != expected) result = 4;
    UA_Variant_clear(&value);
  }
  UA_Server_delete(server);
  if (result) std::fprintf(stderr, "OPC UA scalar smoke failed: %d\n", result);
  return result;
}
