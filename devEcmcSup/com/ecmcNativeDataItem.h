#ifndef ECMC_NATIVE_DATA_ITEM_H
#define ECMC_NATIVE_DATA_ITEM_H

#include "ecmcDataItem.h"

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

  // Raw, exact-size access. No implicit type conversion or command execution.
  // Command-backed writes will require a separate validated interface.
  int readNative(uint8_t *out, size_t bytes) {
    if (!out || !dataItem_.data || !dataItem_.dataPointerValid ||
        bytes != dataItem_.dataSize) return 1;
    return read(out, bytes);
  }
};
#endif
