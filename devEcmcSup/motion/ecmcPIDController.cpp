/*************************************************************************\
* Copyright (c) 2019 European Spallation Source ERIC
* ecmc is distributed subject to a Software License Agreement found
* in file LICENSE that is included with this distribution.
*
*  ecmcPIDController.cpp
*
*  Created on: Mar 14, 2016
*      Author: anderssandstrom
*
\*************************************************************************/

#include "ecmcPIDController.h"
#ifdef ECMC_NATIVE_RUNTIME
namespace {
constexpr auto asynParamFloat64 = ecmcBackendFloat64;
constexpr auto asynSuccess = ecmcBackendSuccess;
constexpr auto asynError = ecmcBackendError;
}
#endif
#include "ecmcErrorsList.h"
#include "ecmcRtLogger.h"
#include <cmath>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define ecmcRtLoggerLogInfo(...) \
  ECMC_RT_LOG_AXIS_PID_INFO((data_ ? data_->status_.axisId : -1), __VA_ARGS__)
#define ecmcRtLoggerLogError(...) \
  ECMC_RT_LOG_AXIS_PID_ERROR((data_ ? data_->status_.axisId : -1), __VA_ARGS__)
#define ecmcRtLoggerLogWarning(...) \
  ECMC_RT_LOG_AXIS_PID_WARNING((data_ ? data_->status_.axisId : -1), __VA_ARGS__)

ecmcPIDController::ecmcPIDController(ecmcBackendPort *asynPortDriver,
                                     ecmcAxisData       &axisData,
                                     double              sampleTime)
  : ecmcError(&(axisData.status_.errorCode),
              &(axisData.status_.warningCode)) {
  data_ = &axisData;
  setExternalPtrs(&(data_->status_.errorCode), &(data_->status_.warningCode));
  initVars();
  sampleTime_ = sampleTime;
  asynPortDriver_ = asynPortDriver;
  int errorCode = initAsyn();
  if (errorCode) {
    setErrorID(__FILE__, __FUNCTION__, __LINE__, errorCode);
  }
}

ecmcPIDController::ecmcPIDController(ecmcBackendPort *asynPortDriver,
                                     ecmcAxisData       &axisData,
                                     double              kp,
                                     double              ki,
                                     double              kd,
                                     double              kff,
                                     double              sampleTime,
                                     double              outMax,
                                     double              outMin)
  : ecmcError(&(axisData.status_.errorCode),
              &(axisData.status_.warningCode)) {
  data_ = &axisData;
  setExternalPtrs(&(data_->status_.errorCode), &(data_->status_.warningCode));
  initVars();
  asynPortDriver_ = asynPortDriver;
  int errorCode = initAsyn();
  if (errorCode) {
    setErrorID(__FILE__, __FUNCTION__, __LINE__, errorCode);
  }
  kp_         = kp;
  ki_         = ki;
  kd_         = kd;
  kff_        = kff;
  outputMax_  = outMax;
  outputMin_  = outMin;
  sampleTime_ = sampleTime;
}

void ecmcPIDController::initVars() {
  errorReset();
  outputP_            = 0;
  outputI_            = 0;
  outputD_            = 0;
  outputIMax_         = 0;  // For integrator
  outputIMin_         = 0;
  outputMax_          = 0;  // For combined PID output
  outputMin_          = 0;
  ff_                 = 0;
  controllerErrorOld_ = 0;
  kp_                 = 0;
  ki_                 = 0;
  kd_                 = 0;
  kff_                = 0;
  sampleTime_         = 0;
  settingMade_        = false;
  asynPortDriver_     = NULL;
  asynKp_             = NULL;
  asynKi_             = NULL;
  asynKd_             = NULL;
  asynKff_            = NULL;
  kp_inner_           = 0;
  ki_inner_           = 0;
  kd_inner_           = 0;
  innerTol_           = 0;
  resetIAtTrajBusy_   = false;
  freezeIAtTrajBusy_  = false;
  notchEnabled_       = false;
  notchStateValid_    = false;
  notchFrequencyHz_   = 0;
  notchQ_             = 0;
  notchB0_            = 1;
  notchB1_            = 0;
  notchB2_            = 0;
  notchA1_            = 0;
  notchA2_            = 0;
  notchX1_            = 0;
  notchX2_            = 0;
  notchY1_            = 0;
  notchY2_            = 0;
  notchConfigSequence_.store(0, std::memory_order_relaxed);
  notchAppliedSequence_ = 0;
  notchRequestedEnable_.store(false, std::memory_order_relaxed);
  notchRequestedFrequencyHz_.store(0, std::memory_order_relaxed);
  notchRequestedQ_.store(0, std::memory_order_relaxed);
  notchRequestedB0_.store(1, std::memory_order_relaxed);
  notchRequestedB1_.store(0, std::memory_order_relaxed);
  notchRequestedB2_.store(0, std::memory_order_relaxed);
  notchRequestedA1_.store(0, std::memory_order_relaxed);
  notchRequestedA2_.store(0, std::memory_order_relaxed);
}

ecmcPIDController::~ecmcPIDController() {
#ifdef ECMC_NATIVE_RUNTIME
  if (asynPortDriver_) {
    for (auto *item : {asynKp_, asynKi_, asynKd_, asynKff_}) asynPortDriver_->removeItem(item);
  }
#endif
}

void ecmcPIDController::reset() {
  outputP_                   = 0;
  outputI_                   = 0;
  outputD_                   = 0;
  ff_                        = 0;
  controllerErrorOld_        = 0;
  data_->status_.cntrlOutput = 0;
  resetNotchState();
}

void ecmcPIDController::resetI() {
  outputI_ = 0;
}

void ecmcPIDController::setIRange(double iMax, double iMin) {
  if ((iMax != 0) || (iMin != 0))settingMade_ = true;
  outputIMax_ = iMax;
  outputIMin_ = iMin;
}

double ecmcPIDController::getOutPPart() {
  return outputP_;
}

double ecmcPIDController::getOutIPart() {
  return outputI_;
}

double ecmcPIDController::getOutDPart() {
  return outputD_;
}

double ecmcPIDController::getOutFFPart() {
  return ff_;
}

double ecmcPIDController::getOutTot() {
  return data_->status_.cntrlOutput;
}

void ecmcPIDController::setKp(double kp) {
  if (kp != 0)settingMade_ = true;
  kp_ = kp;
  asynKp_->refreshParam(1);
}

void ecmcPIDController::setKi(double ki) {
  if (ki != 0)settingMade_ = true;
  ki_ = ki;
  asynKi_->refreshParam(1);
}

void ecmcPIDController::setKd(double kd) {
  if (kd != 0)settingMade_ = true;
  kd_ = kd;
  asynKd_->refreshParam(1);
}

void ecmcPIDController::setKff(double kff) {
  if (kff != 0)settingMade_ = true;
  kff_ = kff;
  asynKff_->refreshParam(1);
}

int ecmcPIDController::setNotch(double frequencyHz,
                                double q,
                                bool   enable) {
  // Preserve the original explicit bypass command, including after tuning.
  if (!enable && frequencyHz == 0 && q == 0) {
    unsigned int sequence = notchConfigSequence_.load(std::memory_order_relaxed);
    if ((sequence & 1U) ||
        !notchConfigSequence_.compare_exchange_strong(
          sequence, sequence + 1U, std::memory_order_acq_rel,
          std::memory_order_relaxed)) {
      return ERROR_CNTRL_INVALID_NOTCH;
    }
    notchRequestedEnable_.store(false, std::memory_order_relaxed);
    notchConfigSequence_.fetch_add(1, std::memory_order_release);
    return 0;
  }

  const double sampleTime =
    data_ && data_->status_.sampleTime > 0 ? data_->status_.sampleTime : sampleTime_;
  if (!std::isfinite(frequencyHz) || !std::isfinite(q) ||
      !std::isfinite(sampleTime) || frequencyHz <= 0 || q <= 0 ||
      sampleTime <= 0 || frequencyHz >= 0.5 / sampleTime) {
    return ERROR_CNTRL_INVALID_NOTCH;
  }

  const double pi = 3.14159265358979323846;
  const double omega = 2.0 * pi * frequencyHz * sampleTime;
  const double alpha = std::sin(omega) / (2.0 * q);
  const double a0 = 1.0 + alpha;
  if (!std::isfinite(alpha) || !std::isfinite(a0) || a0 <= 0) {
    return ERROR_CNTRL_INVALID_NOTCH;
  }

  const double b0 = 1.0 / a0;
  const double b1 = -2.0 * std::cos(omega) / a0;
  const double a2 = (1.0 - alpha) / a0;
  // Strict second-order Schur stability after coefficient rounding.
  // Reject degenerate filters near DC/Nyquist or extreme Q.
  if (!std::isfinite(b0) || !std::isfinite(b1) ||
      !std::isfinite(a2) || std::abs(a2) >= 1.0 ||
      1.0 + b1 + a2 <= 0.0 || 1.0 - b1 + a2 <= 0.0) {
    return ERROR_CNTRL_INVALID_NOTCH;
  }
  // Claim the publication slot; concurrent writers must not interleave.
  unsigned int sequence = notchConfigSequence_.load(std::memory_order_relaxed);
  if ((sequence & 1U) ||
      !notchConfigSequence_.compare_exchange_strong(
        sequence, sequence + 1U, std::memory_order_acq_rel,
        std::memory_order_relaxed)) {
    return ERROR_CNTRL_INVALID_NOTCH;
  }
  notchRequestedFrequencyHz_.store(frequencyHz, std::memory_order_relaxed);
  notchRequestedQ_.store(q, std::memory_order_relaxed);
  notchRequestedB0_.store(b0, std::memory_order_relaxed);
  notchRequestedB1_.store(b1, std::memory_order_relaxed);
  notchRequestedB2_.store(b0, std::memory_order_relaxed);
  notchRequestedA1_.store(b1, std::memory_order_relaxed);
  notchRequestedA2_.store(a2, std::memory_order_relaxed);
  notchRequestedEnable_.store(enable, std::memory_order_relaxed);
  notchConfigSequence_.fetch_add(1, std::memory_order_release);
  if (enable) {
    settingMade_ = true;
  }
  return 0;
}

void ecmcPIDController::applyPendingNotchConfig() {
  const unsigned int before =
    notchConfigSequence_.load(std::memory_order_acquire);
  if ((before & 1U) || before == notchAppliedSequence_) {
    return;
  }

  const bool enabled = notchRequestedEnable_.load(std::memory_order_relaxed);
  const double frequency =
    notchRequestedFrequencyHz_.load(std::memory_order_relaxed);
  const double q = notchRequestedQ_.load(std::memory_order_relaxed);
  const double b0 = notchRequestedB0_.load(std::memory_order_relaxed);
  const double b1 = notchRequestedB1_.load(std::memory_order_relaxed);
  const double b2 = notchRequestedB2_.load(std::memory_order_relaxed);
  const double a1 = notchRequestedA1_.load(std::memory_order_relaxed);
  const double a2 = notchRequestedA2_.load(std::memory_order_relaxed);
  // Keep payload reads before the final sequence validation.
  std::atomic_thread_fence(std::memory_order_acquire);
  if (notchConfigSequence_.load(std::memory_order_relaxed) != before) {
    return;
  }

  notchEnabled_ = enabled;
  notchFrequencyHz_ = frequency;
  notchQ_ = q;
  notchB0_ = b0;
  notchB1_ = b1;
  notchB2_ = b2;
  notchA1_ = a1;
  notchA2_ = a2;
  notchAppliedSequence_ = before;
  resetNotchState();
}

void ecmcPIDController::resetNotchState() {
  notchStateValid_ = false;
  notchX1_ = notchX2_ = 0;
  notchY1_ = notchY2_ = 0;
}

double ecmcPIDController::applyNotch(double input) {
  // Do not retain non-finite samples in the recursive filter history.
  // Preserve the existing controller fault propagation for this cycle.
  if (!std::isfinite(input)) {
    resetNotchState();
    return input;
  }
  if (!notchStateValid_) {
    // The notch has unity DC gain. Initializing every delay to the current
    // value makes enable/reset bumpless for a stationary axis.
    notchX1_ = notchX2_ = input;
    notchY1_ = notchY2_ = input;
    notchStateValid_ = true;
    return input;
  }

  const double output = notchB0_ * input + notchB1_ * notchX1_ +
                        notchB2_ * notchX2_ - notchA1_ * notchY1_ -
                        notchA2_ * notchY2_;
  if (!std::isfinite(output)) {
    resetNotchState();
    return output;
  }
  notchX2_ = notchX1_;
  notchX1_ = input;
  notchY2_ = notchY1_;
  notchY1_ = output;
  return output;
}

bool ecmcPIDController::axisUsesEcmcPositionController() const {
  if (!data_) {
    return false;
  }

  return data_->control_.drvMode == ECMC_DRV_MODE_CSV ||
         (data_->control_.drvMode == ECMC_DRV_MODE_CSP &&
          data_->control_.cspDrvEncIndex >= 0);
}

void ecmcPIDController::logRuntimeGainChange(const char *name,
                                             double      value) {
  if (!data_ || !data_->status_.statusWord_.inrealtime) {
    return;
  }

  ecmcLogAxisSetting(data_->status_.axisId, name, value);
}

bool ecmcPIDController::warnRuntimeKpZero(const char *name,
                                          double      value) {
  if (!data_ || !data_->status_.statusWord_.inrealtime ||
      value != 0 || !axisUsesEcmcPositionController()) {
    return false;
  }

  ecmcLogAxisZeroGain(data_->status_.axisId, name, ECMC_RT_LOG_SOURCE_UNKNOWN);
  return true;
}

ecmcBackendStatus ecmcPIDController::writeGainFromAsyn(
  void         *data,
  size_t        bytes,
  ecmcBackendParamType asynParType,
  const char   *name,
  void (ecmcPIDController::*setter)(double)) {
  if (!data || bytes != sizeof(double) ||
      asynParType != asynParamFloat64) {
    return asynError;
  }

  double value = 0;
  memcpy(&value, data, sizeof(value));
  (this->*setter)(value);
  if (strcmp(name, "controller.kp") != 0 ||
      !warnRuntimeKpZero(name, value)) {
    logRuntimeGainChange(name, value);
  }
  return asynSuccess;
}

ecmcBackendStatus ecmcPIDController::asynWriteKp(void         *data,
                                          size_t        bytes,
                                          ecmcBackendParamType asynParType,
                                          void         *userObj) {
  if (!userObj) {
    return asynError;
  }
  return static_cast<ecmcPIDController *>(userObj)->writeGainFromAsyn(
    data, bytes, asynParType, "controller.kp", &ecmcPIDController::setKp);
}

ecmcBackendStatus ecmcPIDController::asynWriteKi(void         *data,
                                          size_t        bytes,
                                          ecmcBackendParamType asynParType,
                                          void         *userObj) {
  if (!userObj) {
    return asynError;
  }
  return static_cast<ecmcPIDController *>(userObj)->writeGainFromAsyn(
    data, bytes, asynParType, "controller.ki", &ecmcPIDController::setKi);
}

ecmcBackendStatus ecmcPIDController::asynWriteKd(void         *data,
                                          size_t        bytes,
                                          ecmcBackendParamType asynParType,
                                          void         *userObj) {
  if (!userObj) {
    return asynError;
  }
  return static_cast<ecmcPIDController *>(userObj)->writeGainFromAsyn(
    data, bytes, asynParType, "controller.kd", &ecmcPIDController::setKd);
}

ecmcBackendStatus ecmcPIDController::asynWriteKff(void         *data,
                                           size_t        bytes,
                                           ecmcBackendParamType asynParType,
                                           void         *userObj) {
  if (!userObj) {
    return asynError;
  }
  return static_cast<ecmcPIDController *>(userObj)->writeGainFromAsyn(
    data, bytes, asynParType, "controller.kff", &ecmcPIDController::setKff);
}

void ecmcPIDController::setResetIAtTrajBusy(bool enable) {
  resetIAtTrajBusy_ = enable;
}

void ecmcPIDController::setFreezeIAtTrajBusy(bool enable) {
  freezeIAtTrajBusy_ = enable;
}

bool ecmcPIDController::getResetIAtTrajBusy() {
  return resetIAtTrajBusy_;
}

bool ecmcPIDController::getFreezeIAtTrajBusy() {
  return freezeIAtTrajBusy_;
}

void ecmcPIDController::setOutMax(double outMax) {
  if (outMax != 0)settingMade_ = true;
  outputMax_ = outMax;
}

void ecmcPIDController::setOutMin(double outMin) {
  if (outMin != 0)settingMade_ = true;
  outputMin_ = outMin;
}

void ecmcPIDController::setIOutMax(double outMax) {
  if (outMax != 0)settingMade_ = true;
  outputIMax_ = outMax;
}

void ecmcPIDController::setIOutMin(double outMin) {
  if (outMin != 0)settingMade_ = true;
  outputIMin_ = outMin;
}

double ecmcPIDController::control(double posError, double ff) {
  // Simple PID loop with FF.
  // Consider to make base class to derive other controller types

  if (!data_->status_.statusWord_.enable || data_->interlocks_.driveSummaryInterlock) {
    reset();
    return 0;
  }

  // Default control params
  applyPendingNotchConfig();
  kp_use_ = kp_;
  ki_use_ = ki_;
  kd_use_ = kd_;

  // Use other control params if distance to target is less than innerTol_
  if (innerTol_ > 0) { // tolerance must be higher than 0
    if (std::abs(data_->status_.currentTargetPosition -
                 data_->status_.currentPositionActual) < innerTol_) {
      kp_use_ = kp_inner_;
      ki_use_ = ki_inner_;
      kd_use_ = kd_inner_;
    }
  }

  ff_      = ff * kff_;
  outputP_ = posError * kp_use_;
  const bool internalTrajBusy =
    !data_->status_.statusWord_.trajsource &&
    data_->status_.statusWord_.localBusy;
  if (internalTrajBusy && resetIAtTrajBusy_) {
    outputI_ = 0;
  } else if (!(internalTrajBusy && freezeIAtTrajBusy_)) {
    outputI_ = outputI_ + posError * ki_use_;
  }

  // Enabled only when limits differ and max>min
  if ((outputIMax_ != outputIMin_) && (outputIMax_ > outputIMin_)) {
    if (outputI_ > outputIMax_) {
      outputI_ = outputIMax_;
    }

    if (outputI_ < outputIMin_) {
      outputI_ = outputIMin_;
    }
  }
  outputD_ =
    (posError - controllerErrorOld_) * kd_use_;
  double feedbackOutput = outputP_ + outputI_ + outputD_;
  if (notchEnabled_) {
    feedbackOutput = applyNotch(feedbackOutput);
  }
  data_->status_.cntrlOutput = feedbackOutput + ff_;

  // Enabled only when limits differ and max>min
  if ((outputMax_ != outputMin_) && (outputMax_ > outputMin_)) {
    if (data_->status_.cntrlOutput > outputMax_) {
      data_->status_.cntrlOutput = outputMax_;
    }

    if (data_->status_.cntrlOutput < outputMin_) {
      data_->status_.cntrlOutput = outputMin_;
    }
  }
  controllerErrorOld_ = posError;
  return data_->status_.cntrlOutput;
}

int ecmcPIDController::validate() {
  if (data_->status_.sampleTime <= 0) {
    return setErrorID(__FILE__,
                      __FUNCTION__,
                      __LINE__,
                      ERROR_CNTRL_INVALID_SAMPLE_TIME);
  }

  if ((asynKp_ == NULL) || (asynKi_ == NULL) || (asynKd_ == NULL) ||
      (asynKff_ == NULL)) {
    ecmcRtLoggerLogError("%s/%s:%d: ERROR: Axis[%d]: Kp, Ki, Kd, or Kff asyn parameter is NULL.\n",
           __FILE__,
           __FUNCTION__,
           __LINE__,
           data_->status_.axisId);
    return setErrorID(__FILE__,
                      __FUNCTION__,
                      __LINE__,
                      ERROR_MAIN_ASYN_PORT_DRIVER_NULL);
  }
  return 0;
}

double ecmcPIDController::getKp() {
  return kp_;
}

double ecmcPIDController::getKi() {
  return ki_;
}

double ecmcPIDController::getKd() {
  return kd_;
}

double ecmcPIDController::getKff() {
  return kff_;
}

double ecmcPIDController::getNotchFrequency() {
  return notchRequestedFrequencyHz_.load(std::memory_order_acquire);
}

double ecmcPIDController::getNotchQ() {
  return notchRequestedQ_.load(std::memory_order_acquire);
}

bool ecmcPIDController::getNotchEnable() {
  return notchRequestedEnable_.load(std::memory_order_acquire);
}

double ecmcPIDController::getIOutMax() {
  return outputIMax_;
}

double ecmcPIDController::getIOutMin() {
  return outputIMin_;
}

double ecmcPIDController::getOutMax() {
  return outputMax_;
}

double ecmcPIDController::getOutMin() {
  return outputMin_;
}

double ecmcPIDController::getInnerKp() {
  return kp_inner_;
}

double ecmcPIDController::getInnerKi() {
  return ki_inner_;
}

double ecmcPIDController::getInnerKd() {
  return kd_inner_;
}

double ecmcPIDController::getInnerTol() {
  return innerTol_;
}

bool ecmcPIDController::getSettingMade() {
  return settingMade_;
}

int ecmcPIDController::initAsyn() {
  // Add Asynparms for new encoder
  if (asynPortDriver_ == NULL) {
    ecmcRtLoggerLogError("%s/%s:%d: ERROR: Axis[%d]: AsynPortDriver object is NULL (0x%x).\n",
           __FILE__,
           __FUNCTION__,
           __LINE__,
           data_->status_.axisId,
           ERROR_AXIS_ASYN_PORT_OBJ_NULL);
    return ERROR_AXIS_ASYN_PORT_OBJ_NULL;
  }

  char  buffer[EC_MAX_OBJECT_PATH_CHAR_LENGTH];
  char *name                  = NULL;
  unsigned int charCount      = 0;
  ecmcBackendDataItem *paramTemp = NULL;

  // Kp
  charCount = snprintf(buffer,
                       sizeof(buffer),
                       ECMC_AX_STR "%d." ECMC_ASYN_CNTRL_KP_NAME,
                       data_->status_.axisId);

  if (charCount >= sizeof(buffer) - 1) {
    ecmcRtLoggerLogError(
      "%s/%s:%d: ERROR: Axis[%d]: Failed to generate %s; buffer too small (0x%x).\n",
      __FILE__,
      __FUNCTION__,
      __LINE__,
      data_->status_.axisId,
      ECMC_AX_STR "%d." ECMC_ASYN_CNTRL_KP_NAME "%d",
      ERROR_AXIS_ASYN_PRINT_TO_BUFFER_FAIL);
    return ERROR_AXIS_ASYN_PRINT_TO_BUFFER_FAIL;
  }

  name      = buffer;
  paramTemp = asynPortDriver_->addNewAvailParam(name,
                                                asynParamFloat64,
                                                (uint8_t *)&kp_,
                                                8,
                                                ECMC_EC_F64,
                                                0);

  if (!paramTemp) {
    ecmcRtLoggerLogError(
      "%s/%s:%d: ERROR: Axis[%d]: Failed to create default parameter for %s.\n",
      __FILE__,
      __FUNCTION__,
      __LINE__,
      data_->status_.axisId,
      name);
    return ERROR_MAIN_ASYN_CREATE_PARAM_FAIL;
  }
  paramTemp->setAllowWriteToEcmc(true);
  paramTemp->setExeCmdFunctPtr(asynWriteKp, this);
  paramTemp->refreshParam(1);
  asynKp_ = paramTemp;

  // Ki
  charCount = snprintf(buffer,
                       sizeof(buffer),
                       ECMC_AX_STR "%d." ECMC_ASYN_CNTRL_KI_NAME,
                       data_->status_.axisId);

  if (charCount >= sizeof(buffer) - 1) {
    ecmcRtLoggerLogError(
      "%s/%s:%d: ERROR: Axis[%d]: Failed to generate %s; buffer too small (0x%x).\n",
      __FILE__,
      __FUNCTION__,
      __LINE__,
      data_->status_.axisId,
      ECMC_AX_STR "%d." ECMC_ASYN_CNTRL_KP_NAME "%d",
      ERROR_AXIS_ASYN_PRINT_TO_BUFFER_FAIL);
    return ERROR_AXIS_ASYN_PRINT_TO_BUFFER_FAIL;
  }

  name      = buffer;
  paramTemp = asynPortDriver_->addNewAvailParam(name,
                                                asynParamFloat64,
                                                (uint8_t *)&ki_,
                                                8,
                                                ECMC_EC_F64,
                                                0);

  if (!paramTemp) {
    ecmcRtLoggerLogError(
      "%s/%s:%d: ERROR: Axis[%d]: Failed to create default parameter for %s.\n",
      __FILE__,
      __FUNCTION__,
      __LINE__,
      data_->status_.axisId,
      name);
    return ERROR_MAIN_ASYN_CREATE_PARAM_FAIL;
  }

  paramTemp->setAllowWriteToEcmc(true);
  paramTemp->setExeCmdFunctPtr(asynWriteKi, this);
  paramTemp->refreshParam(1);
  asynKi_ = paramTemp;

  // Kd
  charCount = snprintf(buffer,
                       sizeof(buffer),
                       ECMC_AX_STR "%d." ECMC_ASYN_CNTRL_KD_NAME,
                       data_->status_.axisId);

  if (charCount >= sizeof(buffer) - 1) {
    ecmcRtLoggerLogError(
      "%s/%s:%d: ERROR: Axis[%d]: Failed to generate %s; buffer too small (0x%x).\n",
      __FILE__,
      __FUNCTION__,
      __LINE__,
      data_->status_.axisId,
      ECMC_AX_STR "%d." ECMC_ASYN_CNTRL_KP_NAME "%d",
      ERROR_AXIS_ASYN_PRINT_TO_BUFFER_FAIL);
    return ERROR_AXIS_ASYN_PRINT_TO_BUFFER_FAIL;
  }

  name      = buffer;
  paramTemp = asynPortDriver_->addNewAvailParam(name,
                                                asynParamFloat64,
                                                (uint8_t *)&kd_,
                                                8,
                                                ECMC_EC_F64,
                                                0);

  if (!paramTemp) {
    ecmcRtLoggerLogError(
      "%s/%s:%d: ERROR: Axis[%d]: Failed to create default parameter for %s.\n",
      __FILE__,
      __FUNCTION__,
      __LINE__,
      data_->status_.axisId,
      name);
    return ERROR_MAIN_ASYN_CREATE_PARAM_FAIL;
  }

  paramTemp->setAllowWriteToEcmc(true);
  paramTemp->setExeCmdFunctPtr(asynWriteKd, this);
  paramTemp->refreshParam(1);
  asynKd_ = paramTemp;

  // Kff
  charCount = snprintf(buffer,
                       sizeof(buffer),
                       ECMC_AX_STR "%d." ECMC_ASYN_CNTRL_KFF_NAME,
                       data_->status_.axisId);

  if (charCount >= sizeof(buffer) - 1) {
    ecmcRtLoggerLogError(
      "%s/%s:%d: ERROR: Axis[%d]: Failed to generate %s; buffer too small (0x%x).\n",
      __FILE__,
      __FUNCTION__,
      __LINE__,
      data_->status_.axisId,
      ECMC_AX_STR "%d." ECMC_ASYN_CNTRL_KP_NAME "%d",
      ERROR_AXIS_ASYN_PRINT_TO_BUFFER_FAIL);
    return ERROR_AXIS_ASYN_PRINT_TO_BUFFER_FAIL;
  }

  name      = buffer;
  paramTemp = asynPortDriver_->addNewAvailParam(name,
                                                asynParamFloat64,
                                                (uint8_t *)&kff_,
                                                8,
                                                ECMC_EC_F64,
                                                0);

  if (!paramTemp) {
    ecmcRtLoggerLogError(
      "%s/%s:%d: ERROR: Axis[%d]: Failed to create default parameter for %s.\n",
      __FILE__,
      __FUNCTION__,
      __LINE__,
      data_->status_.axisId,
      name);
    return ERROR_MAIN_ASYN_CREATE_PARAM_FAIL;
  }

  paramTemp->setAllowWriteToEcmc(true);
  paramTemp->setExeCmdFunctPtr(asynWriteKff, this);
  paramTemp->refreshParam(1);
  asynKff_ = paramTemp;

  return 0;
}

void ecmcPIDController::setInnerCtrlParams(double kp,
                                           double ki,
                                           double kd,
                                           double tol) {
  kp_inner_ =  kp;
  ki_inner_ =  ki;
  kd_inner_ =  kd;
  innerTol_ = tol;
}
