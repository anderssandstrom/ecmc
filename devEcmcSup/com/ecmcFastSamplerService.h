#ifndef ECMC_FAST_SAMPLER_SERVICE_H
#define ECMC_FAST_SAMPLER_SERVICE_H
#include <cstddef>
#include <cstdint>
#include "ecmcFastSamplerRuntime.h"

using ecmcSamplerRuntime = ecmcFastSamplerRuntime<65536>;
int ecmcFastSamplerPortStart();
void ecmcFastSamplerRuntimeOpen();
void ecmcFastSamplerRuntimeClose();
extern ecmcSamplerRuntime ecmcSampler;
#ifdef ECMC_NATIVE_RUNTIME
// Non-RT, one host owner/consumer. Resolve names during arm only. The host
// reads finite results (result/channel) or acquires/releases stream blocks
// via ecmcSampler. Release borrowed data/blocks before releasing or rearming
// the sampler, and serialize host operations with configuration/teardown.
bool ecmcNativeSamplerArm(const char *const *names, unsigned channels,
                          unsigned divisor, unsigned samples,
                          unsigned timeoutCycles, bool stream);
void ecmcNativeSamplerRequestStop();
bool ecmcNativeSamplerRelease();
#endif
#endif
