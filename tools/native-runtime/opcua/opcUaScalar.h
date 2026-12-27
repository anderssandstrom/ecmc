#pragma once
#include <open62541/server.h>
class ecmcNativePort;
// Server and port must outlive registered nodes. Call from non-RT context.
UA_StatusCode ecmcOpcUaAddScalar(UA_Server *, UA_UInt16, ecmcNativePort &, const char *);
