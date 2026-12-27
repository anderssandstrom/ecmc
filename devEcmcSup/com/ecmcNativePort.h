#ifndef ECMC_NATIVE_PORT_H
#define ECMC_NATIVE_PORT_H
#include "ecmcNativeDataItem.h"
#include "ecmcNativePlatform.h"
#include <atomic>
#include <map>
#include <memory>
#include <string>
#include <vector>

// Configuration-time registry. No lookup or allocation is required for
// cyclic publication through the returned stable item pointer.
// All registry access requires configuration or external exclusion.
class ecmcNativePort {
public:
  ecmcNativePort() : mutex_(ecmcPlatformMutexMustCreate()) {}
  ~ecmcNativePort() { if (ecmcPlatformMutexDestroy(mutex_)) std::abort(); }
  ecmcNativePort(const ecmcNativePort &) = delete;
  ecmcNativePort &operator=(const ecmcNativePort &) = delete;

  // Host and cyclic code use the same recursive PI lock. The registry
  // itself does not acquire a second lock or allocate during publication.
  ecmcBackendStatus lock() {
    return ecmcPlatformMutexLock(mutex_) == ecmcPlatformMutexLockOK ? ecmcBackendSuccess : ecmcBackendError;
  }
  ecmcBackendStatus unlock() {
    return ecmcPlatformMutexUnlock(mutex_) == ecmcPlatformMutexLockOK ? ecmcBackendSuccess : ecmcBackendError;
  }
  bool getAllowRtThreadCom() const { return allowRtThreadCom_.load(std::memory_order_acquire); }
  void setAllowRtThreadCom(bool allow) { allowRtThreadCom_.store(allow, std::memory_order_release); }
  ecmcNativeDataItem *add(const char *name, uint8_t *data, size_t bytes,
                          ecmcEcDataType type) {
    if (!name || !*name || !data || find(name)) return nullptr;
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
    eraseAliases(it->second.get());
    items_.erase(it);
    return true;
  }
  bool removeItem(const ecmcNativeDataItem *item) {
    if (!item) return false;
    for (auto it = items_.begin(); it != items_.end(); ++it) {
      if (it->second.get() == item) {
        eraseAliases(item);
        items_.erase(it);
        return true;
      }
    }
    return false;
  }
  // Native publication is synchronous per item; no queued scalar callbacks.
  int callParamCallbacks(int, int) { return 0; }
  int addParamAlias(const char *name, const char *alias) {
    auto *item = find(name);
    if (!item || !alias || !*alias || find(alias)) return 1;
    aliases_.emplace(alias, item);
    return 0;
  }
  ecmcNativeDataItem *findAvailParam(const char *name) const { return find(name); }
  ecmcNativeDataItem *find(const char *name) const {
    if (!name) return nullptr;
    auto it = items_.find(name);
    if (it != items_.end()) return it->second.get();
    auto alias = aliases_.find(name);
    return alias == aliases_.end() ? nullptr : alias->second;
  }
  ecmcDataItem *findAvailDataItem(const char *name) const { return find(name); }
  // Configuration-time snapshot of canonical names; caller holds port exclusion.
  std::vector<std::string> parameterNames() const {
    std::vector<std::string> names;
    names.reserve(items_.size());
    for (const auto &entry : items_) names.push_back(entry.first);
    return names;
  }
  bool checkParamExist(const char *name) const { return find(name) != nullptr; }
private:
  ecmcPlatformMutex mutex_;
  std::atomic<bool> allowRtThreadCom_{false};
  void eraseAliases(const ecmcNativeDataItem *item) {
    for (auto it = aliases_.begin(); it != aliases_.end();) {
      if (it->second == item) it = aliases_.erase(it);
      else ++it;
    }
  }
  std::map<std::string, ecmcNativeDataItem *, std::less<>> aliases_;
  std::map<std::string, std::unique_ptr<ecmcNativeDataItem>, std::less<>> items_;
};
#endif
