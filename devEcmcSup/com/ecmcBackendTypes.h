#ifndef ECMC_BACKEND_TYPES_H
#define ECMC_BACKEND_TYPES_H

// Backend-independent parameter representation. EPICS aliases preserve the
// existing exact types and enum values; native values are not an asyn ABI.
#ifdef ECMC_NATIVE_RUNTIME
enum ecmcBackendStatus { ecmcBackendSuccess = 0, ecmcBackendError = 1 };
enum ecmcBackendParamType {
  ecmcBackendInt32, ecmcBackendUInt32Digital, ecmcBackendFloat64,
  ecmcBackendInt8Array, ecmcBackendInt16Array, ecmcBackendInt32Array,
  ecmcBackendFloat32Array, ecmcBackendFloat64Array,
  ecmcBackendInt64, ecmcBackendInt64Array
};
#else
#include "asynPortDriver.h"
using ecmcBackendStatus = asynStatus;
using ecmcBackendParamType = asynParamType;
constexpr auto ecmcBackendSuccess = asynSuccess;
constexpr auto ecmcBackendError = asynError;
constexpr auto ecmcBackendInt32 = asynParamInt32;
constexpr auto ecmcBackendUInt32Digital = asynParamUInt32Digital;
constexpr auto ecmcBackendFloat64 = asynParamFloat64;
constexpr auto ecmcBackendInt8Array = asynParamInt8Array;
constexpr auto ecmcBackendInt16Array = asynParamInt16Array;
constexpr auto ecmcBackendInt32Array = asynParamInt32Array;
constexpr auto ecmcBackendFloat32Array = asynParamFloat32Array;
constexpr auto ecmcBackendFloat64Array = asynParamFloat64Array;
#if defined(ECMC_ASYN_ASYNPARAMINT64) || (defined(ASYN_VERSION) && (ASYN_VERSION > 4 || (ASYN_VERSION == 4 && ASYN_REVISION >= 37)))
constexpr auto ecmcBackendInt64 = asynParamInt64;
constexpr auto ecmcBackendInt64Array = asynParamInt64Array;
#endif
#endif
#endif
