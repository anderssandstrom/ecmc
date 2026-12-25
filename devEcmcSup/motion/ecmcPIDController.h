/*************************************************************************\
* Copyright (c) 2019 European Spallation Source ERIC
* ecmc is distributed subject to a Software License Agreement found
* in file LICENSE that is included with this distribution.
*
*  ecmcPIDController.h
*
*  Created on: Mar 14, 2016
*      Author: anderssandstrom
*
\*************************************************************************/

#ifndef ECMCPIDCONTROLLER_H
#define ECMCPIDCONTROLLER_H

#define ERROR_BASE_PID 0x14500

#include <atomic>

#include "ecmcError.h"
#include "ecmcAxisData.h"
#include "ecmcDefinitions.h"
#include "ecmcBackend.h"
#ifdef ECMC_NATIVE_RUNTIME
#include "ecmcNativePort.h"
#else
#include "ecmcAsynPortDriver.h"
using ecmcBackendStatus = asynStatus;
using ecmcBackendParamType = asynParamType;
#endif
#include "ecmcErrorsList.h"

class ecmcMotionStateYamlWriter;

class ecmcPIDController : public ecmcError {
  friend class ecmcMotionStateYamlWriter;
public:
  ecmcPIDController(ecmcBackendPort *asynPortDriver,
                    ecmcAxisData       &axisData,
                    double              sampleTime);
  ecmcPIDController(ecmcBackendPort *asynPortDriver,
                    ecmcAxisData       &axisData,
                    double              kp,
                    double              ki,
                    double              kd,
                    double              kff,
                    double              sampleTime,
                    double              outMax,
                    double              outMin);
  ~ecmcPIDController();
  void   initVars();
  void   reset();
  void   resetI();
  void   setIRange(double iMax,
                   double iMin);
  double control(double posError,
                 double ff);
  double getOutPPart();
  double getOutIPart();
  double getOutDPart();
  double getOutFFPart();
  double getOutTot();
  void   setKp(double kp);
  void   setKi(double ki);
  void   setKd(double kd);
  void   setKff(double kff);
  int    setNotch(double frequencyHz,
                  double q,
                  bool   enable);
  void   setResetIAtTrajBusy(bool enable);
  void   setFreezeIAtTrajBusy(bool enable);
  bool   getResetIAtTrajBusy();
  bool   getFreezeIAtTrajBusy();

  //  pid parameters for when within abs(actpos-targetpos)<innerTol_
  void   setInnerCtrlParams(double kp,
                            double ki,
                            double kd,
                            double tol);
  double getKp();
  double getKi();
  double getKd();
  double getKff();
  double getNotchFrequency();
  double getNotchQ();
  bool   getNotchEnable();
  double getIOutMax();
  double getIOutMin();
  double getOutMax();
  double getOutMin();
  double getInnerKp();
  double getInnerKi();
  double getInnerKd();
  double getInnerTol();
  bool   getSettingMade();
  void   setOutMax(double outMax);
  void   setOutMin(double outMin);
  void   setIOutMax(double outMax);
  void   setIOutMin(double outMin);
  int    validate();

private:
  static ecmcBackendStatus asynWriteKp(void         *data,
                                size_t        bytes,
                                ecmcBackendParamType asynParType,
                                void         *userObj);
  static ecmcBackendStatus asynWriteKi(void         *data,
                                size_t        bytes,
                                ecmcBackendParamType asynParType,
                                void         *userObj);
  static ecmcBackendStatus asynWriteKd(void         *data,
                                size_t        bytes,
                                ecmcBackendParamType asynParType,
                                void         *userObj);
  static ecmcBackendStatus asynWriteKff(void         *data,
                                 size_t        bytes,
                                 ecmcBackendParamType asynParType,
                                 void         *userObj);
  ecmcBackendStatus writeGainFromAsyn(void         *data,
                               size_t        bytes,
                               ecmcBackendParamType asynParType,
                               const char   *name,
                               void (ecmcPIDController::*setter)(double));
  void       logRuntimeGainChange(const char *name,
                                  double      value);
  bool       warnRuntimeKpZero(const char *name,
                               double      value);
  bool       axisUsesEcmcPositionController() const;
  double     applyNotch(double input);
  void       applyPendingNotchConfig();
  void       resetNotchState();
  int    initAsyn();
  double kp_, ki_, kd_, kff_;

  // pid parameters for when within abs(actpos-targetpos)<innerTol_
  double kp_inner_, ki_inner_, kd_inner_;
  double innerTol_;

  // the control paarms in use
  double kp_use_, ki_use_, kd_use_;
  double outputP_;
  double outputI_;
  double outputD_;
  double outputIMax_;    // For Integrator
  double outputIMin_;
  double outputMax_;     // For combined PID output
  double outputMin_;
  double ff_;
  double controllerErrorOld_;
  double sampleTime_;
  ecmcAxisData *data_;
  // Configuration setters may run concurrently with controller status reads.
  std::atomic<bool> settingMade_;
  bool resetIAtTrajBusy_;
  bool freezeIAtTrajBusy_;

  // Optional biquad notch on PID feedback correction, before feedforward.
  bool   notchEnabled_;
  bool   notchStateValid_;
  double notchFrequencyHz_;
  double notchQ_;
  double notchB0_, notchB1_, notchB2_;
  double notchA1_, notchA2_;
  double notchX1_, notchX2_, notchY1_, notchY2_;

  // Runtime commands publish a coherent config without writing live RT state.
  std::atomic<unsigned int> notchConfigSequence_;
  unsigned int notchAppliedSequence_;
  std::atomic<bool>   notchRequestedEnable_;
  std::atomic<double> notchRequestedFrequencyHz_, notchRequestedQ_;
  std::atomic<double> notchRequestedB0_, notchRequestedB1_, notchRequestedB2_;
  std::atomic<double> notchRequestedA1_, notchRequestedA2_;

  // Asyn
  ecmcBackendPort *asynPortDriver_;
  ecmcBackendDataItem *asynKp_;
  ecmcBackendDataItem *asynKi_;
  ecmcBackendDataItem *asynKd_;
  ecmcBackendDataItem *asynKff_;
};
#endif  // ifndef ECMCPIDCONTROLLER_H
