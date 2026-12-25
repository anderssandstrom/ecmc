#ifndef ECMC_NATIVE_DATA_ITEM_H
#define ECMC_NATIVE_DATA_ITEM_H

#include "ecmcDataItem.h"
#include "ecmcBackendTypes.h"
#include <array>

// Native publication over existing ECMC storage and subscriber dispatch.
// Registration, binding and destruction require cyclic-thread exclusion.
// Callbacks execute synchronously and must obey the caller's RT constraints.
class ecmcNativeDataItem final : public ecmcDataItem {
public:
  explicit ecmcNativeDataItem(const char *name) : ecmcDataItem(name) {}
  ecmcNativeDataItem(const ecmcNativeDataItem &) = delete;
  ecmcNativeDataItem &operator=(const ecmcNativeDataItem &) = delete;

  // Opt in during configuration, before exporting any scalar descriptor.
  // The backing allocation must remain stable for the item's lifetime.
  bool enableVariableLength() {
    if (dataAccess_ || !dataItem_.data || !ecmcMaxSize_) return false;
    variableLength_ = true;
    return true;
  }
  int refreshParamRT(int force) {
    (void)force; // Native subscribers receive every explicit publication.
    if (!dataItem_.data || !dataItem_.dataPointerValid) return 1;
    refresh();
    return 0;
  }
  // Native clients subscribe via the generic data-item callback interface.
  // There are no asyn clients; callers also check hasDataUpdatedCallbacks().
  bool linkedToAsynClient() const { return false; }
  int refreshParam(int force) { return refreshParamRT(force); }
  int refreshParamRT(int force, size_t bytes) {
    return refreshParamRT(force, dataItem_.data, bytes);
  }
  int refreshParamRT(int force, uint8_t *data, size_t bytes) {
    // Until descriptor lifetime handling is integrated, only publish the
    // configured storage and extent. Rebinding requires cyclic exclusion.
    if (!data || data != dataItem_.data || !dataItem_.dataPointerValid) return 1;
    if (bytes != dataItem_.dataSize) {
      if (!variableLength_ || bytes > ecmcMaxSize_ || dataAccess_) return 1;
      dataItem_.dataSize = bytes;
    }
    return refreshParamRT(force);
  }
  int refreshParam(int force, size_t bytes) {
    return refreshParamRT(force, bytes);
  }
  int refreshParam(int force, uint8_t *data, size_t bytes) {
    return refreshParamRT(force, data, bytes);
  }
  int refreshMigratedArrayRT(uint8_t *data, size_t bytes) {
    return refreshParamRT(1, data, bytes);
  }

  // Metadata is accessed under the same exclusion contract as data storage.
  // External alarm-change notifications will be integrated separately.
  ecmcBackendStatus setAlarmParam(int alarm, int severity) {
    alarmStatus_ = alarm;
    alarmSeverity_ = severity;
    return ecmcBackendSuccess;
  }
  int getAlarmStatus() const { return alarmStatus_; }
  int getAlarmSeverity() const { return alarmSeverity_; }

  int addSupportedAsynType(ecmcBackendParamType type) {
    if (asynTypeSupported(type)) return 0;
    if (supportedCount_ == supported_.size()) return 1;
    supported_[supportedCount_++] = type;
    return 0;
  }
  bool asynTypeSupported(ecmcBackendParamType type) const {
    for (size_t i = 0; i < supportedCount_; ++i)
      if (supported_[i] == type) return true;
    return false;
  }

  using Command = ecmcBackendStatus (*)(void *, size_t, ecmcBackendParamType, void *);
  ecmcBackendStatus setExeCmdFunctPtr(Command command, void *user) {
    if (!command) return ecmcBackendError;
    command_ = command;
    user_ = user;
    return ecmcBackendSuccess;
  }

  // Command-only writes: never fall back to raw storage mutation.
  ecmcBackendStatus executeNative(void *data, size_t bytes, ecmcBackendParamType type) {
    if (!data || !bytes || !command_ || !getAllowWriteToEcmc() || !asynTypeSupported(type))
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
  bool variableLength_ = false;
  std::array<ecmcBackendParamType, 16> supported_{};
  size_t supportedCount_ = 0;
  int alarmStatus_ = 0;
  int alarmSeverity_ = 0;
  Command command_ = nullptr;
  void *user_ = nullptr;
};
#endif
