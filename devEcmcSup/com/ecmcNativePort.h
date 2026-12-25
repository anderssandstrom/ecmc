#ifndef ECMC_NATIVE_PORT_H
#define ECMC_NATIVE_PORT_H
#include "ecmcNativeDataItem.h"
#include <map>
#include <memory>
#include <string>

// Configuration-time registry. No lookup or allocation is required for
// cyclic publication through the returned stable item pointer.
// All registry access requires configuration or external exclusion.
class ecmcNativePort {
public:
  ecmcNativeDataItem *add(const char *name, uint8_t *data, size_t bytes,
                          ecmcEcDataType type) {
    if (!name || !*name || !data || !bytes || find(name)) return nullptr;
    auto item = std::make_unique<ecmcNativeDataItem>(name);
    item->setEcmcDataType(type);
    item->setEcmcDataPointer(data, bytes);
    item->setAllowWriteToEcmc(false);
    auto *result = item.get();
    items_.emplace(name, std::move(item));
    return result;
  }
  // Production-compatible registration signature. Sampling policy is not
  // implemented yet; native explicit publication remains synchronous.
  ecmcNativeDataItem *addNewAvailParam(const char *name, ecmcBackendParamType type,
      uint8_t *data, size_t bytes, ecmcEcDataType dt, double sampleTimeMs,
      bool dieIfFail) {
    (void)sampleTimeMs;
    (void)dieIfFail;
    auto *item = add(name, data, bytes, dt);
    if (item) item->addSupportedAsynType(type);
    return item;
  }
  ecmcNativeDataItem *addNewAvailParam(const char *name, ecmcBackendParamType type,
      uint8_t *data, size_t bytes, ecmcEcDataType dt, bool dieIfFail) {
    return addNewAvailParam(name, type, data, bytes, dt, 0.0, dieIfFail);
  }
  // Configuration/teardown only. Callers must exclude cyclic execution
  // and release external references before removing a registered item.
  bool removeParam(const char *name) {
    if (!name) return false;
    auto it = items_.find(name);
    if (it == items_.end()) return false;
    items_.erase(it);
    return true;
  }
  bool removeItem(const ecmcNativeDataItem *item) {
    if (!item) return false;
    for (auto it = items_.begin(); it != items_.end(); ++it) {
      if (it->second.get() == item) {
        items_.erase(it);
        return true;
      }
    }
    return false;
  }
  ecmcNativeDataItem *findAvailParam(const char *name) const { return find(name); }
  ecmcNativeDataItem *find(const char *name) const {
    if (!name) return nullptr;
    auto it = items_.find(name);
    return it == items_.end() ? nullptr : it->second.get();
  }
  ecmcDataItem *findAvailDataItem(const char *name) const { return find(name); }
  bool checkParamExist(const char *name) const { return find(name) != nullptr; }
private:
  std::map<std::string, std::unique_ptr<ecmcNativeDataItem>, std::less<>> items_;
};
#endif
