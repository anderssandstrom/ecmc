#ifndef ECMC_PLATFORM_H
#define ECMC_PLATFORM_H

// EPICS platform binding. Keep the exact handle type and existing operations.
#include "epicsMutex.h"
#include <type_traits>

using ecmcPlatformMutex = epicsMutexId;
static_assert(std::is_same<ecmcPlatformMutex, epicsMutexId>::value,
              "EPICS mutex handle must remain unchanged");

#endif
