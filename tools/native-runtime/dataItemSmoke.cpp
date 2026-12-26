#include "ecmcNativePort.h"
#include "ecmcDataTypeUtils.h"
#include <cstdint>
#include <cstring>

struct Observation { uint8_t *address; size_t bytes; ecmcEcDataType type; int calls; };
static void observe(uint8_t *data, size_t bytes, ecmcEcDataType type, void *ctx) {
  auto &o = *static_cast<Observation *>(ctx);
  o = {data, bytes, type, o.calls + 1};
}
static ecmcBackendStatus command(void *data, size_t bytes, ecmcBackendParamType type, void *ctx) {
  if (bytes != sizeof(double) || type != ecmcBackendFloat64) return ecmcBackendError;
  std::memcpy(ctx, data, bytes);
  return ecmcBackendSuccess;
}
int main() {
  {
    ecmcNativePort port;
    if (port.getAllowRtThreadCom() || port.lock() != ecmcBackendSuccess ||
        port.lock() != ecmcBackendSuccess || port.unlock() != ecmcBackendSuccess ||
        port.unlock() != ecmcBackendSuccess) return 50;
    port.setAllowRtThreadCom(true);
    if (!port.getAllowRtThreadCom()) return 51;
    port.setAllowRtThreadCom(false);
    if (port.getAllowRtThreadCom()) return 52;
  }
  double value = 2.5, out = 0;
  ecmcNativeDataItem item("axis.position");
  auto *ptr = reinterpret_cast<uint8_t *>(&value);
  item.setEcmcDataType(ECMC_EC_F64);
  item.setEcmcDataPointer(ptr, sizeof(value));
  Observation o{};
  int handle = item.regDataUpdatedCallback(observe, &o);
  if (handle < 0 || item.refreshParamRT(0) || o.address != ptr ||
      o.bytes != sizeof(value) || o.type != ECMC_EC_F64 || o.calls != 1) return 1;
  value = 4;
  if (item.readNative(reinterpret_cast<uint8_t *>(&out), sizeof(out)) || out != 4 ||
      !item.readNative(reinterpret_cast<uint8_t *>(&out), 1)) return 2;
  item.deregDataUpdatedCallback(handle);
  if (item.refreshParamRT(1) || o.calls != 1) return 3;
  item.setEcmcDataPointer(nullptr, 0);
  if (!item.refreshParamRT(1)) return 4;
  uint32_t array[] = {1, 2, 3};
  item.setEcmcDataType(ECMC_EC_U32);
  item.setEcmcDataPointer(reinterpret_cast<uint8_t *>(array), sizeof(array));
  handle = item.regDataUpdatedCallback(observe, &o);
  if (handle < 0 || item.refreshParamRT(0) ||
      o.address != reinterpret_cast<uint8_t *>(array) ||
      o.bytes != sizeof(array) || o.calls != 2) return 5;
  auto *arrayPtr = reinterpret_cast<uint8_t *>(array);
  if (item.refreshParamRT(0, sizeof(array)) ||
      item.refreshParam(1, arrayPtr, sizeof(array)) ||
      item.refreshMigratedArrayRT(arrayPtr, sizeof(array)) ||
      o.calls != 5 || o.address != arrayPtr) return 12;
  if (!item.refreshParamRT(0, sizeof(array) - 1) ||
      !item.refreshMigratedArrayRT(ptr, sizeof(array)) ||
      o.calls != 5 || item.getEcmcDataSize() != sizeof(array)) return 13;
  if (item.getAlarmStatus() || item.getAlarmSeverity() ||
      item.setAlarmParam(3, 2) != ecmcBackendSuccess ||
      item.getAlarmStatus() != 3 || item.getAlarmSeverity() != 2) return 14;
  if (!item.enableVariableLength() ||
      item.refreshParamRT(0, size_t(0)) || o.bytes != 0 ||
      item.refreshParamRT(0, sizeof(uint32_t)) || o.bytes != sizeof(uint32_t) ||
      item.refreshParamRT(0, sizeof(array)) || o.bytes != sizeof(array) ||
      !item.refreshParamRT(0, sizeof(array)+1) ||
      !item.refreshParamRT(0, ptr, sizeof(array)) ||
      o.calls != 8 || o.address != arrayPtr) return 17;
  ecmcNativePort port;
  auto *registered = port.addNewAvailParam("axis.position", ecmcBackendFloat64, ptr, sizeof(value), ECMC_EC_F64, false);
  if (!registered || port.find("axis.position") != registered ||
      port.findAvailDataItem("axis.position") != registered ||
      registered->getAllowWriteToEcmc() ||
      port.add("axis.position", ptr, sizeof(value), ECMC_EC_F64) ||
      port.find(nullptr) || port.find("missing")) return 6;
  for (int i = 0; i < 100; ++i) {
    auto name = std::to_string(i);
    if (!port.add(name.c_str(), ptr, sizeof(value), ECMC_EC_F64)) return 7;
  }
  if (port.find("axis.position") != registered ||
      registered->getDataPtr() != reinterpret_cast<char *>(ptr)) return 8;
  double commandResult = 0, requested = 9;
  if (registered->setExeCmdFunctPtr(command, &commandResult) != ecmcBackendSuccess ||
      registered->executeNative(&requested, sizeof(requested), ecmcBackendFloat64) != ecmcBackendError) return 9;
  registered->setAllowWriteToEcmc(true);
  if (registered->executeNative(&requested, sizeof(requested), ecmcBackendInt32) != ecmcBackendError) return 11;
  if (registered->executeNative(&requested, 1, ecmcBackendFloat64) != ecmcBackendError ||
      registered->executeNative(&requested, sizeof(requested), ecmcBackendFloat64) != ecmcBackendSuccess ||
      commandResult != requested || value != 4 ||
      !registered->writeNative(reinterpret_cast<uint8_t *>(&requested), sizeof(requested))) return 10;
  if (!port.removeParam("0") || port.find("0") ||
      port.removeParam("0") || port.removeParam(nullptr) ||
      port.find("axis.position") != registered) return 15;
  auto *replacement = port.add("0", ptr, sizeof(value), ECMC_EC_F64);
  if (!replacement || port.addParamAlias("0", "alias0") ||
      port.addParamAlias("alias0", "secondAlias0") ||
      port.find("alias0") != replacement || port.find("secondAlias0") != replacement ||
      port.removeItem(&item) || port.removeItem(nullptr) ||
      !port.removeItem(replacement) || port.find("0") ||
      port.find("alias0") || port.find("secondAlias0") ||
      port.find("axis.position") != registered) return 16;
  if (port.addParamAlias("axis.position", "alias0") ||
      port.find("alias0") != registered || !port.removeParam("axis.position") ||
      port.find("alias0") || port.find("axis.position")) return 18;
  // Common EtherCAT utilities are linked from the production source,
  // not native-only copies or test stubs.
  int master = -1, slave = -1, bit = -1;
  char objectPath[] = "ec0.s12.sm2.p0.e0.3";
  char entry[EC_MAX_OBJECT_PATH_CHAR_LENGTH]{};
  if (parseEcPath(objectPath, &master, &slave, entry, &bit) ||
      master != 0 || slave != 12 || bit != 3 ||
      std::strcmp(entry, "sm2.p0.e0")) return 19;
  if (getEcDataTypeFromStr("U64") != ECMC_EC_U64 ||
      getEcDataTypeBits(ECMC_EC_U64) != 64 ||
      getEcDataTypeByteSize(ECMC_EC_F64) != sizeof(double) ||
      getEcDataTypeMinVal(ECMC_EC_S16) != -32768 ||
      getEcDataTypeMaxVal(ECMC_EC_U16) != 65535) return 20;
  // Array descriptors share the active extent without reallocating and
  // become invalid when storage is rebound or its owner is removed.
  auto view = item.getArrayAccess();
  if (!view || !view->valid() || view->data != arrayPtr) return 21;
  if (item.refreshParamRT(0, size_t(0)) || view->bytes != 0 || !view->valid()) return 22;
  if (item.refreshParamRT(0, sizeof(uint32_t)) ||
      static_cast<ecmcDataItem &>(item).getDataAccess()) return 33;
  if (item.refreshParamRT(0, sizeof(array)) || view->bytes != sizeof(array)) return 23;
  item.setAllowWriteToEcmc(true);
  uint32_t replacementArray[] = {7, 8, 9};
  if (item.writeNative(reinterpret_cast<uint8_t *>(replacementArray), sizeof(replacementArray)) ||
      array[2] != 9 || !item.writeNative(arrayPtr, 1)) return 24;
  item.setAllowWriteToEcmc(false);
  if (!item.writeNative(arrayPtr, sizeof(array))) return 25;
  item.setEcmcDataPointer(ptr, sizeof(value));
  if (view->valid()) return 26;
  auto *bounded = port.add("bounded", reinterpret_cast<uint8_t *>(array), sizeof(uint32_t), ECMC_EC_U32);
  if (!bounded) return 27;
  bounded->setAllowWriteToEcmc(true);
  bounded->setEcmcMinValueInt(2); bounded->setEcmcMaxValueInt(10);
  uint32_t bad = 11, good = 5;
  if (!bounded->writeNative(reinterpret_cast<uint8_t *>(&bad), sizeof(bad)) ||
      bounded->writeNative(reinterpret_cast<uint8_t *>(&good), sizeof(good)) || array[0] != 5) return 28;
  auto retained = bounded->getArrayAccess();
  if (!port.removeItem(bounded) || retained->valid()) return 29;
  static const char first[] = "first", second[] = "second static text";
  ecmcNativeDataItem text("error.text");
  text.setEcmcDataType(ECMC_EC_S8);
  text.setEcmcDataPointer((uint8_t *)first, sizeof(first)-1);
  text.setAllowWriteToEcmc(false);
  if (!text.enableStaticRebinding()) return 30;
  auto textView = text.getArrayAccess();
  if (text.publishStaticRT((const uint8_t *)second, sizeof(second)-1) ||
      textView->data != (const uint8_t *)second || textView->bytes != sizeof(second)-1) return 31;
  if (text.publishStaticRT((const uint8_t *)first, 1) ||
      static_cast<ecmcDataItem &>(text).getDataAccess() ||
      text.publishStaticRT((const uint8_t *)second, sizeof(second)-1)) return 34;
  struct AlarmObservation { ecmcNativeDataItem *item; int calls; bool coherent; } alarm{&text, 0, true};
  text.setAlarmCallback([](int status, int severity, void *context) {
    auto &a = *static_cast<AlarmObservation *>(context);
    ++a.calls;
    a.coherent = a.coherent && a.item->getAlarmStatus() == status &&
                 a.item->getAlarmSeverity() == severity;
  }, &alarm);
  text.setAlarmParam(1, 2);
  text.setAlarmParam(1, 2);
  text.setAlarmParam(1, 3);
  if (alarm.calls != 2 || !alarm.coherent) return 35;
  text.setAlarmCallback(nullptr, nullptr);
  text.setAlarmParam(0, 0);
  if (alarm.calls != 2 || text.getAlarmStatus() || text.getAlarmSeverity()) return 36;
  text.setAllowWriteToEcmc(true);
  if (!text.writeNative((const uint8_t *)second, sizeof(second)-1)) return 32;
  return 0;
}
