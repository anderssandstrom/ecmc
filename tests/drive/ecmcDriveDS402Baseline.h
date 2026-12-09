#pragma once
#include "ecmcDriveDS402.h"
class ecmcDriveDS402Baseline : public ecmcDriveBase {
  friend class ecmcMotionStateYamlWriter;
public:
  explicit ecmcDriveDS402Baseline(ecmcAsynPortDriver *asynPortDriver,
                          ecmcAxisData       &axisData);
  ecmcDriveDS402Baseline(ecmcAsynPortDriver *asynPortDriver,
                 ecmcAxisData       &axisData,
                 double              scale);
  ~ecmcDriveDS402Baseline();
  int  validate();
  void readEntries(bool masterOK);
  void writeEntries();
  void errorReset();
  bool getEnabledLocal();
  int  hwReady();

private:
  void initVars();
  stateMachine_DS402 enableStateMachine_;
  stateMachine_DS402 enableStateMachineOld_;
  int cycleCounter_;
  bool ds402WarningOld_;
  bool localEnabled_;
  bool localEnableAmpCmdOld_;
  bool startupFaultCleared_;
};
