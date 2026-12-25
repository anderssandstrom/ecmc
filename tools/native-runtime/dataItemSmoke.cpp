#include "ecmcNativeDataItem.h"
#include <cstdint>
#include <cstring>

struct Observation { uint8_t *address; size_t bytes; ecmcEcDataType type; int calls; };
static void observe(uint8_t *data, size_t bytes, ecmcEcDataType type, void *ctx) {
  auto &o = *static_cast<Observation *>(ctx);
  o = {data, bytes, type, o.calls + 1};
}
int main() {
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
  return 0;
}
