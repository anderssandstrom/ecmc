#ifndef ECMC_NATIVE_DIAGNOSTICS_H
#define ECMC_NATIVE_DIAGNOSTICS_H
#include <cstddef>
#include <cstdint>

// Host-side reads of the existing production diagnostic atomics. Scalars
// are individually race-free, not a coherent motion-control snapshot.
// No new publication buffer or work is added to the cyclic thread.
int ecmcNativeReadDiagnostic(const char *name, int index, int field, double *value);
int ecmcNativeReadDomainCounter(int master, int domain, int *value);
int ecmcNativeReadTiming(int slave, int direction, int64_t *values, size_t count);
struct ecmcNativeLogSnapshot {
  uint64_t messages = 0, dropped = 0;
  int level = 0, sourceType = 0, sourceIndex = 0;
  char message[1024]{};
};
// Non-RT only: shares the diagnostic logger's host-side mutex.
int ecmcNativeReadLog(ecmcNativeLogSnapshot *snapshot);
#endif
