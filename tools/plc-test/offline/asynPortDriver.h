// Parameter type declarations for the existing offline publication adapter.
// This is not an EPICS/asyn implementation.
#pragma once
#include "asynDriver.h"
enum asynParamType {
  asynParamFloat64Array, asynParamInt32, asynParamUInt32Digital,
  asynParamFloat64, asynParamInt64, asynParamInt8Array,
  asynParamInt16Array, asynParamInt32Array, asynParamFloat32Array,
  asynParamInt64Array
};
