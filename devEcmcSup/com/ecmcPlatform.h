#ifndef ECMC_PLATFORM_H
#define ECMC_PLATFORM_H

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

#define ecmcPlatformThreadCreate epicsThreadCreate

#endif
