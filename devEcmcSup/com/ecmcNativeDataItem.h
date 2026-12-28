#ifndef ECMC_NATIVE_DATA_ITEM_H
#define ECMC_NATIVE_DATA_ITEM_H

#include "ecmcDataItem.h"
#include "ecmcBackendTypes.h"
#include "ecmcArrayAccess.h"
#include <cstring>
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
    scalarAccessAllowed_ = false;
    return true;
  }
  // Configuration opt-in for read-only, process-lifetime storage (for
  // example the existing static error strings). Updates only the borrowed
  // address/extent; no RT copy, allocation or descriptor destruction.
  bool enableStaticRebinding() {
    if (getAllowWriteToEcmc() || dataAccess_) return false;
    staticRebinding_ = true;
    scalarAccessAllowed_ = false;
    return true;
  }
  int publishStaticRT(const uint8_t *data, size_t bytes) {
    if (!staticRebinding_ || !data || getAllowWriteToEcmc() || dataAccess_) return 1;
    dataItem_.data = const_cast<uint8_t *>(data);
    dataItem_.dataSize = ecmcMaxSize_ = bytes;
    dataItem_.dataPointerValid = 1;
    if (arrayAccess_) {
      arrayAccess_->data = data;
      arrayAccess_->bytes = arrayAccess_->capacity = bytes;
    }
    return refreshParamRT(1);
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
    // Rebinding requires cyclic exclusion. Existing array views share the
    // live extent; scalar views cannot silently become arrays.
    if (!data || data != dataItem_.data || !dataItem_.dataPointerValid) return 1;
    if (bytes != dataItem_.dataSize) {
      if (!variableLength_ || bytes > ecmcMaxSize_ || dataAccess_) return 1;
      dataItem_.dataSize = bytes;
      if (arrayAccess_) arrayAccess_->bytes = bytes;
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
  // Register under cyclic exclusion. Notifications run synchronously on the
  // publishing thread, with the same RT constraints as data callbacks.
  using AlarmCallback = void (*)(int, int, void *);
  void setAlarmCallback(AlarmCallback callback, void *context) {
    alarmCallback_ = callback;
    alarmContext_ = context;
  }
  ecmcBackendStatus setAlarmParam(int alarm, int severity) {
    if (alarmStatus_ == alarm && alarmSeverity_ == severity) return ecmcBackendSuccess;
    alarmStatus_ = alarm;
    alarmSeverity_ = severity;
    if (alarmCallback_) alarmCallback_(alarm, severity, alarmContext_);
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
    if (!data || !command_ || !getAllowWriteToEcmc() || !asynTypeSupported(type))
      return ecmcBackendError;
    return command_(data, bytes, type, user_);
  }

  // Configuration/host-side query; command items are never raw writable.
  void markNativeArray() { scalarAccessAllowed_ = false; }
  bool isNativeArray() const { return variableLength_ || !scalarAccessAllowed_; }
  bool hasNativeCommand() const { return command_ != nullptr; }
  bool canWriteNativeStorage() { return getAllowWriteToEcmc() && !command_ && !staticRebinding_ && !variableLength_; }

  // Raw storage writes require exact native representation and explicit
  // permission. Command parameters must use executeNative, never bypass it.
  // Caller holds the existing port lock or executes on the cyclic thread.
  int writeNative(const uint8_t *data, size_t bytes) {
    if (!data || !dataItem_.data || !dataItem_.dataPointerValid || command_ || staticRebinding_ ||
        !getAllowWriteToEcmc() || bytes != dataItem_.dataSize || bytes > ecmcMaxSize_)
      return 1;
    // Integer bounds are configured by production scalar owners.
    if (checkIntRange_) {
      int64_t value = 0;
      uint64_t unsignedValue = 0;
      bool isUnsigned = false;
      switch (dataItem_.dataType) {
#define ECMC_NATIVE_LOAD(Type, Enum) case Enum: { Type v; if (bytes != sizeof(v)) return 1; std::memcpy(&v, data, bytes); value = v; break; }
        ECMC_NATIVE_LOAD(int8_t, ECMC_EC_S8)
        ECMC_NATIVE_LOAD(int16_t, ECMC_EC_S16)
        ECMC_NATIVE_LOAD(int32_t, ECMC_EC_S32)
        ECMC_NATIVE_LOAD(int64_t, ECMC_EC_S64)
#undef ECMC_NATIVE_LOAD
#define ECMC_NATIVE_LOAD(Type, Enum) case Enum: { Type v; if (bytes != sizeof(v)) return 1; std::memcpy(&v, data, bytes); unsignedValue = v; isUnsigned = true; break; }
        case ECMC_EC_B1: case ECMC_EC_B2: case ECMC_EC_B3: case ECMC_EC_B4:
        ECMC_NATIVE_LOAD(uint8_t, ECMC_EC_U8)
        ECMC_NATIVE_LOAD(uint16_t, ECMC_EC_U16)
        ECMC_NATIVE_LOAD(uint32_t, ECMC_EC_U32)
        ECMC_NATIVE_LOAD(uint64_t, ECMC_EC_U64)
#undef ECMC_NATIVE_LOAD
        default: return 1;
      }
      if (isUnsigned) {
        if (unsignedValue > static_cast<uint64_t>(intMax_) ||
            (intMin_ > 0 && unsignedValue < static_cast<uint64_t>(intMin_))) return 1;
      } else if (value < intMin_ || value > intMax_) return 1;
    }
    std::memmove(dataItem_.data, data, bytes);
    return refreshParamRT(1);
  }

  // Raw, exact-size access. No implicit type conversion or command execution.
  int readNative(uint8_t *out, size_t bytes) {
    if (!out || !dataItem_.data || !dataItem_.dataPointerValid ||
        bytes != dataItem_.dataSize) return 1;
    return read(out, bytes);
  }
private:
  bool variableLength_ = false;
  bool staticRebinding_ = false;
  std::array<ecmcBackendParamType, 16> supported_{};
  size_t supportedCount_ = 0;
  AlarmCallback alarmCallback_ = nullptr;
  void *alarmContext_ = nullptr;
  int alarmStatus_ = 0;
  int alarmSeverity_ = 0;
  Command command_ = nullptr;
  void *user_ = nullptr;
};
#endif
