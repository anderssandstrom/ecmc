#!/usr/bin/env python3
"""Audit queued motion ownership with production axis methods.
Device validation and sequencer feedback are controlled fixtures; no hardware.
Each scenario reports independently, and unexpected behaviour fails CI.
"""
from pathlib import Path
import os
import subprocess
import tempfile

repo = Path(__file__).resolve().parents[1]
sup = repo / 'devEcmcSup'
axis_source = (sup / 'motion/ecmcAxisBase.cpp').read_text()

def method(signature):
    start = axis_source.index(signature)
    brace = axis_source.index('{', start)
    depth, end = 1, brace + 1
    while depth:
        depth += (axis_source[end] == '{') - (axis_source[end] == '}')
        end += 1
    return axis_source[start:end]

preamble = r'''
#include "ecmcTrajectoryTrapetz.h"
#include "ecmcAsynPortDriver.h"
#include "ecmcErrorsList.h"
#include <cassert>
#include <string>
#include <iostream>
#include <cstdint>
#include <algorithm>
#define ecmcRtLoggerPortDriverSetAxisWarning(...) ((void)0)
#define ecmcRtLoggerLogInfo(...) ((void)0)
#define ecmcRtLoggerLogError(...) ((void)0)
#define ecmcRtLoggerLogDebug(...) ((void)0)
'''
preamble += r'''

class ecmcAxisSequencer {
public:
  ecmcAxisData &data;
  ecmcTrajectoryBase &trajectory;
  ecmcAxisSequencer(ecmcAxisData &d, ecmcTrajectoryBase &t) : data(d), trajectory(t) {}
  void errorReset() {}
  void setGlobalBusy(bool busy) { data.status_.statusWord_.globalBusy = busy; }
  int setExecute(bool execute) {
    data.status_.statusWord_.execute = execute;
    const int result = trajectory.setExecute(execute);
    data.status_.statusWord_.localBusy = trajectory.getBusy();
    return result;
  }
};
struct AuditDevice {
  bool hwReady() { return true; }
  bool getSafetyInterlock() { return false; }
  bool getPowerEnable() { return false; }
  void wakePower() {}
  void errorReset() {}
};
#define ecmcRtLoggerPortDriverGetCountEnableCommands(...) false
class ecmcAxisBase : public ecmcError {
public:
  // Excitation is not enabled in these legacy motion fixtures.
  bool excEnabled_ = false;
  ecmcAxisBase *excManager_ = nullptr;
  int excState_ = 0, excAbortReason_ = 0;
  ecmcAsynDataItem *excStatusParams_[6] = {};
  double excFreq_=0, excAmp_=0, excDuration_=0, excMaxVel_=0;
  double excMaxAcc_=0, excRampTime_=0, excMaxLag_=0;
  bool startPositionExcitation(double,double,double,double,double,double,double,double) { assert(false); return false; }
  bool positionExcitationActive() { return false; }
  void abortPositionExcitation() { assert(false); }
  ecmcAxisData &data_;
  ecmcTrajectoryBase &trajectory;
  ecmcAxisSequencer seq_;
  ecmcAsynDataItem publication;
  bool blocked = false, startupHeld = false;
  bool enableAutoEnable_ = true, autoEnableRequest_ = false, motionStartPending_ = false;
  bool *motionStartDisableRequest_ = nullptr;
  bool encoderPowerEnablePending_ = false, encoderPowerMoveCompleted_ = false;
  bool encoderPowerReady() { return true; }
  int prepareEncoderPowerMotion() { assert(false); return 0; }
  const bool *motionStartPermissive_ = nullptr;
  double autoEnableTimeCounter_ = 0, autoEnableTimoutS_ = 5;
  int executed = 0;
  motionCommandTypes ignoredMotionMessage_ = ECMC_CMD_NOCMD;
  ecmcAxisBase(ecmcAxisData &data, ecmcTrajectoryBase &t) : data_(data), trajectory(t), seq_(data,t) {
    setExternalPtrs(&data.status_.errorCode, &data.status_.warningCode);
    data.axAsynParams_[ECMC_ASYN_AX_CONTROL_BIN_ID] = &publication;
    data.axAsynParams_[ECMC_ASYN_AX_WARNING_ID] = &publication;
    data.control_.command = ECMC_CMD_MOVEABS;
    data.status_.command = ECMC_CMD_MOVEABS;
    data.status_.sampleTime = .001;
  }
  int setExecute(bool);
  int setExecute(bool, bool);
  void clearDisabledBusy();
  void autoEnableSM();
  bool getStartupCommandsHeld() { return startupHeld; }
  int executeStartupReference() { return ERROR_AXIS_BUSY; }
  bool getEnable() { return data_.status_.statusWord_.enable; }
  bool getExecute() { return data_.status_.statusWord_.execute; }
  bool getBusy() { return data_.status_.statusWord_.localBusy || data_.status_.statusWord_.globalBusy; }
  bool getBlocked() { return blocked; }
  ecmcAxisSequencer *getSeq() { return &seq_; }
  void bumpMotionCommandExecuteCounter() { ++executed; }
  void clearStaleSoftLimitInterlockForValidTarget() {}
  AuditDevice device;
  AuditDevice *encArray_[1] = {&device};
  AuditDevice *getEnc() { return &device; }
  AuditDevice *getMon() { return &device; }
  AuditDevice *getDrv() { return &device; }
  AuditDevice *getCntrl() { return &device; }
  ecmcTrajectoryBase *getTraj() { return &trajectory; }
  bool getBlockCom() { return false; }
  int setExternalCommandBlockedError() { return ERROR_AXIS_BLOCKED; }
  int setMasterSlaveCommandBlockedError() { return ERROR_AXIS_BLOCKED; }
  int validate() { return 0; }
  void bumpMotionCommandRequestCounter() {}
  double autoDisbleTimeCounter_ = 0;
  int setEnable(bool enabled);
  int setEnableAutoEnable(bool enabled);
  void setReset(bool reset);
  int setEnableLocal(bool enabled) {
    data_.status_.statusWord_.enabled = enabled;
    trajectory.setEnable(enabled);
    return 0;
  }
  double tick() {
    const double position = trajectory.getNextPosSet();
    data_.status_.statusWord_.localBusy = trajectory.getBusy();
    if (!encoderPowerEnablePending_ && (motionStartPending_ || (enableAutoEnable_ && autoEnableRequest_))) autoEnableSM();
    data_.statusOld_ = data_.status_;
    return position;
  }
};
'''

methods = '\n'.join(method(signature) for signature in (
    'int ecmcAxisBase::setExecute(bool execute) {',
    'int ecmcAxisBase::setExecute(bool execute, bool ignoreBusy) {',
    'int ecmcAxisBase::setEnable(bool enable) {',
    'int ecmcAxisBase::setEnableAutoEnable(bool enable) {',
    'void ecmcAxisBase::setReset(bool reset) {',
    'void ecmcAxisBase::autoEnableSM() {'))
main = r'''
int main() {
  int failures = 0;
  auto check = [&](bool ok, const char *name) {
    std::cout << (ok ? "PASS " : "FAIL ") << name << std::endl;
    failures += !ok;
  };
  for (int scenario = 0; scenario < 6; ++scenario) {
    ecmcAxisData d;
    ecmcTrajectoryTrapetz t(d, .001);
    ecmcAxisBase a(d, t);
    t.setAcc(1); t.setDec(1); t.setTargetVel(.4); t.setTargetPos(.15);
    const char *name = "";
    bool cancelled = false;
    if (scenario == 0) {
      name = "disable while already disabled cancels queued auto-enable";
      assert(a.setExecute(true) == 0 && a.autoEnableRequest_);
      assert(a.setEnable(false) == 0);
      cancelled = !a.autoEnableRequest_ && !a.getBusy();
    } else if (scenario == 1) {
      name = "combined pending flags cancelled on fault";
      assert(a.setExecute(true) == 0);
      assert(a.setEnable(true) == 0);
      // Combined ownership is produced by encoder-power motion preparation.
      a.motionStartPending_ = true;
      a.setErrorID(ERROR_AXIS_SLAVED_AXIS_IN_ERROR);
      a.tick();
      cancelled = !a.autoEnableRequest_ && !a.motionStartPending_ && !a.getBusy();
      a.errorReset();
    } else if (scenario == 2) {
      name = "disabled auto-enable rejects motion instead of accepting it";
      a.setEnableAutoEnable(false);
      const int result = a.setExecute(true);
      // Rejected attempts may increment the production execution-attempt diagnostic.
      // No trajectory execution or motion is permitted, irrespective of that counter.
      cancelled = result == ERROR_AXIS_NOT_ENABLED && !a.getBusy() && !a.autoEnableRequest_ && !a.getExecute() && !t.getExecute();
      std::cout << "disabled request: result=" << result << " expected=" << ERROR_AXIS_NOT_ENABLED
                << " busy=" << a.getBusy() << " pending=" << a.autoEnableRequest_
                << " attempts=" << a.executed << std::endl;
      a.errorReset();
    } else if (scenario == 3) {
      name = "switching auto-enable off cancels request before re-enable";
      assert(a.setExecute(true) == 0 && a.autoEnableRequest_);
      a.setEnableAutoEnable(false);
      cancelled = !a.autoEnableRequest_ && !a.getBusy();
      a.setEnableAutoEnable(true);
    } else if (scenario == 4) {
      name = "reset after fault cancels ordinary queued auto-enable";
      assert(a.setExecute(true) == 0 && a.autoEnableRequest_);
      a.setErrorID(ERROR_AXIS_SLAVED_AXIS_IN_ERROR);
      a.setReset(true);
      cancelled = !a.autoEnableRequest_ && !a.getBusy();
    } else {
      name = "explicit STOP releases queued request and prevents replay";
      assert(a.setExecute(true) == 0 && a.autoEnableRequest_);
      assert(a.setExecute(false) == 0);
      cancelled = !a.autoEnableRequest_ && !a.getBusy();
    }
    bool stationary = true;
    for (int cycle = 0; cycle < 20; ++cycle) stationary &= a.tick() == 0;
    check(cancelled && stationary && (scenario == 2 || a.executed == 0) &&
          !a.getBusy() && !a.getExecute() && !t.getExecute(), name);
  }
  return failures ? 1 : 0;
}
'''
with tempfile.TemporaryDirectory(prefix='ecmc-motion-audit-') as directory:
    generated = Path(directory) / 'checks.cpp'
    generated.write_text(preamble + '\n' + methods + '\n' + main)
    executable = Path(directory) / 'checks'
    includes = [repo / 'tests/drive/offline', repo / 'tools/plc-test/offline']
    includes += [sup / name for name in ('motion', 'main', 'com', 'misc', 'ethercat')]
    sources = [repo / 'tests/drive/support.cpp', sup / 'motion/ecmcTrajectoryBase.cpp',
               sup / 'motion/ecmcTrajectoryTrapetz.cpp', sup / 'motion/ecmcAxisData.cpp',
               sup / 'main/ecmcError.cpp']
    command = [os.environ.get('CXX', 'c++'), '-std=c++17', '-O0', '-g0', '-UNDEBUG',
               '-fsanitize=address,undefined', '-fno-sanitize-recover=all']
    command += ['-I' + str(path) for path in includes]
    subprocess.run(command + [str(generated)] + [str(path) for path in sources] + ['-o', str(executable)], check=True)
    subprocess.run([str(executable)], check=True)
