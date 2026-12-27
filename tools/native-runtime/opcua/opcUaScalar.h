#pragma once
#include <open62541/server.h>
class ecmcNativePort;
// Server and port must outlive registered nodes. Call from non-RT context.
UA_StatusCode ecmcOpcUaAddScalar(UA_Server *, UA_UInt16, ecmcNativePort &, const char *, bool allowWrite = true);

// Configuration only; excludes aliases and unsupported types. On failure the
// server may contain a partial namespace; discard it before retrying.
UA_StatusCode ecmcOpcUaDiscoverScalars(UA_Server *, UA_UInt16, ecmcNativePort &, size_t &added, bool readOnly = false);
