// Initial read-only OPC UA adapter. No RT callbacks are registered.
#include "ecmcNativePort.h"
#include "opcUaScalar.h"
#include <open62541/server.h>
#include <open62541/server_config_default.h>
#include <array>
#include <cstring>

namespace {
struct PortGuard {
  ecmcNativePort &port;
  bool locked;
  explicit PortGuard(ecmcNativePort &p): port(p), locked(p.lock()==ecmcBackendSuccess) {}
  ~PortGuard() { if (locked) port.unlock(); }
};
const UA_DataType *scalarType(ecmcEcDataType type) {
  switch(type) {
    case ECMC_EC_S8: return &UA_TYPES[UA_TYPES_SBYTE];
    case ECMC_EC_U8: return &UA_TYPES[UA_TYPES_BYTE];
    case ECMC_EC_S16: return &UA_TYPES[UA_TYPES_INT16];
    case ECMC_EC_U16: return &UA_TYPES[UA_TYPES_UINT16];
    case ECMC_EC_S32: return &UA_TYPES[UA_TYPES_INT32];
    case ECMC_EC_U32: return &UA_TYPES[UA_TYPES_UINT32];
    case ECMC_EC_S64: return &UA_TYPES[UA_TYPES_INT64];
    case ECMC_EC_U64: return &UA_TYPES[UA_TYPES_UINT64];
    case ECMC_EC_F32: return &UA_TYPES[UA_TYPES_FLOAT];
    case ECMC_EC_F64: return &UA_TYPES[UA_TYPES_DOUBLE];
    default: return nullptr;
  }
}
UA_StatusCode readScalar(UA_Server *, const UA_NodeId *, void *,
    const UA_NodeId *node, void *context, UA_Boolean,
    const UA_NumericRange *range, UA_DataValue *value) {
  if (range) return UA_STATUSCODE_BADINDEXRANGEINVALID;
  auto &port = *static_cast<ecmcNativePort *>(context);
  const auto &id = node->identifier.string;
  std::string name(reinterpret_cast<const char *>(id.data), id.length);
  alignas(8) std::array<uint8_t,8> bytes{};
  const UA_DataType *type = nullptr;
  {
    PortGuard guard(port);
    if (!guard.locked) return UA_STATUSCODE_BADRESOURCEUNAVAILABLE;
    auto *item = port.find(name.c_str());
    if (!item) return UA_STATUSCODE_BADNODEIDUNKNOWN;
    type = scalarType(item->getEcmcDataType());
    if (!type || item->getEcmcDataSize()!=type->memSize || item->getEcmcDataMaxSize()!=type->memSize ||
        item->readNative(bytes.data(), type->memSize))
      return UA_STATUSCODE_BADTYPEMISMATCH;
  }
  // Allocation and UA processing happen after releasing the ECMC lock.
  const auto status = UA_Variant_setScalarCopy(&value->value, bytes.data(), type);
  value->hasValue = status == UA_STATUSCODE_GOOD;
  return status;
}
}
UA_StatusCode ecmcOpcUaAddScalar(UA_Server *server, UA_UInt16 ns,
                                ecmcNativePort &port, const char *name) {
  const UA_DataType *type = nullptr;
  {
    PortGuard guard(port);
    if (!guard.locked) return UA_STATUSCODE_BADRESOURCEUNAVAILABLE;
    auto *item = port.find(name);
    if (!item) return UA_STATUSCODE_BADNODEIDUNKNOWN;
    type = scalarType(item->getEcmcDataType());
    if (!type || item->getEcmcDataSize()!=type->memSize || item->getEcmcDataMaxSize()!=type->memSize)
      return UA_STATUSCODE_BADTYPEMISMATCH;
  }
  auto *label = const_cast<char *>(name);
  UA_VariableAttributes attr = UA_VariableAttributes_default;
  attr.displayName = UA_LOCALIZEDTEXT(const_cast<char *>("en"), label);
  attr.dataType = type->typeId;
  attr.valueRank = UA_VALUERANK_SCALAR;
  attr.accessLevel = UA_ACCESSLEVELMASK_READ;
  attr.userAccessLevel = UA_ACCESSLEVELMASK_READ;
  UA_DataSource source{};
  source.read = readScalar;
  return UA_Server_addDataSourceVariableNode(server, UA_NODEID_STRING(ns,label),
      UA_NODEID_NUMERIC(0,UA_NS0ID_OBJECTSFOLDER),
      UA_NODEID_NUMERIC(0,UA_NS0ID_ORGANIZES), UA_QUALIFIEDNAME(ns,label),
      UA_NODEID_NUMERIC(0,UA_NS0ID_BASEDATAVARIABLETYPE), attr, source, &port, nullptr);
}

UA_StatusCode ecmcOpcUaDiscoverScalars(UA_Server *server, UA_UInt16 ns,
                                     ecmcNativePort &port, size_t &added) {
  added = 0;
  std::vector<std::string> names;
  {
    PortGuard guard(port);
    if (!guard.locked) return UA_STATUSCODE_BADRESOURCEUNAVAILABLE;
    names = port.parameterNames();
  }
  // Configuration only: no registry mutation or cyclic execution during discovery.
  for (const auto &name : names) {
    auto status = ecmcOpcUaAddScalar(server, ns, port, name.c_str());
    if (status == UA_STATUSCODE_BADTYPEMISMATCH) continue;
    if (status != UA_STATUSCODE_GOOD) return status;
    ++added;
  }
  return UA_STATUSCODE_GOOD;
}
