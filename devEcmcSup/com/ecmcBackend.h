#ifndef ECMC_BACKEND_H
#define ECMC_BACKEND_H

#ifdef ECMC_NATIVE_RUNTIME
class ecmcNativeDataItem;
class ecmcNativePort;
using ecmcBackendDataItem = ecmcNativeDataItem;
using ecmcBackendPort = ecmcNativePort;
#else
// Initial backend boundary. The EPICS build deliberately uses the exact
// existing concrete types, preserving overloads, ABI and RT callbacks.
// A native backend will be introduced only after its contract is established.
// Keep declarations independent of concrete asyn headers for offline builds.
class ecmcAsynDataItem;
class ecmcAsynPortDriver;
#include <type_traits>

using ecmcBackendDataItem = ecmcAsynDataItem;
using ecmcBackendPort = ecmcAsynPortDriver;

static_assert(std::is_same<ecmcBackendDataItem, ecmcAsynDataItem>::value,
              "EPICS backend must preserve the existing data item type");
static_assert(std::is_same<ecmcBackendPort, ecmcAsynPortDriver>::value,
              "EPICS backend must preserve the existing port type");

#endif // ECMC_NATIVE_RUNTIME
#endif // ECMC_BACKEND_H
