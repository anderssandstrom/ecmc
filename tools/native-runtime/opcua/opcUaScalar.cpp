// Scalar OPC UA adapter; native permissions and typed command writes. No RT callbacks are registered.
#include "ecmcNativePort.h"
#include "opcUaScalar.h"
#include <open62541/server.h>
#include <open62541/server_config_default.h>
#include <array>
#include <cstring>
#include <set>
#include <cmath>
#include <vector>
#include <algorithm>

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
constexpr size_t maxArrayBytes = 65536;
bool arrayItem(ecmcNativeDataItem &item, const UA_DataType *type) {
  return item.isNativeArray() || item.getEcmcDataMaxSize() != type->memSize;
}
bool supportedItem(ecmcNativeDataItem &item, const UA_DataType *type) {
  if (!type) return false;
  const auto cap = item.getEcmcDataMaxSize();
  return cap && cap <= maxArrayBytes && cap % type->memSize == 0;
}
UA_StatusCode readArray(UA_Server *, const UA_NodeId *, void *,
    const UA_NodeId *node, void *context, UA_Boolean,
    const UA_NumericRange *range, UA_DataValue *value) {
  if (range && range->dimensionsSize != 1) return UA_STATUSCODE_BADINDEXRANGEINVALID;
  auto &port = *static_cast<ecmcNativePort *>(context);
  const auto &id = node->identifier.string;
  std::string name(reinterpret_cast<const char *>(id.data), id.length);
  const UA_DataType *type = nullptr;
  size_t capacity = 0;
  {
    PortGuard guard(port);
    if (!guard.locked) return UA_STATUSCODE_BADRESOURCEUNAVAILABLE;
    auto *item = port.find(name.c_str());
    if (!item) return UA_STATUSCODE_BADNODEIDUNKNOWN;
    type = scalarType(item->getEcmcDataType());
    if (!supportedItem(*item, type) || !arrayItem(*item, type)) return UA_STATUSCODE_BADTYPEMISMATCH;
    capacity = item->getEcmcDataMaxSize();
  }
  // Allocate outside the cyclic exclusion window.
  std::vector<uint8_t> snapshot(capacity);
  size_t count = 0;
  {
    PortGuard guard(port);
    if (!guard.locked) return UA_STATUSCODE_BADRESOURCEUNAVAILABLE;
    auto *item = port.find(name.c_str());
    if (!item || scalarType(item->getEcmcDataType()) != type) return UA_STATUSCODE_BADTYPEMISMATCH;
    auto view = item->getArrayAccess();
    if (!view || !view->valid() || view->bytes > capacity || view->bytes % type->memSize)
      return UA_STATUSCODE_BADTYPEMISMATCH;
    count = view->bytes / type->memSize;
    size_t first = 0;
    if (range) {
      first = range->dimensions[0].min;
      if (first >= count || range->dimensions[0].max < first) return UA_STATUSCODE_BADINDEXRANGENODATA;
      count = std::min<size_t>(range->dimensions[0].max, count - 1) - first + 1;
    }
    if (count) std::memcpy(snapshot.data(), view->data + first * type->memSize, count * type->memSize);
  }
  auto status = UA_Variant_setArrayCopy(&value->value, snapshot.data(), count, type);
  value->hasValue = status == UA_STATUSCODE_GOOD;
  return status;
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
bool commandType(ecmcNativeDataItem &item, const UA_DataType *type, ecmcBackendParamType &backend) {
  if (type == &UA_TYPES[UA_TYPES_INT32]) backend = ecmcBackendInt32;
  else if (type == &UA_TYPES[UA_TYPES_UINT32]) backend = ecmcBackendUInt32Digital;
  else if (type == &UA_TYPES[UA_TYPES_DOUBLE]) backend = ecmcBackendFloat64;
  else if (type == &UA_TYPES[UA_TYPES_INT64]) backend = ecmcBackendInt64;
  else return false;
  return item.asynTypeSupported(backend);
}
bool writableScalar(ecmcNativeDataItem &item, const UA_DataType *type) {
  ecmcBackendParamType backend{};
  return item.getAllowWriteToEcmc() &&
      (item.hasNativeCommand() ? commandType(item, type, backend) : item.canWriteNativeStorage());
}
UA_StatusCode writeArray(UA_Server *, const UA_NodeId *, void *,
    const UA_NodeId *node, void *context, const UA_NumericRange *range,
    const UA_DataValue *value) {
  // Whole-array replacement only; never resize or partially update storage.
  if (range) return UA_STATUSCODE_BADINDEXRANGEINVALID;
  if (!value || !value->hasValue) return UA_STATUSCODE_BADTYPEMISMATCH;
  const auto &v = value->value;
  if (!v.type || !v.data || UA_Variant_isScalar(&v) || !v.arrayLength ||
      v.arrayDimensionsSize > 1 || !v.type->memSize ||
      v.arrayLength > maxArrayBytes / v.type->memSize)
    return UA_STATUSCODE_BADTYPEMISMATCH;
  // Validate floating point values before acquiring cyclic exclusion.
  if (v.type == &UA_TYPES[UA_TYPES_FLOAT]) {
    const auto *data = static_cast<const UA_Float *>(v.data);
    for (size_t i = 0; i < v.arrayLength; ++i)
      if (!std::isfinite(data[i])) return UA_STATUSCODE_BADOUTOFRANGE;
  }
  if (v.type == &UA_TYPES[UA_TYPES_DOUBLE]) {
    const auto *data = static_cast<const UA_Double *>(v.data);
    for (size_t i = 0; i < v.arrayLength; ++i)
      if (!std::isfinite(data[i])) return UA_STATUSCODE_BADOUTOFRANGE;
  }
  auto &port = *static_cast<ecmcNativePort *>(context);
  const auto &id = node->identifier.string;
  std::string name(reinterpret_cast<const char *>(id.data), id.length);
  PortGuard guard(port);
  if (!guard.locked) return UA_STATUSCODE_BADRESOURCEUNAVAILABLE;
  auto *item = port.find(name.c_str());
  if (!item) return UA_STATUSCODE_BADNODEIDUNKNOWN;
  if (!item->canWriteNativeStorage()) return UA_STATUSCODE_BADNOTWRITABLE;
  auto *type = scalarType(item->getEcmcDataType());
  if (!supportedItem(*item, type) || !arrayItem(*item, type) || type != v.type)
    return UA_STATUSCODE_BADTYPEMISMATCH;
  const auto bytes = v.arrayLength * type->memSize;
  if (bytes != item->getEcmcDataSize() || bytes != item->getEcmcDataMaxSize())
    return UA_STATUSCODE_BADOUTOFRANGE;
  return item->writeNative(static_cast<const uint8_t *>(v.data), bytes)
      ? UA_STATUSCODE_BADOUTOFRANGE : UA_STATUSCODE_GOOD;
}
UA_StatusCode writeScalar(UA_Server *, const UA_NodeId *, void *,
    const UA_NodeId *node, void *context, const UA_NumericRange *range,
    const UA_DataValue *value) {
  if (range) return UA_STATUSCODE_BADINDEXRANGEINVALID;
  if (!value || !value->hasValue || !UA_Variant_isScalar(&value->value))
    return UA_STATUSCODE_BADTYPEMISMATCH;
  const auto &v = value->value;
  if (v.type == &UA_TYPES[UA_TYPES_FLOAT] && !std::isfinite(*static_cast<const UA_Float *>(v.data)))
    return UA_STATUSCODE_BADOUTOFRANGE;
  if (v.type == &UA_TYPES[UA_TYPES_DOUBLE] && !std::isfinite(*static_cast<const UA_Double *>(v.data)))
    return UA_STATUSCODE_BADOUTOFRANGE;
  auto &port = *static_cast<ecmcNativePort *>(context);
  const auto &id = node->identifier.string;
  std::string name(reinterpret_cast<const char *>(id.data), id.length);
  PortGuard guard(port);
  if (!guard.locked) return UA_STATUSCODE_BADRESOURCEUNAVAILABLE;
  auto *item = port.find(name.c_str());
  if (!item) return UA_STATUSCODE_BADNODEIDUNKNOWN;
  if (!item->getAllowWriteToEcmc()) return UA_STATUSCODE_BADNOTWRITABLE;
  auto *type = scalarType(item->getEcmcDataType());
  if (!type || v.type != type || item->getEcmcDataSize() != type->memSize ||
      item->getEcmcDataMaxSize() != type->memSize) return UA_STATUSCODE_BADTYPEMISMATCH;
  if (item->hasNativeCommand()) {
    ecmcBackendParamType backend{};
    if (!commandType(*item, type, backend)) return UA_STATUSCODE_BADNOTWRITABLE;
    alignas(8) std::array<uint8_t, 8> bytes{};
    std::memcpy(bytes.data(), v.data, type->memSize);
    return item->executeNative(bytes.data(), type->memSize, backend) == ecmcBackendSuccess
        ? UA_STATUSCODE_GOOD : UA_STATUSCODE_BADOUTOFRANGE;
  }
  if (!item->canWriteNativeStorage()) return UA_STATUSCODE_BADNOTWRITABLE;
  return item->writeNative(static_cast<const uint8_t *>(v.data), type->memSize)
      ? UA_STATUSCODE_BADOUTOFRANGE : UA_STATUSCODE_GOOD;
}
}
static UA_StatusCode addScalar(UA_Server *server, UA_UInt16 ns,
                                ecmcNativePort &port, const char *name,
                                UA_NodeId parent, const char *browseName, bool allowWrite = false) {
  const UA_DataType *type = nullptr;
  bool writable = false;
  bool array = false;
  UA_UInt32 dimension = 0;
  {
    PortGuard guard(port);
    if (!guard.locked) return UA_STATUSCODE_BADRESOURCEUNAVAILABLE;
    auto *item = port.find(name);
    if (!item) return UA_STATUSCODE_BADNODEIDUNKNOWN;
    type = scalarType(item->getEcmcDataType());
    if (!supportedItem(*item, type)) return UA_STATUSCODE_BADTYPEMISMATCH;
    array = arrayItem(*item, type);
    if (array && !item->getArrayAccess()) return UA_STATUSCODE_BADTYPEMISMATCH;
    writable = allowWrite && (array ? item->canWriteNativeStorage() : writableScalar(*item, type));
  }
  auto *label = const_cast<char *>(name);
  UA_VariableAttributes attr = UA_VariableAttributes_default;
  auto *browse = const_cast<char *>(browseName);
  attr.displayName = UA_LOCALIZEDTEXT(const_cast<char *>("en"), browse);
  attr.dataType = type->typeId;
  attr.valueRank = array ? UA_VALUERANK_ONE_DIMENSION : UA_VALUERANK_SCALAR;
  if (array) { attr.arrayDimensionsSize = 1; attr.arrayDimensions = &dimension; }
  attr.accessLevel = UA_ACCESSLEVELMASK_READ;
  attr.userAccessLevel = UA_ACCESSLEVELMASK_READ;
  UA_DataSource source{};
  source.read = array ? readArray : readScalar;
  if (writable) {
    attr.accessLevel |= UA_ACCESSLEVELMASK_WRITE;
    attr.userAccessLevel |= UA_ACCESSLEVELMASK_WRITE;
    source.write = array ? writeArray : writeScalar;
  }
  return UA_Server_addDataSourceVariableNode(server, UA_NODEID_STRING(ns,label),
      parent,
      UA_NODEID_NUMERIC(0,UA_NS0ID_ORGANIZES), UA_QUALIFIEDNAME(ns,browse),
      UA_NODEID_NUMERIC(0,UA_NS0ID_BASEDATAVARIABLETYPE), attr, source, &port, nullptr);
}

UA_StatusCode ecmcOpcUaAddScalar(UA_Server *server, UA_UInt16 ns,
                                ecmcNativePort &port, const char *name, bool allowWrite) {
  return addScalar(server, ns, port, name, UA_NODEID_NUMERIC(0, UA_NS0ID_OBJECTSFOLDER), name, allowWrite);
}

UA_StatusCode ecmcOpcUaDiscoverScalars(UA_Server *server, UA_UInt16 ns,
                                     ecmcNativePort &port, size_t &added, bool readOnly) {
  added = 0;
  std::vector<std::string> names;
  {
    PortGuard guard(port);
    if (!guard.locked) return UA_STATUSCODE_BADRESOURCEUNAVAILABLE;
    names = port.parameterNames();
  }
  // Configuration only: no registry mutation or cyclic execution during discovery.
  std::set<std::string> folders;
  for (const auto &name : names) {
    // Skip unsupported items before creating their folders.
    {
      PortGuard guard(port);
      if (!guard.locked) return UA_STATUSCODE_BADRESOURCEUNAVAILABLE;
      auto *item = port.find(name.c_str());
      if (!item) return UA_STATUSCODE_BADNODEIDUNKNOWN;
      auto *type = scalarType(item->getEcmcDataType());
      if (!supportedItem(*item, type)) continue;
    }
    UA_NodeId parent = UA_NODEID_NUMERIC(0, UA_NS0ID_OBJECTSFOLDER);
    std::string parentKey;
    size_t begin = 0;
    for (size_t dot = name.find('.'); dot != std::string::npos;
         dot = name.find('.', begin)) {
      if (dot == begin) break;
      auto segment = name.substr(begin, dot - begin);
      auto key = name.substr(0, dot);
      // Numeric and string NodeIds are distinct. Folder IDs use opaque
      // byte strings to avoid collision with any canonical parameter name.
      UA_NodeId folder = UA_NODEID_BYTESTRING(ns, const_cast<char *>(key.c_str()));
      if (folders.insert(key).second) {
        UA_ObjectAttributes attr = UA_ObjectAttributes_default;
        attr.displayName = UA_LOCALIZEDTEXT(const_cast<char *>("en"), segment.data());
        auto status = UA_Server_addObjectNode(server, folder, parent,
            UA_NODEID_NUMERIC(0, UA_NS0ID_ORGANIZES),
            UA_QUALIFIEDNAME(ns, segment.data()),
            UA_NODEID_NUMERIC(0, UA_NS0ID_FOLDERTYPE), attr, nullptr, nullptr);
        if (status != UA_STATUSCODE_GOOD) return status;
      }
      parentKey = key;
      parent = UA_NODEID_BYTESTRING(ns, parentKey.data());
      begin = dot + 1;
    }
    auto status = addScalar(server, ns, port, name.c_str(), parent, name.c_str() + begin, !readOnly);
    if (status == UA_STATUSCODE_BADTYPEMISMATCH) continue;
    if (status != UA_STATUSCODE_GOOD) return status;
    ++added;
  }
  return UA_STATUSCODE_GOOD;
}
