/*************************************************************************\
* Copyright (c) 2019 European Spallation Source ERIC
* ecmc is distributed subject to a Software License Agreement found
* in file LICENSE that is included with this distribution.
*
*  ecmcTrajectoryTrapetz.cpp
*
*  Created on: Mar 14, 2016
*      Author: anderssandstrom
*
\*************************************************************************/

#include "ecmcTrajectoryTrapetz.h"
#include <stdio.h>
#include <algorithm>
#include <cmath>

namespace {
// Invert the discrete stopping envelope (current step plus all future
// positive steps under decrement-before-integration braking).
double admissibleStep(double distance, double d) {
  if (!(distance > 0) || !(d > 0)) return 0;
  if (distance <= d) return distance;
  const double n = std::max(1.0, std::ceil(std::sqrt(0.25 + 2.0 * (distance / d)) - 0.5));
  return distance / n + 0.5 * d * (n - 1.0);
}
}

ecmcTrajectoryTrapetz::ecmcTrajectoryTrapetz(ecmcAxisData &axisData,
                                             double        sampleTime) :
  ecmcTrajectoryBase(axisData, sampleTime) {
  initVars();
  initTraj();
}

ecmcTrajectoryTrapetz::~ecmcTrajectoryTrapetz() {}

void ecmcTrajectoryTrapetz::initVars() {
  stepACC_                      = 0;
  stepDEC_                      = 0;
  stepNOM_                      = 0;
  stepDECEmerg_                 = 0;
  prevStepSize_                 = 0;
  stepStableTol_                = 0;
  thisStepSize_                 = 0;
  localCurrentPositionSetpoint_ = 0;
  localBusy_                    = false;
  targetPositionLocal_          = 0;
}

void ecmcTrajectoryTrapetz::initTraj() {
  stepNOM_ = targetVelocity_ * sampleTime_;

  // TODO check eq.
  stepACC_      =  targetAcceleration_ * sampleTime_ * sampleTime_ /**2*/;
  stepDEC_      =  targetDeceleration_ * sampleTime_ * sampleTime_ /**2*/;
  stepDECEmerg_ =  targetDecelerationEmerg_ * sampleTime_ *
                  sampleTime_ /**2*/;

  // Avoid rounding errors when comparing doubles
  if (std::abs(stepACC_) > std::abs(stepDEC_)) {
    stepStableTol_ = std::abs(stepDEC_ / 10);
  } else {
    stepStableTol_ = std::abs(stepACC_ / 10);
  }
}

double ecmcTrajectoryTrapetz::integrateAcceptedStep(double position) {
  if (thisStepSize_ == 0) return position;
  const double corrected = thisStepSize_ - positionCompensation_;
  const double next = position + corrected;
  positionCompensation_ = (next - position) - corrected;
  return next;
}

void ecmcTrajectoryTrapetz::setCurrentPosSet(double posSet) {
  positionCompensation_ = 0;
  prevStepSize_                 = 0;
  localCurrentPositionSetpoint_ = posSet;
  ecmcTrajectoryBase::setCurrentPosSet(posSet);
}

double ecmcTrajectoryTrapetz::internalTraj(double *actVelocity,
                                           double *actAcceleration,
                                           bool   *trajBusy) {
  double posSetTemp = localCurrentPositionSetpoint_;
  bool   stopped    = false;
  const auto &statusWord = data_->status_.statusWord_;
  const auto &interlocks = data_->interlocks_;

  // An excitation abort has no velocity target to pursue. Use the stop
  // calculation directly, even when the preceding sample was stationary.
  if (excitationStopping_) {
    posSetTemp = moveStop(interlocks.currStopMode,
                          localCurrentPositionSetpoint_, prevStepSize_,
                          &stopped, actVelocity);
    localBusy_ = !stopped;
    if (stopped) thisStepSize_ = 0;
    prevStepSize_ = thisStepSize_;
    posSetTemp = integrateAcceptedStep(localCurrentPositionSetpoint_);
    localCurrentPositionSetpoint_ = posSetTemp;
    *actAcceleration = (*actVelocity - currentVelocitySetpoint_) *
                       invSampleTime_;
    *trajBusy = localBusy_;
    return posSetTemp;
  }

  switch (motionMode_) {
  case ECMC_MOVE_MODE_POS:

    posSetTemp = movePos(localCurrentPositionSetpoint_,
                         targetPositionLocal_,
                         distToStop_,
                         prevStepSize_,
                         stepNOM_,
                         &localBusy_);    
    break;

  case ECMC_MOVE_MODE_VEL:

    posSetTemp = moveVel(localCurrentPositionSetpoint_,
                         prevStepSize_,
                         stepNOM_,
                         &localBusy_);

    // Wrap only the accepted, compensated step after interlock arbitration.
    break;

  default:
    *actVelocity     = 0;
    *actAcceleration = 0;
    localBusy_       = false;
    break;
  }

  *actVelocity = 0;

  if (localBusy_) {
    *actVelocity = thisStepSize_ * invSampleTime_;
  }

  // Direction follows the commanded step even if coordinate rounding
  // hides displacement or the published position crosses a modulo boundary.
  const motionDirection nextDir = thisStepSize_ > 0 ? ECMC_DIR_FORWARD :
    (thisStepSize_ < 0 ? ECMC_DIR_BACKWARD : ECMC_DIR_STANDSTILL);

  bool stopApplied = false;
  // Stop ramp when running external
  const bool externalSourceStopTraj =
    statusWord.trajsource != ECMC_DATA_SOURCE_INTERNAL;

  if (externalSourceStopTraj ||
      ((nextDir == ECMC_DIR_BACKWARD) &&
       interlocks.trajSummaryInterlockBWD) ||
      ((nextDir == ECMC_DIR_FORWARD) &&
       interlocks.trajSummaryInterlockFWD)) {

    stopApplied = true;
    posSetTemp = moveStop(interlocks.currStopMode,
                          localCurrentPositionSetpoint_,
                          prevStepSize_,
                          &stopped,
                          actVelocity);
    localBusy_ = !stopped;

    if (stopped) {
      *actVelocity     = 0;
      *actAcceleration = 0;
      localBusy_       = false;
    }
  }

  // Integrate only the accepted step, after interlock arbitration.
  // A rounded coordinate can equal the target while fractional travel
  // remains. Clear compensation only when the accepted step actually
  // covers the compensated remaining distance.
  if (!stopApplied && motionMode_ == ECMC_MOVE_MODE_POS &&
      posSetTemp == targetPositionLocal_ &&
      thisStepSize_ == dist(localCurrentPositionSetpoint_, targetPositionLocal_) +
                       positionCompensation_) {
    positionCompensation_ = 0;
  } else {
    posSetTemp = integrateAcceptedStep(localCurrentPositionSetpoint_);
    if (motionMode_ == ECMC_MOVE_MODE_VEL && !stopApplied)
      posSetTemp = checkModuloPos(posSetTemp);
  }
  *trajBusy                     = localBusy_;
  prevStepSize_                 = thisStepSize_;
  localCurrentPositionSetpoint_ = posSetTemp;
  *actAcceleration              = (*actVelocity - currentVelocitySetpoint_) *
                                  invSampleTime_;

  return posSetTemp;
}

/*
  *  Method for moving at constant velocity (including ramps)
  *
  * Supports on the fly changes of velocity target setpoint by update of stepNOM.
  * targetVelo and currVelo can be negative.
  * - If decreasing abs(velo) then use decelerartion  (approaching zero velocity)
  * - If increasing abs(velo) velo then use acceleration
  *
  * Note:
  *   prevStepSize: correspons to current velocity
  *   stepNOM:      position step at velocityTarget
  */
double ecmcTrajectoryTrapetz::moveVel(double currSetpoint,
                                      double prevStepSize,
                                      double stepNOM,
                                      bool  *trajBusy) {
  double positionStep = 0;

  *trajBusy = true;

  if (prevStepSize > 0) {   // currvelo
    if (stepNOM > prevStepSize) {
      // Acc
      positionStep = prevStepSize + stepACC_;
    } else if (stepNOM < prevStepSize) {
      // Dec
      positionStep = prevStepSize - stepDEC_;
    } else {
      positionStep = prevStepSize;
    }
  } else if (prevStepSize < 0) {
    if (stepNOM > prevStepSize) {
      // Dec
      positionStep = prevStepSize + stepDEC_;
    } else if (stepNOM < prevStepSize) {
      // Acc
      positionStep = prevStepSize - stepACC_;
    } else {
      positionStep = prevStepSize;
    }
  } else {  // currvelo == 0
    if (stepNOM > prevStepSize) {
      // Acc
      positionStep = prevStepSize + stepACC_;
    } else if (stepNOM < prevStepSize) {
      // Acc
      positionStep = prevStepSize - stepACC_;
    }
  }

  // Never cross the requested velocity in one update. This also handles
  // fractional acceleration increments without a steady-state limit cycle.
  if ((stepNOM >= prevStepSize && positionStep > stepNOM) ||
      (stepNOM <= prevStepSize && positionStep < stepNOM)) {
    positionStep = stepNOM;
  }

  thisStepSize_ = positionStep;
  if(thisStepSize_ == 0 && stepNOM == 0) {
    // if stopTraj
    *trajBusy = false;
  }
  return currSetpoint + thisStepSize_;
}

/*
  *  Method for moving to a abs position (including ramps)
  *
  * Supports on the fly changes of velocity target setpoint by update of stepNOM.
  * Supports on the fly changes of position target setpoint by update of targetSetpoint.

  * targetVelo and currVelo can be negative.
  * - If decreasing abs(velo) then use decelerartion  (approaching zero velocity)
  * - If increasing abs(velo) velo then use acceleration
  *
  * Note:
  *   prevStepSize: correspons to current velocity
  *   stepNOM:      position step at velocityTarget
  */
double ecmcTrajectoryTrapetz::movePos(double currSetpoint,
                                      double targetSetpoint,
                                      double stopDistance,
                                      double prevStepSize,
                                      double stepNom,
                                      bool  *trajBusy) {
  (void)stopDistance;
  // The exact accumulated coordinate is currSetpoint - positionCompensation_.
  // Plan against its remaining distance, not just the rounded position.
  const double remaining = dist(currSetpoint, targetSetpoint) + positionCompensation_;
  const double direction = remaining < 0 ? -1.0 : 1.0;
  const double distance = std::abs(remaining);
  const double nominal = std::abs(stepNom);
  const double speed = std::abs(prevStepSize);
  // Fast path: if the largest reachable forward step fits even the
  // continuous (conservative) stopping envelope, no inverse is needed.
  double limit = nominal;
  if (prevStepSize * direction >= 0) {
    const double candidate = nominal >= speed
      ? std::min(nominal, speed + stepACC_)
      : std::max(nominal, speed - stepDEC_);
    if (!(stepDEC_ > 0) ||
        candidate > distance ||
        candidate * candidate > 2.0 * stepDEC_ * (distance - candidate)) {
      limit = std::min(nominal, admissibleStep(distance, stepDEC_));
    }
  }
  // Stop before reversing; if a target changes inside the braking envelope,
  // respect deceleration rather than snapping to the new target.
  const double requested = prevStepSize * direction < 0 ? 0 : direction * limit;
  double next = moveVel(currSetpoint, prevStepSize, requested, trajBusy);
  // A zero-speed sample during reversal is not position completion.
  *trajBusy = remaining != 0 || thisStepSize_ != 0;
  if (std::abs(remaining) <= stepDEC_ &&
      std::abs(prevStepSize) <= stepDEC_ &&
      std::abs(remaining) <= stepACC_ &&
      (remaining == 0 || thisStepSize_ == remaining)) {
    next = targetSetpoint;
    thisStepSize_ = remaining;
    // Report the final nonzero step before declaring standstill.
    *trajBusy = remaining != 0;
  }
  return next;
}

double ecmcTrajectoryTrapetz::moveStop(stopMode stopMode,
                                       double   currSetpoint,
                                       double   prevStepSize,
                                       bool    *stopped,
                                       double  *velocity) {
  double positionStep;
  double posSetTemp = 0;

  *stopped = false;
  motionDirection nDir = ECMC_DIR_STANDSTILL;

  if (prevStepSize > 0) {
    nDir = ECMC_DIR_FORWARD;
  } else if (prevStepSize < 0) {
    nDir = ECMC_DIR_BACKWARD;
  }

  if (stopMode == ECMC_STOP_MODE_EMERGENCY) {
    positionStep = std::abs(prevStepSize) - stepDECEmerg_;
  } else {
    positionStep = std::abs(prevStepSize) - stepDEC_;
  }

  if (nDir == ECMC_DIR_FORWARD) {
    posSetTemp    = currSetpoint + positionStep;
    thisStepSize_ = positionStep;
  } else if (nDir == ECMC_DIR_BACKWARD) {
    posSetTemp    = currSetpoint - positionStep;
    thisStepSize_ = -positionStep;
  }

  // Use the signed integration step, not subtraction of large coordinates.
  *velocity = thisStepSize_ * invSampleTime_;

  if ((nDir == ECMC_DIR_STANDSTILL) || (positionStep <= 0)) {
    *stopped  = true;
    *velocity = 0;
    thisStepSize_ = 0;

    // To allow for at target monitoring to go high (and then also bBusy)
    targetPosition_      = currSetpoint;
    targetPositionLocal_ = currSetpoint;
    return currSetpoint;
  }

  return posSetTemp;
}

/* dist to stop is the triangular area under
 *  y = prevStepSize_
 *  x = std::abs(prevStepSize_/stepDEC_), the number of steps until
 *      zero speed (if deceleration)
 */
double ecmcTrajectoryTrapetz::distToStop(double vel) {
  // double d = 0.5 * vel * vel / targetDeceleration_ + std::abs(vel * sampleTime_);
  // return vel > 0 ? d : -d ;
  // Preserve the legacy externally reported conservative stopping estimate.
  // Position planning uses the discrete admissible-step envelope separately.
  (void)vel;
  // At standstill the stopping distance is zero, even before deceleration
  // has been configured. Avoid 0/0 without changing moving-axis semantics.
  if (prevStepSize_ == 0) return 0;
  return prevStepSize_ * std::abs(prevStepSize_ / stepDEC_ / 2);
}

void ecmcTrajectoryTrapetz::setTargetPosLocal(double pos) {
  if (localCurrentPositionSetpoint_ != currentPositionSetpoint_)
    positionCompensation_ = 0;
  localCurrentPositionSetpoint_ = currentPositionSetpoint_;
  targetPositionLocal_          = pos;
}

void ecmcTrajectoryTrapetz::setTargetVel(double velTarget) {
  // Base setter calls virtual initTraj().
  ecmcTrajectoryBase::setTargetVel(velTarget);
}

void ecmcTrajectoryTrapetz::setAcc(double acc) {
  // Base setter calls virtual initTraj().
  ecmcTrajectoryBase::setAcc(acc);
}

void ecmcTrajectoryTrapetz::setEmergDec(double dec) {
  // Base setter calls virtual initTraj().
  ecmcTrajectoryBase::setEmergDec(dec);
}

void ecmcTrajectoryTrapetz::setDec(double dec) {
  // Base setter calls virtual initTraj().
  ecmcTrajectoryBase::setDec(dec);
}

// Not used in trapetz
void ecmcTrajectoryTrapetz::setJerk(double jerk) {
  ecmcTrajectoryBase::setJerk(jerk);

  // initTraj();
}

void ecmcTrajectoryTrapetz::setEnable(bool enable) {
  ecmcTrajectoryBase::setEnable(enable);

  if (!enableOld_ && enable) {
    positionCompensation_ = 0;
    prevStepSize_ = 0;
  }
}

int ecmcTrajectoryTrapetz::initStopRamp(double currentPos,
                                        double currentVel,
                                        double currentAcc) {
  initTraj();
  ecmcTrajectoryBase::initStopRamp(currentPos, currentVel, currentAcc);
  positionCompensation_ = 0;
  localCurrentPositionSetpoint_ = currentPos;
  prevStepSize_                 = currentVel * sampleTime_;
  stepNOM_                      = std::abs(currentVel) * sampleTime_;
  return 0;
}

int ecmcTrajectoryTrapetz::validate() {
  return ecmcTrajectoryBase::validate();
}
