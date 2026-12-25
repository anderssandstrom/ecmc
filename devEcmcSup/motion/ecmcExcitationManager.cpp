#include "ecmcExcitationManager.h"
#ifdef ECMC_NATIVE_RUNTIME
namespace {
constexpr auto asynError = ecmcBackendError;
constexpr auto asynSuccess = ecmcBackendSuccess;
constexpr auto asynParamInt32 = ecmcBackendInt32;
constexpr auto asynParamFloat64 = ecmcBackendFloat64;
}
#endif
#include "ecmcAxisBase.h"
extern ecmcAxisBase *axes[ECMC_MAX_AXES];
extern ecmcBackendPort *asynPort;
extern app_mode_type appModeStat;
#include <cmath>
#include <cstring>

ecmcExcitationManager ecmcExcitation;
namespace {
ecmcBackendStatus selectAxis(void *data, size_t bytes, ecmcBackendParamType type, void *object) {
  return static_cast<ecmcExcitationManager *>(object)->select(data, bytes, type);
}
}
int ecmcExcitationManager::createAsynParam(const char *name, ecmcBackendParamType type,
    ecmcEcDataType ecType, uint8_t *data, size_t bytes, ecmcBackendDataItem **out) {
  if (!asynPort) return ERROR_AXIS_ASYN_PORT_OBJ_NULL;
  *out = asynPort->addNewAvailParam(name, type, data, bytes, ecType, 0);
  if (!*out) return ERROR_MAIN_ASYN_CREATE_PARAM_FAIL;
  (*out)->setAllowWriteToEcmc(false);
  (*out)->refreshParam(1);
  return 0;
}
int ecmcExcitationManager::enable(int value) {
  if (appModeStat == ECMC_MODE_RUNTIME || (value != 0 && value != 1) ||
      ownership_.active()) return ERROR_AXIS_BLOCKED;
  if (value) {
    int error = 0;
    if (!axisParam_) {
      error = createAsynParam("mcu.exc.axis", asynParamInt32, ECMC_EC_S32,
          reinterpret_cast<uint8_t *>(&selectedAxis_), sizeof(selectedAxis_), &axisParam_);
      if (error) return error;
      axisParam_->setExeCmdFunctPtr(selectAxis, this);
      axisParam_->setAllowWriteToEcmc(true);
    }
    if ((error = createExcLimitParams()) || (error = createExcWaveParams()) ||
        (error = createExcStatusParams()) || (error = createExcCommandParams())) return error;
  }
  if (!value && axis_) {
    // Configuration-only: remove both RT references before disabling.
    axis_->traj_->excitation_ = nullptr;
    axis_->excManager_ = nullptr;
    detach(axis_);
    excState_ = excAbortReason_ = 0;
    excProgress_ = excPos_ = excVel_ = excAcc_ = 0;
    for (double &clearance : excClearance_) clearance = std::nan("");
    if (axisParam_) axisParam_->refreshParam(1);
    for (auto *param : excStatusParams_) if (param) param->refreshParam(1);
    for (auto *param : excClearanceParams_) if (param) param->refreshParam(1);
  }
  excEnabled_ = value != 0;
  return 0;
}
bool ecmcExcitationManager::settingsLocked() const {
  return ownership_.active() || (axis_ &&
      (axis_->getBusy() || axis_->getTrajBusy() || axis_->getBlocked()));
}
ecmcBackendStatus ecmcExcitationManager::select(void *data, size_t bytes, ecmcBackendParamType type) {
  if (!excEnabled_ || !data || bytes != sizeof(int32_t) || type != asynParamInt32 ||
      settingsLocked()) return asynError;
  int32_t id;
  memcpy(&id, data, sizeof(id));
  if (id <= 0 || id >= ECMC_MAX_AXES || !axes[id] || !axes[id]->excEligible_ ||
      !axes[id]->traj_ || !axes[id]->getDrv() || !axes[id]->getCntrl() ||
      axes[id]->getBusy() || axes[id]->getTrajBusy() || axes[id]->getBlocked() ||
      !ownership_.select(id)) return asynError;
  if (axis_) {
    axis_->traj_->excitation_ = nullptr;
    axis_->excManager_ = nullptr;
  }
  axis_ = axes[id];
  axis_->excManager_ = this;
  axis_->traj_->excitation_ = &generator_;
  selectedAxis_ = id;
  excState_ = excAbortReason_ = 0;
  excProgress_ = excPos_ = excVel_ = excAcc_ = 0;
  // Every selection requires an explicit envelope; do not inherit another axis's limits.
  excMinPos_ = excMaxPos_ = excMaxVel_ = excMaxAcc_ = excMaxLag_ = 0;
  for (double &value : excClearance_) value = std::nan("");
  axisParam_->refreshParamRT(1);
  for (auto *param : excLimitParams_) param->refreshParamRT(1);
  return asynSuccess;
}
bool ecmcExcitationManager::acquire() {
  return axis_ && (ownership_.ownerAxis() == selectedAxis_ || ownership_.acquire());
}
ecmcBackendStatus ecmcExcitationManager::writeExcCommand(unsigned index, void *data,
    size_t bytes, ecmcBackendParamType type) {
  if (!excEnabled_ || !axis_ || !data || bytes != sizeof(int32_t) ||
      type != asynParamInt32 || index >= 3) return asynError;
  int32_t requested;
  memcpy(&requested, data, sizeof(requested));
  if (!requested) return asynSuccess;
  // Command payload is the expected axis ID: selection and execute cannot race
  // into movement of a different axis. Stop uses the same guarded payload.
  if (requested != selectedAxis_ || (index != 1 && ownership_.active())) return asynError;
  int32_t one = 1;
  auto result = axis_->writeExcCommand(index, &one, sizeof(one), type);
  if (result != asynSuccess && ownership_.active() && !axis_->positionExcitationActive())
    ownership_.release(selectedAxis_, !axis_->getTrajBusy());
  return result;
}
void ecmcExcitationManager::cycle() {
  if (!excEnabled_ || !axis_) return;
  axis_->refreshExcStatus();
  if (ownership_.active() && excState_ != 7 && !axis_->autoEnableRequest_ &&
      !axis_->positionExcitationActive() && !axis_->getTrajBusy())
    ownership_.release(selectedAxis_, true);
}
void ecmcExcitationManager::shutdown() {
  if (!axis_ || !ownership_.active()) return;
  // Called by the departing cyclic thread while it still owns the port lock.
  axis_->setEnable(false);
  axis_->traj_->setEnable(false);
  generator_.abort();
  excState_ = 6;
  excAbortReason_ = 6;
  excPos_ = excVel_ = excAcc_ = 0;
  ownership_.release(selectedAxis_, !axis_->getTrajBusy());
  // No subsequent cyclic publication is guaranteed during shutdown.
  for (auto *param : excStatusParams_) if (param) param->refreshParamRT(1);
}
std::shared_ptr<const ecmcDataAccess> ecmcExcitationManager::dataSource(const char *name) {
  if (!excEnabled_ || !name) return {};
  const char *names[] = {"mcu.exc.state", "mcu.exc.progress", "mcu.exc.pos",
                         "mcu.exc.vel", "mcu.exc.acc", "mcu.exc.abortreason"};
  for (unsigned i = 0; i < 6; ++i)
    if (!strcmp(name, names[i]) && excStatusParams_[i]) return excStatusParams_[i]->getDataAccess();
  return {};
}
namespace {
template<unsigned Index>
ecmcBackendStatus writeAxisExcLimit(void *data, size_t bytes, ecmcBackendParamType type,
                            void *userObj) {
  return userObj ? static_cast<ecmcExcitationManager *>(userObj)->writeExcLimit(
      Index, data, bytes, type) : asynError;
}
}

namespace {
template<unsigned Index>
ecmcBackendStatus writeAxisExcWave(void *data, size_t bytes, ecmcBackendParamType type,
                           void *userObj) {
  return userObj ? static_cast<ecmcExcitationManager *>(userObj)->writeExcWave(
      Index, data, bytes, type) : asynError;
}
}

namespace {
template<unsigned Index>
ecmcBackendStatus writeAxisExcCommand(void *data, size_t bytes, ecmcBackendParamType type,
                               void *userObj) {
  return userObj ? static_cast<ecmcExcitationManager *>(userObj)->writeExcCommand(
      Index, data, bytes, type) : asynError;
}
}

int ecmcExcitationManager::createExcCommandParams() {
  const char *names[] = {"mcu.exc.execute", "mcu.exc.stop", "mcu.exc.validate"};
  using Callback = ecmcBackendStatus (*)(void *, size_t, ecmcBackendParamType, void *);
  const Callback callbacks[] = {writeAxisExcCommand<0>, writeAxisExcCommand<1>, writeAxisExcCommand<2>};
  for (unsigned i = 0; i < 3; ++i) {
    if (excCommandParams_[i]) continue;
    int error = createAsynParam(names[i], asynParamInt32, ECMC_EC_S32,
        reinterpret_cast<uint8_t *>(&excCommandValues_[i]), sizeof(int32_t),
        &excCommandParams_[i]);
    if (error) return error;
    excCommandParams_[i]->setExeCmdFunctPtr(callbacks[i], this);
    excCommandParams_[i]->setAllowWriteToEcmc(true);
  }
  return 0;
}







int ecmcExcitationManager::createExcWaveParams() {
  const char *names[] = {"mcu.exc.amp", "mcu.exc.freq",
                         "mcu.exc.duration", "mcu.exc.ramptime",
                         "mcu.exc.mode", "mcu.exc.endfreq"};
  double *values[] = {&excAmp_, &excFreq_, &excDuration_, &excRampTime_,
                      &excWaveformMode_, &excEndFreq_};
  using Callback = ecmcBackendStatus (*)(void *, size_t, ecmcBackendParamType, void *);
  const Callback callbacks[] = {writeAxisExcWave<0>, writeAxisExcWave<1>,
                                 writeAxisExcWave<2>, writeAxisExcWave<3>,
                                 writeAxisExcWave<4>, writeAxisExcWave<5>};
  for (unsigned i = 0; i < 6; ++i) {
    if (excWaveParams_[i]) continue;
    int error = createAsynParam(names[i], asynParamFloat64, ECMC_EC_F64,
        reinterpret_cast<uint8_t *>(values[i]), sizeof(double),
        &excWaveParams_[i]);
    if (error) return error;
    excWaveParams_[i]->setExeCmdFunctPtr(callbacks[i], this);
    excWaveParams_[i]->setAllowWriteToEcmc(true);
  }
  return 0;
}

ecmcBackendStatus ecmcExcitationManager::writeExcWave(unsigned index, void *data,
                                     size_t bytes, ecmcBackendParamType type) {
  if (!data || index >= 6 || bytes != sizeof(double) ||
      type != asynParamFloat64 || !excEnabled_ || settingsLocked())
    return asynError;
  double value = 0;
  memcpy(&value, data, sizeof(value));
  if (!std::isfinite(value) || value < 0 ||
      ((index == 1 || index == 2 || index == 5) && value == 0) ||
      (index == 4 && (value > 3 || value != std::floor(value))))
    return asynError;
  double *values[] = {&excAmp_, &excFreq_, &excDuration_, &excRampTime_,
                      &excWaveformMode_, &excEndFreq_};
  *values[index] = value;
  if (appModeStat == ECMC_MODE_RUNTIME) excWaveParams_[index]->refreshParamRT(1);
  else excWaveParams_[index]->refreshParam(1);
  return asynSuccess;
}

int ecmcExcitationManager::createExcLimitParams() {
  const char *names[] = {"mcu.exc.minpos", "mcu.exc.maxpos",
                         "mcu.exc.maxvel", "mcu.exc.maxacc",
                         "mcu.exc.maxlag"};
  double *values[] = {&excMinPos_, &excMaxPos_, &excMaxVel_,
                      &excMaxAcc_, &excMaxLag_};
  using Callback = ecmcBackendStatus (*)(void *, size_t, ecmcBackendParamType, void *);
  const Callback callbacks[] = {writeAxisExcLimit<0>, writeAxisExcLimit<1>,
      writeAxisExcLimit<2>, writeAxisExcLimit<3>, writeAxisExcLimit<4>};
  for (unsigned i = 0; i < 5; ++i) {
    if (excLimitParams_[i]) continue;
    int error = createAsynParam(names[i], asynParamFloat64, ECMC_EC_F64,
        reinterpret_cast<uint8_t *>(values[i]), sizeof(double),
        &excLimitParams_[i]);
    if (error) return error;
    excLimitParams_[i]->setExeCmdFunctPtr(callbacks[i], this);
    excLimitParams_[i]->setAllowWriteToEcmc(true);
  }
  return 0;
}

ecmcBackendStatus ecmcExcitationManager::writeExcLimit(unsigned index, void *data,
                                      size_t bytes, ecmcBackendParamType type) {
  if (!data || index >= 5 || bytes != sizeof(double) ||
      type != asynParamFloat64 || !excEnabled_ || settingsLocked())
    return asynError;
  double value = 0;
  memcpy(&value, data, sizeof(value));
  // Allow individual settings to be staged from their invalid startup
  // defaults. The complete envelope is validated on every start.
  if (!std::isfinite(value) || (index >= 2 && value <= 0))
    return asynError;
  double *values[] = {&excMinPos_, &excMaxPos_, &excMaxVel_,
                      &excMaxAcc_, &excMaxLag_};
  *values[index] = value;
  if (excLimitParams_[index]) {
    if (appModeStat == ECMC_MODE_RUNTIME) excLimitParams_[index]->refreshParamRT(1);
    else excLimitParams_[index]->refreshParam(1);
  }
  return asynSuccess;
}

int ecmcExcitationManager::createExcStatusParams() {
  if (!excStatusParams_[0]) {
    int error = createAsynParam("mcu.exc.state", asynParamInt32,
        ECMC_EC_S32, reinterpret_cast<uint8_t *>(&excState_),
        sizeof(excState_), &excStatusParams_[0]);
    if (error) return error;
    excStatusParams_[0]->setAllowWriteToEcmc(false);
  }
  if (!excStatusParams_[5]) {
    int error = createAsynParam("mcu.exc.abortreason", asynParamInt32,
        ECMC_EC_S32, reinterpret_cast<uint8_t *>(&excAbortReason_),
        sizeof(excAbortReason_), &excStatusParams_[5]);
    if (error) return error;
  }
  const char *names[] = {"mcu.exc.progress", "mcu.exc.pos",
                         "mcu.exc.vel", "mcu.exc.acc"};
  double *values[] = {&excProgress_, &excPos_, &excVel_, &excAcc_};
  for (unsigned i = 0; i < 4; ++i) {
    if (excStatusParams_[i+1]) continue;
    int error = createAsynParam(names[i], asynParamFloat64, ECMC_EC_F64,
        reinterpret_cast<uint8_t *>(values[i]), sizeof(double),
        &excStatusParams_[i+1]);
    if (error) return error;
    excStatusParams_[i+1]->setAllowWriteToEcmc(false);
  }
  const char *clearanceNames[] = {"mcu.exc.boundvel", "mcu.exc.boundacc",
      "mcu.exc.stopdec", "mcu.exc.stopjerk", "mcu.exc.stopmargin",
      "mcu.exc.effectivelo", "mcu.exc.effectivehi", "mcu.exc.origin"};
  for (unsigned i=0; i<8; ++i) {
    if (excClearanceParams_[i]) continue;
    excClearance_[i] = std::nan("");
    int error = createAsynParam(clearanceNames[i], asynParamFloat64, ECMC_EC_F64,
        reinterpret_cast<uint8_t *>(&excClearance_[i]), sizeof(double),
        &excClearanceParams_[i]);
    if (error) return error;
    excClearanceParams_[i]->setAllowWriteToEcmc(false);
  }
  return 0;
}


void ecmcExcitationManager::detach(ecmcAxisBase *axis) {
  // Axis destruction is configuration-only, serialized against runtime.
  if (axis_ != axis) return;
  generator_.abort();
  ownership_.release(selectedAxis_, true);
  ownership_.clearSelection();
  axis_ = nullptr;
  selectedAxis_ = -1;
}
