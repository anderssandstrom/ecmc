#ifndef ECMC_NATIVE_PVT_READBACK_H
#define ECMC_NATIVE_PVT_READBACK_H
#include "ecmcPVTProfileStore.h"
// Non-RT, zero-copy readback. The visitor runs while the existing PVT
// reservation excludes execution/replacement. Do not retain borrowed pointers
// or call mutating ECMC APIs from the visitor. Returns an ECMC error or the
// visitor result. The host must serialize configuration and shutdown.
int ecmcNativeVisitPVTResult(unsigned id,
    int (*visitor)(const ecmcPVTProfileStore::Profile &, void *), void *context);
#endif
