#ifndef ECMC_NATIVE_DATA_ITEM_H
#define ECMC_NATIVE_DATA_ITEM_H

#include "ecmcDataItem.h"
#include "ecmcBackendTypes.h"

// Native publication over existing ECMC storage and subscriber dispatch.
// Registration, binding and destruction require cyclic-thread exclusion.
// Callbacks execute synchronously and must obey the caller's RT constraints.
class ecmcNativeDataItem final : public ecmcDataItem {
public:
  explicit ecmcNativeDataItem(const char *name) : ecmcDataItem(name) {}
  ecmcNativeDataItem(const ecmcNativeDataItem &) = delete;
  ecmcNativeDataItem &operator=(const ecmcNativeDataItem &) = delete;

  int refreshParamRT(int force) {
    (void)force; // Native subscribers receive every explicit publication.
    if (!dataItem_.data || !dataItem_.dataPointerValid) return 1;
    refresh();
    return 0;
  }
  int refreshParam(int force) { return refreshParamRT(force); }

  using Command = ecmcBackendStatus (*)(void *, size_t, ecmcBackendParamType, void *);
  ecmcBackendStatus setExeCmdFunctPtr(Command command, void *user) {
    if (!command) return ecmcBackendError;
    command_ = command;
    user_ = user;
    return ecmcBackendSuccess;
  }

  // Command-only writes: never fall back to raw storage mutation.
  ecmcBackendStatus executeNative(void *data, size_t bytes, ecmcBackendParamType type) {
    if (!data || !bytes || !command_ || !getAllowWriteToEcmc())
      return ecmcBackendError;
    return command_(data, bytes, type, user_);
  }

  // Raw, exact-size access. No implicit type conversion or command execution.
  int readNative(uint8_t *out, size_t bytes) {
    if (!out || !dataItem_.data || !dataItem_.dataPointerValid ||
        bytes != dataItem_.dataSize) return 1;
    return read(out, bytes);
  }
private:
  Command command_ = nullptr;
  void *user_ = nullptr;
};
#endif
