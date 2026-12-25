#ifndef ECMC_PLATFORM_H
#define ECMC_PLATFORM_H

#ifdef ECMC_NATIVE_RUNTIME
#include "ecmcNativePlatform.h"
#else
// EPICS platform binding. Keep the exact handle type and existing operations.
#include "epicsMutex.h"
#include "epicsThread.h"
#include <type_traits>

using ecmcPlatformMutex = epicsMutexId;
static_assert(std::is_same<ecmcPlatformMutex, epicsMutexId>::value,
              "EPICS mutex handle must remain unchanged");

// Direct compile-time mappings: no wrapper call or runtime dispatch.
#define ecmcPlatformMutexLock epicsMutexLock
#define ecmcPlatformMutexUnlock epicsMutexUnlock
#define ecmcPlatformMutexLockOK epicsMutexLockOK

#define ecmcPlatformMutexCreate epicsMutexCreate
#define ecmcPlatformMutexMustCreate epicsMutexMustCreate
#define ecmcPlatformMutexDestroy epicsMutexDestroy

using ecmcPlatformThreadId = epicsThreadId;
#define ecmcPlatformThreadCreate epicsThreadCreate
#define ecmcPlatformThreadSleep epicsThreadSleep
#define ecmcPlatformThreadPriorityLow epicsThreadPriorityLow
#define ecmcPlatformThreadGetStackSize epicsThreadGetStackSize
#define ecmcPlatformThreadStackSmall epicsThreadStackSmall

#endif // ECMC_NATIVE_RUNTIME
#endif
