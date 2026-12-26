/*************************************************************************\
* Copyright (c) 2024 Paul Scherrer Institut
* ecmc is distributed subject to a Software License Agreement found
* in file LICENSE that is included with this distribution.
*
*  ecmcPVTController.cpp
*
*  Created on: September 04, 2024
*      Author: anderssandstrom
*
\*************************************************************************/

#include "ecmcPVTController.h"
#include "ecmcEcEntry.h"
#ifdef ECMC_NATIVE_RUNTIME
namespace { constexpr auto asynParamInt32 = ecmcBackendInt32; }
#endif
#include "ecmcRtLogger.h"
#include <cmath>

#define ecmcRtLoggerLogDebug(...) \
  ECMC_RT_LOG_AXIS_PVT_DEBUG(-1, __VA_ARGS__)

namespace {
const char* pvtStateToString(ecmcPVTSMType state) {
  switch (state) {
  case ECMC_PVT_IDLE:
    return "ECMC_PVT_IDLE";
  case ECMC_PVT_ENABLE_AXES:
    return "ECMC_PVT_ENABLE_AXES";
  case ECMC_PVT_TRIGG_MOVE_AXES_TO_START:
    return "ECMC_PVT_TRIGG_MOVE_AXES_TO_START";
  case ECMC_PVT_WAIT_FOR_AXES_TO_REACH_START:
    return "ECMC_PVT_WAIT_FOR_AXES_TO_REACH_START";
  case ECMC_PVT_TRIGG_PVT:
    return "ECMC_PVT_TRIGG_PVT";
  case ECMC_PVT_EXECUTE_PVT:
    return "ECMC_PVT_EXECUTE_PVT";
  case ECMC_PVT_ABORT:
    return "ECMC_PVT_ABORT";
  case ECMC_PVT_ERROR:
    return "ECMC_PVT_ERROR";
  default:
    return "ECMC_PVT_UNKNOWN";
  }
}
}  // namespace

ecmcPVTController::ecmcPVTController(ecmcBackendPort *asynPortDriver,
                                     double sampleTime) {
  asynPortDriver_ = asynPortDriver;
  asynSoftTrigger_ = NULL;
  sampleTime_     = sampleTime;
  halfSampleTime_ = sampleTime / 2;
  nextTime_       = 0;
  endTime_        = 0;
  executeOld_     = 0;
  execute_        = 0;
  state_          = ECMC_PVT_IDLE;
  stateOld_       = ECMC_PVT_IDLE;
  busy_           = 0;
  startPositions_.reserve(ECMC_MAX_AXES);
  axes_.reserve(ECMC_MAX_AXES);
  pvtObjs_.reserve(ECMC_MAX_AXES);
  triggerDefined_ = 0;
  triggerEcEntryIndex_ = 0;
  triggerCount_        = 0;
  triggerStartTime_    = 0;
  triggerEndTime_      = 0;
  triggerTimeBetween_  = 0;
  triggerValidatedOK_  = false;
  triggerCurrentId_    = 0;
  setTriggerDuration(0.1);
  newTrg_              = 0;
  triggerOutputHigh_   = false;
  axesBusyState_       = false;
  axesBusyStateValid_  = false;
  softTrigger_         = 0;
  clearPVTAxes();
  int errorCode        = initAsyn();
  if (errorCode) {
    setErrorID(errorCode);
  }
}

ecmcPVTController::~ecmcPVTController() {
#ifdef ECMC_NATIVE_RUNTIME
  if (asynPortDriver_) asynPortDriver_->removeItem(asynSoftTrigger_);
#endif
}

void ecmcPVTController::addAxis(ecmcAxisBase* axis) {
  axes_.push_back(axis);
  pvtObjs_.push_back(axis ? axis->getPVTObject() : NULL);
  // Allocate start-position storage during configuration, not during RT startup.
  startPositions_.push_back(0.0);
  axesBusyStateValid_ = false;
  if(axis) {
    ECMC_RT_LOG_AXIS_PVT_DEBUG(axis->getAxisID(),
                               "%s/%s:%d: DEBUG: PVT controller: axis[%d] added.\n",
                               __FILE__,
                               __FUNCTION__,
                               __LINE__,
                               axis->getAxisID());
  } else {
    ecmcRtLoggerLogDebug("%s/%s:%d: DEBUG: PVT controller: NULL axis reference added.\n",
                         __FILE__,
                         __FUNCTION__,
                         __LINE__);
  }
}

void ecmcPVTController::clearPVTAxes() {
  // The abort state needs its bindings until all trajectories are idle.
  if (busy_) return;
  // make sure global PVT busy is not high
  setAxesBusy(false);
  axes_.clear();
  pvtObjs_.clear();
  startPositions_.clear();
  axesBusyStateValid_ = false;
}

size_t ecmcPVTController::getCurrentTriggerId() {
  return triggerCurrentId_;
}

double ecmcPVTController::getCurrentTime() {
  return nextTime_;
}

void ecmcPVTController::setExecute(bool execute) {
  // A new execute edge must not replace an active or decelerating group.
  if (execute && busy_) return;
  executeOld_ = execute_;
  execute_ = execute;
  triggerCurrentId_ = 0;
  softTrigger_ = 0;
  setTriggerOutput(false);
  int error = 0;
  if(execute_ && !executeOld_) {
    error=validate();
    if(error) {
      setErrorID(error);
      busy_ = 0;
      setAxesBusy(false);
      execute_ = 0;
      executeOld_ = 0;
      return;
    }
    ++runGeneration_;
    if (activeProfile_) {
      activeProfile_->triggerTimes.clear();
      activeProfile_->acquisitionRun = runGeneration_;
      activeProfile_->expectedTriggers = triggerCount_;
      activeProfile_->acquisitionDone = false;
      activeProfile_->acquisitionValid = false;
    }
    state_ = ECMC_PVT_ENABLE_AXES;
    busy_ = 1;
    setAxesBusy(true);
  }
  if(!execute) {
    if(busy_) {
      abortPVT();
    }
  }
}

// Execute by ecmc RT
void ecmcPVTController::execute() {
  int error = 0;
  int axesAtStartPosition = 0;
  bool seqDone = 0;
  int enabledState = 0;
  const size_t axisCount = axes_.size();

  switch(state_) {
    case  ECMC_PVT_IDLE:
      if (busy_ || !axesBusyStateValid_ || axesBusyState_) {
        setAxesBusy(false);
      }
      busy_ = 0;
      break;
    case ECMC_PVT_ENABLE_AXES:      
      error = setEnable(1);
      if(error) {
        setErrorID(error);
        abortPVT();
        ecmcRtLoggerLogError("%s/%s:%d: ERROR: PVT controller execute failed: enabling axes failed.\n",
               __FILE__,
               __FUNCTION__,
               __LINE__);
        break;
      }
      enabledState = checkEnabledState(1);
      if(enabledState < 0) {
        setErrorID(ERROR_PVT_CTRL_AXIS_NULL);
        abortPVT();
        ecmcRtLoggerLogError("%s/%s:%d: ERROR: PVT controller execute failed: enabled-state check failed.\n",
               __FILE__,
               __FUNCTION__,
               __LINE__);
      } else if(enabledState == 1) {
        ecmcRtLoggerLogDebug("%s/%s:%d: DEBUG: PVT controller: all axes enabled.\n",
                             __FILE__,
                             __FUNCTION__,
                             __LINE__);
        state_ = ECMC_PVT_TRIGG_MOVE_AXES_TO_START;
      }
      break;
    case ECMC_PVT_TRIGG_MOVE_AXES_TO_START:
      setAxesBusy(false);
      initPVT();  // prepare pvt objects
      error = triggMoveAxesToStart();
      if(error) {
        setErrorID(error);
        abortPVT();
        ecmcRtLoggerLogError("%s/%s:%d: ERROR: PVT controller execute failed: axis error while triggering move to start position.\n",
               __FILE__,
               __FUNCTION__,
               __LINE__);
        break;
      }
      setAxesBusy(true);
      state_ = ECMC_PVT_WAIT_FOR_AXES_TO_REACH_START;
      break;

    case ECMC_PVT_WAIT_FOR_AXES_TO_REACH_START:

      if(anyAxisInterlocked()) {
        abortPVT();
        setErrorID(ERROR_PVT_CTRL_AXIS_INTERLOCK);
        break;
      }
      axesAtStartPosition = axesAtStart();
      if(axesAtStartPosition < 0) {
        setErrorID(-axesAtStartPosition);
        abortPVT();
        ecmcRtLoggerLogError("%s/%s:%d: ERROR: PVT controller execute failed: axis error while moving to start position.\n",
               __FILE__,
               __FUNCTION__,
               __LINE__);
      }
      if(axesAtStartPosition > 0 ) {
        state_ = ECMC_PVT_TRIGG_PVT;
        nextTime_ = -sampleTime_; // Start at -1 sample
        // Set time to 0 in all PVT objects
        for(size_t i = 0; i < axisCount; i++ ) {
          auto * const pvt = pvtObjs_[i];
          pvt->setNextTime(0);
          pvt->setCurrTime(0);
        }    
        // get end time from first axis
        auto * const firstPvt = pvtObjs_[0];
        endTime_ = firstPvt->endTime();
        ecmcRtLoggerLogDebug("%s/%s:%d: DEBUG: PVT controller: all axes in position, triggering PVT sequence.\n",
                             __FILE__,
                             __FUNCTION__,
                             __LINE__);
      }
      break;

    case ECMC_PVT_TRIGG_PVT:
      error =  triggPVT();  
      if(error){
        setErrorID(error < 0 ? -error : error);
        abortPVT();
        ecmcRtLoggerLogError("%s/%s:%d: ERROR: PVT controller execute failed: triggering PVT objects failed.\n",
               __FILE__,
               __FUNCTION__,
               __LINE__);
        break;
      }
      ecmcRtLoggerLogDebug("%s/%s:%d: DEBUG: PVT controller: executing PVT sequence.\n",
                           __FILE__,
                           __FUNCTION__,
                           __LINE__);
      state_ = ECMC_PVT_EXECUTE_PVT;      
      triggerCurrentId_ = 0;
      softTrigger_ = 0;
      break;

    case ECMC_PVT_EXECUTE_PVT:
      // The actual PVT seq
      if(anyAxisInterlocked()) {
        abortPVT();
        setErrorID(ERROR_PVT_CTRL_AXIS_INTERLOCK);
        break;
      }
      // Increase time
      nextTime_ = nextTime_ + sampleTime_;
  
      if(nextTime_> endTime_) {    
        nextTime_ = endTime_;
        seqDone = true;
      }

      for(size_t i = 0; i < axisCount; i++ ) {
        auto * const axis = axes_[i];
        auto * const pvt = pvtObjs_[i];
        if(pvt->getBusy()) {
          pvt->setNextTime(nextTime_);
          if(seqDone) {
            pvt->setBusy(false);
            axis->setTargetPosToCurrSetPos();
            state_ =  ECMC_PVT_IDLE;
            busy_ = false;
            axis->setCommand(ECMC_CMD_MOVEABS);
          }
        }
      }

      break;

    case ECMC_PVT_ABORT:
      for(size_t i = 0; i < axisCount; i++ ) {
        auto * const axis = axes_[i];
        auto * const pvt = pvtObjs_[i];
        pvt->setBusy(false);
        axis->getSeq()->setGlobalBusy(0);
        axis->setTargetPosToCurrSetPos();
        axis->setCommand(ECMC_CMD_MOVEABS);
      }
      setAxesBusy(0);

      // Wait for axes to stop
      if(axisNotBusy()) {
        busy_ = false;
        state_ =  ECMC_PVT_IDLE;
      }

      break;
    case ECMC_PVT_ERROR:
      busy_ = 0;
      for(size_t i = 0; i < axisCount; i++ ) {
        auto * const axis = axes_[i];
        auto * const pvt = pvtObjs_[i];
        pvt->setBusy(false);
        axis->setTargetPosToCurrSetPos();
        state_ =  ECMC_PVT_IDLE;
      }
      setAxesBusy(false);
      break;
  }
      
  if(state_!=stateOld_) {
    ecmcRtLoggerLogDebug("%s/%s:%d: DEBUG: PVT controller state changed: %s -> %s.\n",
                         __FILE__,
                         __FUNCTION__,
                         __LINE__,
                         pvtStateToString(stateOld_),
                         pvtStateToString(state_));
  }
  stateOld_=state_;

  //#### triggering below (soft and hw) #####
  if(!busy_) {
    setTriggerOutput(false);
    finishProfileAcquisition(!getErrorID());
    restoreSequenceTrigger();
    restoreIndependentBindings();
    return;
  }

  // reset trigger
  if(nextTime_ > triggerEndTime_+ triggerDuration_) {
    setTriggerOutput(false);
    return; // Done
  }

  // Do not trigger if in wrong state or no triggers
  if(triggerCount_<= 0 || state_!=ECMC_PVT_EXECUTE_PVT) {
    return;
  }
  
  double nextTriggerTime = triggerStartTime_+ triggerCurrentId_ * triggerTimeBetween_;

  if(triggerCurrentId_ < triggerCount_) {
    if(nextTime_ >= (nextTriggerTime + triggerTimeBetween_)) {
      triggerCurrentId_ = triggerCurrentId_ + 1;
      nextTriggerTime = triggerStartTime_+ triggerCurrentId_ * triggerTimeBetween_;
    }
  }

  if( nextTime_ > (nextTriggerTime + halfSampleTime_) && nextTime_ <= (nextTriggerTime + triggerDuration_)) {
    // here we want to also latch data
    setTriggerOutput(true);

    if(newTrg_ && static_cast<size_t>(softTrigger_) < triggerCount_) { // new pulse: Trigger DAQ in PVTSequence
      if (activeProfile_ && activeProfile_->triggerTimes.size() < activeProfile_->triggerCapacity)
        activeProfile_->triggerTimes.push_back(nextTime_ - sampleTime_);
      softTrigger_++;
      refreshAsyn();
      for(size_t i = 0; i < axisCount; i++ ) {
        auto * const axis = axes_[i];
        auto * const pvt = pvtObjs_[i];
        pvt->setTrgDAQ();
        // Compensate with one sampleTime since this is "next time"
        ECMC_RT_LOG_AXIS_PVT_DEBUG(axis->getAxisID(),
                                   "%s/%s:%d: DEBUG: Axis[%d]: PVT DAQ trigger %zu at time %lf.\n",
                                   __FILE__,
                                   __FUNCTION__,
                                   __LINE__,
                                   axis->getAxisID(),
                                   triggerCurrentId_ + 1,
                                   nextTime_ - sampleTime_);
      }
    }
    newTrg_ = false;
  } else {
    setTriggerOutput(false);
    newTrg_ = true; // trigger data latch at next pulse
  }
}

bool ecmcPVTController::containsAxis(ecmcAxisBase *axis) const {
  for (auto *bound : axes_) if (bound == axis) return true;
  return false;
}

void ecmcPVTController::prepareIndependentBindings() {
  if (!profiles_) profiles_.reset(new ecmcPVTProfileStore);
  if (independent_) return;
  auto storage = std::unique_ptr<IndependentBindings>(new IndependentBindings);
  storage->savedAxes.reserve(ECMC_MAX_AXES);
  storage->savedObjects.reserve(ECMC_MAX_AXES);
  storage->savedStartPositions.reserve(ECMC_MAX_AXES);
  storage->previous.reserve(ECMC_MAX_AXES);
  independent_ = std::move(storage);
}

bool ecmcPVTController::registerProfile(unsigned int id,
    std::unique_ptr<ecmcPVTProfileStore::Profile> profile) {
  if (busy_ || independentBindingsActive() || !profile || id >= ecmcPVTProfileStore::Capacity ||
      profile->axes.empty() || profile->axes.size() > ECMC_MAX_AXES) return false;
  for (const auto &entry : profile->axes)
    if (entry.axis < 0 || entry.axis >= ECMC_MAX_AXES || !entry.trajectory) return false;
  prepareIndependentBindings();
  if (!profiles_) profiles_.reset(new ecmcPVTProfileStore);
  return profiles_->publish(id, std::move(profile));
}

bool ecmcPVTController::exchangeProfile(unsigned int id,
    std::unique_ptr<ecmcPVTProfileStore::Profile> &profile) {
  // No allocation or destruction: both objects are already compiled.
  if (!profiles_ || busy_ || sequenceOwned() || asynReserved() ||
      independentBindingsActive()) return false;
  return profiles_->exchange(id, profile);
}

bool ecmcPVTController::hasProfile(unsigned int id) const {
  return profiles_ && profiles_->get(id);
}

int ecmcPVTController::selectProfile(unsigned int id,
    ecmcAxisBase *const *axisTable, size_t axisCount) {
  if (!hasProfile(id) || !axisTable) return ERROR_PVT_CTRL_AXIS_COUNT_ZERO;
  const auto *profile = profiles_->get(id);
  if (profile->axes.size() > ECMC_MAX_AXES) return ERROR_PVT_CTRL_AXIS_COUNT_ZERO;
  ProfileBinding bindings[ECMC_MAX_AXES];
  size_t n = 0;
  for (const auto &entry : profile->axes) {
    if (entry.axis < 0 || static_cast<size_t>(entry.axis) >= axisCount)
      return ERROR_PVT_CTRL_AXIS_NULL;
    bindings[n++] = {axisTable[entry.axis], entry.trajectory.get()};
  }
  const int error = bindIndependentProfile(bindings, n);
  if (!error) activeProfile_ = profiles_->getMutable(id);
  return error;
}

int ecmcPVTController::startIndependentBoundProfile() {
  if (!independentBindingsActive() || busy_ || sequenceTriggerActive_)
    return ERROR_AXIS_BUSY;
  savedTriggerStart_ = triggerStartTime_;
  savedTriggerEnd_ = triggerEndTime_;
  savedTriggerPeriod_ = triggerTimeBetween_;
  savedTriggerDuration_ = triggerDuration_;
  savedTriggerCount_ = triggerCount_;
  sequenceTriggerActive_ = true;
  setTriggerInfo(-1, -1, -1, 0);
  const int error = startBoundProfile();
  if (error) {
    restoreSequenceTrigger();
    restoreIndependentBindings();
  }
  return error;
}

bool ecmcPVTController::independentBindingsActive() const {
  return independent_ && independent_->active;
}

int ecmcPVTController::bindIndependentProfile(const ProfileBinding *bindings, size_t count) {
  if (busy_ || state_ != ECMC_PVT_IDLE || independentBindingsActive()) return ERROR_AXIS_BUSY;
  if (!independent_ || !bindings || !count || count > ECMC_MAX_AXES)
    return ERROR_PVT_CTRL_AXIS_COUNT_ZERO;
  if (getErrorID()) return getErrorID();
  for (size_t i = 0; i < count; ++i) {
    auto *axis = bindings[i].axis;
    auto *trajectory = bindings[i].trajectory;
    if (!axis || !trajectory) return ERROR_PVT_CTRL_AXIS_NULL;
    if (axis->getErrorID()) return axis->getErrorID();
    if (axis->getTrajBusy() || axis->getGlobalBusy() || trajectory->getBusy() ||
        (axis->getPVTObject() && axis->getPVTObject()->getBusy())) return ERROR_AXIS_BUSY;
    for (size_t j = 0; j < i; ++j)
      if (bindings[j].axis == axis) return ERROR_AXIS_BUSY;
  }
  auto &saved = *independent_;
  setAxesBusy(false);
  saved.savedAxes.swap(axes_);
  saved.savedObjects.swap(pvtObjs_);
  saved.savedStartPositions.swap(startPositions_);
  saved.active = true;
  axesBusyStateValid_ = false;
  for (size_t i = 0; i < count; ++i) {
    auto *axis = bindings[i].axis;
    saved.previous.push_back({axis, axis->getPVTObject()});
    const int error = axis->getSeq()->setPVTObject(bindings[i].trajectory);
    if (error) {
      restoreIndependentBindings();
      return error;
    }
    addAxis(axis);
  }
  return 0;
}

void ecmcPVTController::finishProfileAcquisition(bool valid) {
  if (!activeProfile_ || activeProfile_->acquisitionDone ||
      activeProfile_->acquisitionRun != runGeneration_) return;
  const size_t count = activeProfile_->triggerTimes.size();
  if (activeProfile_->expectedTriggers) {
    valid = valid && count == activeProfile_->expectedTriggers;
    for (const auto &axis : activeProfile_->axes)
      valid = valid && !axis.trajectory->resultOverflow() &&
              axis.trajectory->getResultBufferSize() == count;
  } else valid = false; // no external acquisition requested
  activeProfile_->acquisitionValid = valid;
  activeProfile_->acquisitionDone = true;
}

void ecmcPVTController::restoreIndependentBindings() {
  if (!independentBindingsActive() || busy_) return;
  auto &saved = *independent_;
  setAxesBusy(false);
  for (const auto &entry : saved.previous)
    entry.axis->getSeq()->setPVTObject(entry.trajectory);
  saved.previous.clear();
  axes_.clear();
  pvtObjs_.clear();
  startPositions_.clear();
  saved.savedAxes.swap(axes_);
  saved.savedObjects.swap(pvtObjs_);
  saved.savedStartPositions.swap(startPositions_);
  saved.active = false;
  activeProfile_ = nullptr;
  axesBusyStateValid_ = false;
}

int ecmcPVTController::startBoundProfile() {
  if (busy_ || state_ != ECMC_PVT_IDLE) return ERROR_AXIS_BUSY;
  if (getErrorID()) return getErrorID();
  if (axes_.empty()) return ERROR_PVT_CTRL_AXIS_COUNT_ZERO;
  const int error = validateAxisBindings();
  if (error) return error;
  for (auto *axis : axes_) {
    if (axis->getTrajBusy()) return ERROR_AXIS_BUSY;
    if (axis->getErrorID()) return axis->getErrorID();
  }
  // Re-arm the existing execute edge without rebuilding or allocating.
  setExecute(false);
  setExecute(true);
  if (busy_) return 0;
  return getErrorID() ? getErrorID() : ERROR_AXIS_BUSY;
}

int ecmcPVTController::startTriggeredBoundProfile(double start, double period,
                                                   size_t count, double pulse) {
  if (busy_ || state_ != ECMC_PVT_IDLE || sequenceTriggerActive_) return ERROR_AXIS_BUSY;
  if (!std::isfinite(start) || !std::isfinite(period) || !std::isfinite(pulse) ||
      start < 0 || period <= sampleTime_ || pulse < sampleTime_ ||
      pulse + sampleTime_ >= period || count == 0)
    return ERROR_PVT_CTRL_AXIS_COUNT_ZERO;
  const double end = start + (count - 1) * period;
  if (!std::isfinite(end) || pvtObjs_.empty() || !pvtObjs_[0] ||
      end + pulse + sampleTime_ >= pvtObjs_[0]->endTime())
    return ERROR_PVT_CTRL_AXIS_COUNT_ZERO;
  if (activeProfile_ && count > activeProfile_->triggerCapacity)
    return ERROR_PVT_CTRL_AXIS_COUNT_ZERO;
  for (auto *trajectory : pvtObjs_) {
    if (!trajectory || count > trajectory->getResultCapacity())
      return ERROR_PVT_CTRL_AXIS_COUNT_ZERO;
  }
  savedTriggerStart_ = triggerStartTime_;
  savedTriggerEnd_ = triggerEndTime_;
  savedTriggerPeriod_ = triggerTimeBetween_;
  savedTriggerDuration_ = triggerDuration_;
  savedTriggerCount_ = triggerCount_;
  sequenceTriggerActive_ = true;
  setTriggerInfo(start, period, end, count);
  setTriggerDuration(pulse);
  const int error = startBoundProfile();
  if (error) restoreSequenceTrigger();
  return error;
}

void ecmcPVTController::restoreSequenceTrigger() {
  if (!sequenceTriggerActive_) return;
  setTriggerOutput(false);
  triggerStartTime_ = savedTriggerStart_;
  triggerEndTime_ = savedTriggerEnd_;
  triggerTimeBetween_ = savedTriggerPeriod_;
  triggerDuration_ = savedTriggerDuration_;
  triggerCount_ = savedTriggerCount_;
  sequenceTriggerActive_ = false;
}

bool  ecmcPVTController::getBusy() {
  return busy_;
}

int ecmcPVTController::triggMoveAxesToStart() {
  const size_t axisCount = axes_.size();
  double startPosition = 0;
  int error = 0;
  for(size_t i = 0; i < axisCount; i++ ) {
    auto * const axis = axes_[i];
    auto * const pvt = pvtObjs_[i];
    pvt->startPosition(&startPosition);
    if(pvt->getRelMode()) {
      const double currSetpoint = axis->getCurrentPositionSetpoint();
      startPosition = currSetpoint + startPosition;
      pvt->setPositionOffset(currSetpoint);
    } else {    
      pvt->setPositionOffset(0);
    }
    ECMC_RT_LOG_AXIS_PVT_DEBUG(axes_[i]->getAxisID(),
                               "%s/%s:%d: DEBUG: PVT controller axis[%d]: execute moveAbsolutePosition to start=%lf (localBusy=%d, globalBusy=%d).\n",
                               __FILE__,
                               __FUNCTION__,
                               __LINE__,
                               axes_[i]->getAxisID(),
                               startPositions_[i],
                               axes_[i]->getLocalBusy(),
                               axes_[i]->getGlobalBusy());
    error = axis->moveAbsolutePosition(startPosition);
    if(error) {
      return error;
    }

    // Save all startpositions to be able to verify that the axes arrived
    startPositions_[i] = startPosition;
  }
  return 0;
}

// negative error
int ecmcPVTController::axesAtStart() {
  int error = 0;
  const size_t axisCount = axes_.size();
  for(size_t i = 0; i < axisCount; i++ ) {
    auto * const axis = axes_[i];
    error = axis->getErrorID();
    if(error) {
      return -error;
    }
    if(axis->getTrajBusy()) {
      return 0;
    }
    auto * const mon = axis->getMon();
    if(mon->getEnableAtTargetMon()) {
      if(!mon->getAtTarget()) {
        return 0;
      }
    }
    //if(axes_[i]->getCurrentPositionSetpoint() != startPositions_[i]) {
    ECMC_RT_LOG_AXIS_PVT_DEBUG(axes_[i]->getAxisID(),
                               "%s/%s:%d: DEBUG: PVT controller axis[%d]: target setpoint=%lf, requested start=%lf.\n",
                               __FILE__,
                               __FUNCTION__,
                               __LINE__,
                               axes_[i]->getAxisID(),
                               axes_[i]->getCurrentPositionSetpoint(),
                               startPositions_[i]);
    //  return 0;
    //}
  }
  // All axes in correct position to start
  return 1;
}

// negative error
int ecmcPVTController::triggPVT() {
  int error = 0;
  const size_t axisCount = axes_.size();
  for(size_t i = 0; i < axisCount; i++ ) {
    auto * const axis = axes_[i];
    error = axis->getErrorID();
    if(error) {
      return -error;
    }
    
    // Relative are handled with PVTobject with an offset
    error = axis->movePVTAbs(true);  // ignore busy.. have checked before
    if(error) {
      return error;
    }
  }
  // All axes in correct position to start
  return 0;
}

void ecmcPVTController::errorReset() {
  ecmcError::errorReset();
  if(state_ == ECMC_PVT_ERROR) {
    state_ = ECMC_PVT_IDLE;
  }
}

int ecmcPVTController::validate() {
  if(axes_.size()== 0) {
    ecmcRtLoggerLogError("%s/%s:%d: ERROR: PVT validation failed: axis count is zero.\n",
           __FILE__,
           __FUNCTION__,
           __LINE__);
    return setErrorID(ERROR_PVT_CTRL_AXIS_COUNT_ZERO);
  }

  const int axisBindingError = validateAxisBindings();
  if (axisBindingError) {
    return setErrorID(axisBindingError);
  }

  // trigger
  triggerValidatedOK_ = false;
  if(!triggerDefined_ || triggerCount_ <= 0 ) {
    return 0;   
  }

  triggerValidatedOK_ = true;
  return 0; 
}

int ecmcPVTController::validateAxisBindings() {
  const size_t axisCount = axes_.size();
  for (size_t i = 0; i < axisCount; i++) {
    if (!axes_[i]) {
      ecmcRtLoggerLogError("%s/%s:%d: ERROR: PVT validation failed: axis pointer is NULL at index %zu.\n",
             __FILE__,
             __FUNCTION__,
             __LINE__,
             i);
      return ERROR_PVT_CTRL_AXIS_NULL;
    }
    if (!pvtObjs_[i]) {
      ecmcRtLoggerLogError("%s/%s:%d: ERROR: Axis[%d]: PVT validation failed: PVT object is NULL.\n",
             __FILE__,
             __FUNCTION__,
             __LINE__,
             axes_[i]->getAxisID());
      return ERROR_PVT_CTRL_PVT_NULL;
    }
  }
  return 0;
}

int ecmcPVTController::anyAxisInterlocked() {
  const size_t axisCount = axes_.size();
  for(size_t i = 0; i < axisCount; i++ ) {
    auto * const axis = axes_[i];
    if(axis->getSumInterlockOrStop() || axis->getErrorID() > 0) {
      return 1;
    }
  }
  return 0;
}

int ecmcPVTController::abortPVT() {
  if (state_ == ECMC_PVT_ABORT) return 0;
  ++abortGeneration_;
  finishProfileAcquisition(false);
  const size_t axisCount = axes_.size();
  for(size_t i = 0; i < axisCount; i++ ) {
    auto * const axis = axes_[i];
    axis->stopMotion(0);
    auto * const pvt = pvtObjs_[i];
    pvt->setBusy(false);
  }
  setAxesBusy(false);
  setTriggerOutput(false);
  state_ = ECMC_PVT_ABORT;
  // All axes in correct position to start
  return 0;
}

int ecmcPVTController::axisNotBusy() {
  const size_t axisCount = axes_.size();
  for(size_t i = 0; i < axisCount; i++ ) {
    if(axes_[i]->getTrajBusy()) {
      return 0;
    }
  }
  return 1;
}

void ecmcPVTController::initPVT() {
  const size_t axisCount = axes_.size();
  const trgMode trgModeSelect = triggerCount_ == 0 ?
                                TRG_INT_ON_SEG_CHANGE : TRG_EXT_ON_PULSE_TRG;
  for(size_t i = 0; i < axisCount; i++ ) {
    auto * const pvt = pvtObjs_[i];
    pvt->setExecute(0);
    pvt->setTrgDAQMode(trgModeSelect);
  }
  triggerCurrentId_ = 0;
  newTrg_           = 1;
  setTriggerOutput(false);
}

int ecmcPVTController::setEcEntry(ecmcEcEntry *entry,int entryIndex, int bitIndex) {
  return setData(entry ? entry->getDataAccess() : nullptr, entryIndex, bitIndex);
}

int ecmcPVTController::setData(std::shared_ptr<ecmcDataAccess> entry, int entryIndex, int bitIndex) {
  
  int error = setDataAtIndex(entry,
                              entryIndex,
                              bitIndex);
  if(error) {
    triggerDefined_ = 0;
    return error;
  }
  
  error = validateDataBit(entryIndex);
  if(error) {
    return setErrorID(error);
  }
  triggerEcEntryIndex_ = entryIndex;
  triggerDefined_ = 1;
  ecmcRtLoggerLogDebug("%s/%s:%d: DEBUG: PVT controller trigger defined.\n",
                       __FILE__,
                       __FUNCTION__,
                       __LINE__);
  return 0;
}

int ecmcPVTController::setTriggerInfo(double start, double between, double end, size_t count) { 
  triggerStartTime_   = start;
  triggerEndTime_     = end;
  triggerTimeBetween_ = between;
  triggerCount_       = count;
  setTriggerOutput(false);
  return 0;
}

int ecmcPVTController::setTriggerDuration(double durationS) {
  triggerDuration_ = durationS + sampleTime_;
  setTriggerOutput(false);
  return 0;
}

int ecmcPVTController::setAxesBusy(bool busy) {
  if (axesBusyStateValid_ && axesBusyState_ == busy) {
    return 0;
  }

  const size_t axisCount = axes_.size();
  for(size_t i = 0; i < axisCount; i++ ) {
    auto * const axis = axes_[i];
    if(axis != NULL) {
      axis->getSeq()->setGlobalBusy(busy);
    }
  }
  axesBusyState_ = busy;
  axesBusyStateValid_ = true;
  return 0;
}

ecmcPVTSMType  ecmcPVTController::getSMState() {
  return state_;
}

void ecmcPVTController::setTriggerOutput(bool high) {
  if(!triggerDefined_) {
    triggerOutputHigh_ = false;
    return;
  }

  if(triggerOutputHigh_ == high) {
    return;
  }

  writeDataValue(triggerEcEntryIndex_, high ? 1 : 0);
  triggerOutputHigh_ = high;
}

int ecmcPVTController::setEnable(bool enable) {  
  const size_t axisCount = axes_.size();
  for(size_t i = 0; i < axisCount; i++ ) {
    auto * const axis = axes_[i];
    if(axis != NULL) {
      // Always disable
      if(!enable) {
        axis->setEnable(enable);
        continue;
      }
      // do not enable if error
      if(axis->getError()) {
        return axis->getErrorID();
      }
      if(!axis->getEnable()) {
        const int error = axis->setEnable(enable);
        if(error) return error;
      }
    }
  }
  return 0;
}

int ecmcPVTController::checkEnabledState(bool enabled) {
  const size_t axisCount = axes_.size();
  for(size_t i = 0; i < axisCount; i++ ) {
    auto * const axis = axes_[i];
    if(axis != NULL) {
      if(axis->getEnabled() != enabled) {
        return 0;
      }
      ECMC_RT_LOG_AXIS_PVT_DEBUG(axis->getAxisID(),
                                 "%s/%s:%d: DEBUG: PVT controller axis[%d]: waiting for start position (localBusy=%d, globalBusy=%d).\n",
                                 __FILE__,
                                 __FUNCTION__,
                                 __LINE__,
                                 axis->getAxisID(),
                                 axis->getLocalBusy(),
                                 axis->getGlobalBusy());
    } else {
      return -1;
    }
  }
  return 1;
}

void ecmcPVTController::refreshAsyn() {
  if(asynSoftTrigger_ == NULL) {
    return;
  }

  // force update
  asynSoftTrigger_->refreshParamRT(1);
}

int ecmcPVTController::initAsyn() {

 if (asynPortDriver_ == NULL) {
    ecmcRtLoggerLogError("%s/%s:%d: ERROR: PVT controller AsynPortDriver object is NULL (0x%x).\n",
           __FILE__,
           __FUNCTION__,
           __LINE__,
           ERROR_AXIS_ASYN_PORT_OBJ_NULL);
           return ERROR_AXIS_ASYN_PORT_OBJ_NULL;
  }

  ecmcBackendDataItem *paramTemp = NULL;

  paramTemp = asynPortDriver_->addNewAvailParam("pvt.softtrigger",
                              asynParamInt32,
                              (uint8_t *)&(softTrigger_),
                              sizeof(softTrigger_),
                              ECMC_EC_S32,
                              0);

  if (paramTemp == NULL) {
    ecmcRtLoggerLogError("%s/%s:%d: ERROR: PVT controller failed to create pvt.softtrigger asyn parameter.\n",
           __FILE__,
           __FUNCTION__,
           __LINE__);
           return ERROR_MAIN_ASYN_CREATE_PARAM_FAIL;
  }
  paramTemp->setAllowWriteToEcmc(false);
  paramTemp->refreshParam(1);
  asynSoftTrigger_ = paramTemp;
  ecmcRtLoggerLogDebug("%s/%s:%d: DEBUG: PVT controller pvt.softtrigger asyn parameter created.\n",
                       __FILE__,
                       __FUNCTION__,
                       __LINE__);

  return 0;
}
