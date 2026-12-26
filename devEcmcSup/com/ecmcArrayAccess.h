#ifndef ECMC_ARRAY_ACCESS_H
#define ECMC_ARRAY_ACCESS_H
#include "ecmcDefinitions.h"
#include <cstddef>
#include <cstdint>

// Borrowed, zero-copy array view. Bind/rebind, teardown and reads require
// the existing cyclic exclusion contract. Retaining the shared descriptor
// never retains the backing allocation: invalidation clears data first.
struct ecmcArrayAccess {
  const uint8_t *data = nullptr;
  size_t bytes = 0;
  size_t capacity = 0;
  ecmcEcDataType type = ECMC_EC_NONE;
  bool valid() const { return data != nullptr; }
};
#endif
