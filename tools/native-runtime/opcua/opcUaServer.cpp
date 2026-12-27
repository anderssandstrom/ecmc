#include "opcUaServer.h"
#include "opcUaScalar.h"
#include "opcUaLimits.h"
#include <open62541/server_config_default.h>
#include <cstdio>

int ecmcOpcUaServe(ecmcNativePort &port, const volatile std::sig_atomic_t &stop, bool readOnly) {
  UA_Server *server = UA_Server_new();
  if (!server) return 1;
  auto *config = UA_Server_getConfig(server);
  ecmcOpcUaApplyLimits(*config);
  // Replace the default wildcard listener before startup.
  UA_Array_delete(config->serverUrls, config->serverUrlsSize, &UA_TYPES[UA_TYPES_STRING]);
  config->serverUrls = static_cast<UA_String *>(UA_Array_new(1, &UA_TYPES[UA_TYPES_STRING]));
  config->serverUrlsSize = config->serverUrls ? 1 : 0;
  if (!config->serverUrls) { UA_Server_delete(server); return 1; }
  config->serverUrls[0] = UA_STRING_ALLOC("opc.tcp://127.0.0.1:4840");
  if (!config->serverUrls[0].data) { UA_Server_delete(server); return 1; }
  const auto ns = UA_Server_addNamespace(server, "urn:ecmc");
  size_t added = 0;
  auto status = ecmcOpcUaDiscoverScalars(server, ns, port, added, readOnly);
  if (status == UA_STATUSCODE_GOOD) status = UA_Server_run_startup(server);
  if (status == UA_STATUSCODE_GOOD) {
    std::printf("OPC UA localhost:4840, %zu scalar nodes\n", added);
    std::fflush(stdout);
    while (!stop) UA_Server_run_iterate(server, true);
    status = UA_Server_run_shutdown(server);
  }
  UA_Server_delete(server);
  if (status != UA_STATUSCODE_GOOD)
    std::fprintf(stderr, "OPC UA failure: 0x%08x\n", static_cast<unsigned>(status));
  return status == UA_STATUSCODE_GOOD ? 0 : 1;
}
