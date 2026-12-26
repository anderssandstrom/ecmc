#ifdef ECMC_NATIVE_RUNTIME
#include "ecmcNativePVTReadback.h"
#include "ecmcGlobalsExtern.h"
#include "ecmcPlatform.h"
int ecmcNativeVisitPVTResult(unsigned id,
    int (*visitor)(const ecmcPVTProfileStore::Profile &, void *), void *context) {
  if (!visitor || !pvtCtrl_) return ERROR_MAIN_ASYN_CREATE_PARAM_FAIL;
  auto *controller = pvtCtrl_;
  if (ecmcRTMutex) ecmcPlatformMutexLock(ecmcRTMutex);
  const bool acquired = !controller->getBusy() && !controller->asynReserved() &&
                        controller->beginAsynOperation();
  const auto *result = acquired ? controller->getProfileResult(id) : nullptr;
  if (ecmcRTMutex) ecmcPlatformMutexUnlock(ecmcRTMutex);
  if (!acquired) return ERROR_AXIS_BUSY;
  struct Release {
    ecmcPVTController *controller;
    ~Release() {
      if (ecmcRTMutex) ecmcPlatformMutexLock(ecmcRTMutex);
      controller->endAsynOperation();
      if (ecmcRTMutex) ecmcPlatformMutexUnlock(ecmcRTMutex);
    }
  } release{controller};
  if (!result || !result->acquisitionDone || !result->acquisitionRun) return ERROR_AXIS_BUSY;
  return visitor(*result, context);
}
#endif
