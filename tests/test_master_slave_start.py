#!/usr/bin/env python3
"""Production master/slave state transitions coupled to a real trajectory.

Controlled group/drive boundaries model delayed brake opening and delayed source
acknowledgement; production state-machine methods and trajectory calculations run
unchanged. No EPICS network, IOC, relaxed lag threshold or test-side ready wait.
"""
from pathlib import Path
import os
import subprocess
import tempfile

repo = Path(__file__).resolve().parents[1]
sup = repo / 'devEcmcSup'
source = (sup / 'motion/ecmcMasterSlaveStateMachine.cpp').read_text()
axis_source = (sup / 'motion/ecmcAxisBase.cpp').read_text()
seq_source = (sup / 'motion/ecmcAxisSequencer.cpp').read_text()
header = (sup / 'motion/ecmcMasterSlaveStateMachine.h').read_text()
group_header = (sup / 'motion/ecmcAxisGroup.h').read_text()


def method(signature, source=source):
    start = source.index(signature)
    brace = source.index('{', start)
    depth, end = 1, brace + 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end]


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
#define ecmcRtLoggerPortDriverGetCountEnableCommands(...) false
'''
start = group_header.index('struct ecmcAxisGroupStatusSummary')
preamble += group_header[start:group_header.index('};', start) + 2]
preamble += r'''

class ecmcAxisSequencer : public ecmcError {
public:
  bool productionStop = false;
  bool executeOld_ = false, seqInProgress_ = false, localSeqBusy_ = false;
  int seqState_ = 0;
  ecmcAxisData *data_;
  ecmcTrajectoryBase *traj_;
  int stopPositionProduction(bool execute);
  void setTrajAccAndDec();
  bool getBusy();
  ecmcAxisData &data;
  ecmcTrajectoryBase &trajectory;
  ecmcAxisSequencer(ecmcAxisData &d, ecmcTrajectoryBase &t) : data_(&d), traj_(&t), data(d), trajectory(t) {}
  void setGlobalBusy(bool busy) { data.status_.statusWord_.globalBusy = busy; }
  int setExecute(bool execute) {
    if (productionStop && !execute) return stopPositionProduction(execute);
    data.status_.statusWord_.execute = execute;
    const int result = trajectory.setExecute(execute);
    data.status_.statusWord_.localBusy = trajectory.getBusy();
    return result;
  }
};
class ecmcAxisBase : public ecmcError {
public:
  // Excitation is not enabled in these legacy motion fixtures.
  bool excEnabled_ = false;
  ecmcAxisBase *excManager_ = nullptr;
  int excState_ = 0, excAbortReason_ = 0;
  double excFreq_ = 0, excAmp_ = 0, excDuration_ = 0, excMaxVel_ = 0,
         excMaxAcc_ = 0, excRampTime_ = 0, excMaxLag_ = 0;
  ecmcAsynDataItem *excStatusParams_[6] = {};
  bool startPositionExcitation(double, double, double, double, double, double, double, double) {
    assert(false); return false;
  }
  bool positionExcitationActive() { return false; }
  void abortPositionExcitation() { assert(false); }
  ecmcAxisData &data_;
  ecmcTrajectoryBase &trajectory;
  ecmcAxisSequencer seq_;
  ecmcAsynDataItem publication;
  bool blocked = false, startupHeld = false;
  bool productionEnable = false;
  int enableDelay = 0, disableDelay = 0, feedbackCountdown = 0;
  bool feedbackTarget = false;
  struct Encoder { bool hwReady() { return true; } bool getPowerEnable() { return false; } void wakePower() {} } encoder;
  Encoder* encArray_[1] = {&encoder};
  struct Monitor { bool getSafetyInterlock() { return false; } bool getEnableAtTargetMon() { return true; } } monitor;
  struct Filter { void initFilter(double) {} } filter;
  Filter *extEncVeloFilter_ = &filter, *extTrajVeloFilter_ = &filter;
  ecmcTrajectoryBase *traj_ = &trajectory;
  double autoDisbleTimeCounter_ = 0;
  bool autoDisableAtTargetLatched_ = false, enableAutoResetError_ = false, firstEnableDone_ = false;
  int mrStopRequests = 0;
  int setEnableProduction(bool);
  int setEnableLocal(bool);
  void updateEnabledState();
  void updatePositionBusy();
  bool getBlockCom() { return false; }
  int validate() { return 0; }
  int setExternalCommandBlockedError() { return ERROR_AXIS_BUSY; }
  int setMasterSlaveCommandBlockedError() { return ERROR_AXIS_BUSY; }
  Encoder* getEnc() { return &encoder; }
  Monitor* getMon() { return &monitor; }
  void bumpMotionCommandRequestCounter() {}
  void setMRStop(bool value) { if (value) ++mrStopRequests; }
  enum TestAxisState { ECMC_AXIS_STATE_DISABLED, ECMC_AXIS_STATE_ENABLED, ECMC_AXIS_STATE_STARTUP };
  TestAxisState axisState_ = ECMC_AXIS_STATE_DISABLED;
  bool enableAutoEnable_ = true, autoEnableRequest_ = false, motionStartPending_ = false;
  bool encoderPowerEnablePending_ = false, encoderPowerMoveCompleted_ = false;
  bool encoderPowerReady() { return true; }
  int prepareEncoderPowerMotion() { assert(false); return 0; }
  const bool *motionStartPermissive_ = nullptr;
  bool *motionStartDisableRequest_ = nullptr;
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
  int setEnable(bool enabled) {
    if (productionEnable) {
      const bool changed = enabled != getEnable();
      const int result = setEnableProduction(enabled);
      if (!result && changed) {
        feedbackTarget = enabled;
        feedbackCountdown = enabled ? enableDelay : disableDelay;
        if (!feedbackCountdown) data_.status_.statusWord_.enabled = enabled;
      }
      return result;
    }
    if (!enabled && motionStartDisableRequest_ && (autoEnableRequest_ || motionStartPending_)) *motionStartDisableRequest_ = true;
    if (!enabled) setExecute(false, true);
    data_.status_.statusWord_.enable = data_.status_.statusWord_.enabled = enabled;
    trajectory.setEnable(enabled);
    return 0;
  }
  double tick() {
    if (productionEnable) {
      if (feedbackCountdown > 0 && --feedbackCountdown == 0)
        data_.status_.statusWord_.enabled = feedbackTarget;
      updateEnabledState();
    }
    const double position = trajectory.getNextPosSet();
    if (productionEnable) updatePositionBusy();
    else data_.status_.statusWord_.localBusy = trajectory.getBusy();
    autoEnableSM();
    data_.statusOld_ = data_.status_;
    return position;
  }
};
class ecmcAxisGroup {
public:
  ecmcAxisGroupStatusSummary status{};
  ecmcTrajectoryBase *trajectory = nullptr;
  ecmcAxisBase *axis = nullptr;
  ecmcAxisBase *peer = nullptr;
  ecmcAxisData *data = nullptr;
  bool blocked = false, enableRequested = false;
  bool realisticEnable = false;
  bool otherMasterEnabled = true, otherMasterEnableCmd = true;
  int enableCalls = 0;
  dataSource requestedSource = ECMC_DATA_SOURCE_INTERNAL;
  int error = 0, interlockLogs = 0;
  ecmcAxisGroupStatusSummary getStatusSummary(bool = true) {
    auto result = status;
    if (trajectory) {
      const bool peerEnabled = peer ? peer->data_.status_.statusWord_.enabled : otherMasterEnabled;
      const bool peerEnableCmd = peer ? peer->getEnable() : otherMasterEnableCmd;
      const bool axisBusy = axis ? axis->getBusy() : trajectory->getBusy();
      result.anyEnabled = data->status_.statusWord_.enabled || peerEnabled;
      result.allEnabled = data->status_.statusWord_.enabled && peerEnabled;
      if (realisticEnable) result.allEnabled = result.allEnabled && data->status_.statusWord_.enable && peerEnableCmd;
      result.anyEnableCmd = data->status_.statusWord_.enable || peerEnableCmd;
      result.allEnableCmd = data->status_.statusWord_.enable && peerEnableCmd;
      result.anyBusy = axisBusy || (peer && peer->getBusy());
      result.anyLocalBusy = data->status_.statusWord_.localBusy || (peer && peer->data_.status_.statusWord_.localBusy);
      result.allBusy = axisBusy && (!peer || peer->getBusy());
      result.allAtTarget = !result.anyBusy;
    }
    result.firstErrorId = error;
    return result;
  }
  void setMotionStartPermissive(const bool *permission, bool *cancel = nullptr) {
    for (auto* a : {axis, peer}) if (a) {
      a->motionStartPermissive_ = permission;
      a->motionStartDisableRequest_ = cancel;
    }
  }
  int setEnable(bool value) {
    ++enableCalls;
    enableRequested = value;
    if (axis) otherMasterEnableCmd = otherMasterEnabled = value;
    if (peer) peer->setEnable(value);
    if (realisticEnable && axis) { axis->setEnable(value); return 0; }
    if (realisticEnable && !value) status.allEnableCmd = status.anyEnableCmd = status.allEnabled = status.anyEnabled = false;
    if (!value && trajectory) {
      data->status_.statusWord_.enable = data->status_.statusWord_.enabled = false;
      if (axis) axis->setEnable(false);
      else trajectory->setEnable(false);
    }
    return 0;
  }
  void setBlocked(bool value) { blocked = value; if (axis) axis->blocked = value; }
  int setTrajSrc(dataSource value) { requestedSource = value; return 0; }
  void setError(int code) { error = code; if (axis) axis->setErrorID(code); }
  void setSlavedAxisInError() { setError(ERROR_AXIS_SLAVED_AXIS_IN_ERROR); }
  void setSlavedAxisIlocked() { setError(ERROR_AXIS_SLAVED_AXIS_INTERLOCK); }
  void setSlavedAxisTrajSourceChanged() { setError(ERROR_AXIS_SLAVED_AXIS_TRAJ_SOURCE_CHANGED); }
  void setErrorReset() { error = 0; if (axis) axis->errorReset(); }
  void halt() { if (axis) axis->setExecute(false, true); else if (trajectory) trajectory->setExecute(false); }
  void logActiveInterlocks() { assert(status.anyIlocked); ++interlockLogs; }
  void setMRCnen(bool) {}
  void setMRStop(bool) {}
  void setMRSync(bool) {}
  void setMRIgnoreDisableStatusCheck(bool) {}
  void setEnableAutoDisable(bool) {}
  bool autoDisableEnabled = true;
  bool getAxisAutoDisableEnabled() { return autoDisableEnabled; }
  void resetPendingStallChecks() {}
  void armStallCheckForAxesNotAtTarget(uint64_t) {}
  void setAxisIsWithinCtrlDBExtTraj(bool) {}
};
'''
preamble += '\n'.join(line for line in header.splitlines() if not line.startswith('#include'))
preamble = preamble.replace('  private:', '  public:')
# Compile actual methods; only publication/configuration boundaries are stubs.
methods = '\n'.join(method(signature) for signature in (
    'ecmcMasterSlaveStateMachine::ecmcMasterSlaveStateMachine(',
    'ecmcMasterSlaveStateMachine::~ecmcMasterSlaveStateMachine()',
    'void ecmcMasterSlaveStateMachine::execute()',
    'int ecmcMasterSlaveStateMachine::stateIdle()',
    'int ecmcMasterSlaveStateMachine::stateSlave()',
    'int ecmcMasterSlaveStateMachine::stateMaster()',
    'int ecmcMasterSlaveStateMachine::stateReset()',
    'void ecmcMasterSlaveStateMachine::resetMasterRuntimeState()',
    'void ecmcMasterSlaveStateMachine::transitionTo(',
    'void ecmcMasterSlaveStateMachine::latchFault(',
    'void ecmcMasterSlaveStateMachine::enterIdleFromMaster()',
    'void ecmcMasterSlaveStateMachine::cancelMasterToIdle()',
    'void ecmcMasterSlaveStateMachine::abortMasterToIdle('))
methods += '\n'.join(method(signature, axis_source) for signature in (
    'int ecmcAxisBase::setExecute(bool execute) {',
    'int ecmcAxisBase::setExecute(bool execute, bool ignoreBusy) {',
    'void ecmcAxisBase::autoEnableSM() {'))
# Production enable handling with hardware/filter/MR boundaries stubbed.
methods += method('int ecmcAxisBase::setEnable(bool enable)', axis_source).replace(
    'ecmcAxisBase::setEnable(', 'ecmcAxisBase::setEnableProduction(', 1)
methods += method('int ecmcAxisBase::setEnableLocal(bool enable)', axis_source).replace(
    'mon_->getEnableAtTargetMon()', 'getMon()->getEnableAtTargetMon()')
methods += method('void ecmcAxisSequencer::setTrajAccAndDec()', seq_source)
methods += method('bool ecmcAxisSequencer::getBusy()', seq_source)
# Production common STOP setup and MOVEABS falling-edge branch.
seq_execute = method('int ecmcAxisSequencer::setExecute(bool execute)', seq_source)
stop_setup = seq_execute.split('  if (execRisingEdge) {', 1)[0]
pos_case = seq_execute.split('  case ECMC_CMD_MOVEABS:', 1)[1].split(
    '  case ECMC_CMD_MOVEMODULO:', 1)[0]
pos_stop = pos_case[pos_case.rindex('    errorCode = traj_->setExecute(statusWord.execute);'):]
pos_stop = pos_stop.split('    break;', 1)[0]
methods += '\n' + stop_setup.replace('ecmcAxisSequencer::setExecute(', 'ecmcAxisSequencer::stopPositionProduction(', 1)
methods += '\n  assert(!execute && !execRisingEdge && status.command == ECMC_CMD_MOVEABS);\n'
methods += pos_stop + '\n  return 0;\n}\n'
# Operational axis states, excluding startup.
operational = axis_source.split('case ECMC_AXIS_STATE_DISABLED:', 1)[1].split(
    '  const bool logAxisStateChange', 1)[0]
methods += '\nvoid ecmcAxisBase::updateEnabledState() {\n'
methods += '  auto &status = data_.status_; auto &statusWord = status.statusWord_;\n'
methods += '  const bool masterOK = true;\n  switch (axisState_) {\ncase ECMC_AXIS_STATE_DISABLED:'
methods += operational + '\n}\n'
busy = seq_source.split('// Reset busy (set in setExecute)', 1)[1].split(
    '// Set target position for different scenarios', 1)[0]
normal_busy = busy.split('// Normal motion', 1)[1].split('\n', 2)[1]
assert 'statusWord.localBusy' in normal_busy
methods += '\nvoid ecmcAxisBase::updatePositionBusy() {\n'
methods += '  auto &statusWord = data_.status_.statusWord_;\n'
methods += '  const bool trajBusy = trajectory.getBusy(), axisEnabled = statusWord.enabled;\n'
methods += '  const bool startupFinished = data_.status_.startupFinsished;\n'
methods += normal_busy + '\n}\n'
methods += r'''
int ecmcMasterSlaveStateMachine::initAsyn() { return 0; }
void ecmcMasterSlaveStateMachine::refreshAsyn() {}
void ecmcMasterSlaveStateMachine::setMrIgnoreEnableAlarm() {}
'''
# Exercise the production disabled-state busy cleanup, including the cycle
# where enable feedback has arrived but the axis state has not advanced yet.
disabled = axis_source.split('case ECMC_AXIS_STATE_DISABLED:', 1)[1]
disabled = disabled.split('    statusWord.busy = false;', 1)[0]
methods += '\nvoid ecmcAxisBase::clearDisabledBusy() {\n' + disabled + '\n}\n'
main = r'''
int main() {
  // Idle enable ownership: stopping/disabling an independently enabled
  // physical axis must not acquire motion ownership or disable its peer.
  // Use real setExecute, autoEnableSM, trajectories and SM transitions;
  // drive enable feedback and the sequencer/group boundaries are modeled.
  for (bool autoDisableGroup : {false, true}) {
    for (bool axisAutoDisable : {false, true}) {
      for (bool smBeforeAxisTick : {false, true}) {
        ecmcAxisData loData, hiData;
        ecmcTrajectoryTrapetz loTraj(loData, .001), hiTraj(hiData, .001);
        ecmcAxisBase lo(loData, loTraj), hi(hiData, hiTraj);
        ecmcAxisGroup masters, slaves;
        slaves.axis = &lo; slaves.data = &loData;
        slaves.trajectory = &loTraj; slaves.peer = &hi;
        slaves.autoDisableEnabled = axisAutoDisable;
        ecmcMasterSlaveStateMachine sm(nullptr, 0, "idle enable ownership",
                                        .001, &masters, &slaves, 0, autoDisableGroup);
        sm.validationOK_ = true;
        sm.timeCounter_ = MST_SLV_START_DELAY_S;
        sm.idleCounter_ = 3;
        for (auto* a : {&lo, &hi}) {
          a->trajectory.setAcc(1); a->trajectory.setDec(1);
          a->trajectory.setTargetVel(.4);
        }
        auto checkIdle = [&]() {
          assert(!loData.status_.statusWord_.localBusy && !loData.status_.statusWord_.globalBusy);
          assert(!hiData.status_.statusWord_.localBusy && !hiData.status_.statusWord_.globalBusy);
          assert(sm.state_ == ECMC_MST_SLV_STATE_IDLE);
          assert(slaves.enableCalls == 0 && masters.enableCalls == 0);
          assert(!slaves.blocked && !masters.blocked);
          assert(lo.executed == 0 && hi.executed == 0);
        };
        auto cycle = [&]() {
          checkIdle();
          if (smBeforeAxisTick) sm.execute();
          assert(lo.tick() == 0 && hi.tick() == 0);
          if (!smBeforeAxisTick) sm.execute();
          checkIdle();
        };
        // Exercise both directions: LO disable leaves HI enabled and vice versa.
        for (auto* disabled : {&lo, &hi}) {
          auto* retained = disabled == &lo ? &hi : &lo;
          lo.setEnable(true); hi.setEnable(true);
          for (int i = 0; i < 250; ++i) {
            cycle();
            assert(lo.getEnable() && hi.getEnable());
          }
          disabled->setEnable(false);
          checkIdle(); // Observe even a transient Busy before the next RT tick.
          for (int i = 0; i < 250; ++i) {
            cycle();
            assert(!disabled->getEnable() && !disabled->data_.status_.statusWord_.enabled);
            assert(retained->getEnable() && retained->data_.status_.statusWord_.enabled);
          }
        }
      }
    }
  }
  // Production enable and MOVEABS STOP with delayed amplifier/brake feedback.
  for (int openDelay : {0, 1, 50, 250}) {
    for (int closeDelay : {0, 1, 50, 250}) {
      for (bool smBeforeAxisTick : {false, true}) {
        ecmcAxisData loData, hiData;
        ecmcTrajectoryTrapetz loTraj(loData, .001), hiTraj(hiData, .001);
        ecmcAxisBase lo(loData, loTraj), hi(hiData, hiTraj);
        ecmcAxisGroup masters, slaves;
        slaves.axis = &lo; slaves.data = &loData; slaves.trajectory = &loTraj; slaves.peer = &hi;
        slaves.autoDisableEnabled = false;
        ecmcMasterSlaveStateMachine sm(nullptr, 0, "delayed idle disable",
                                        .001, &masters, &slaves, 0, 1);
        sm.validationOK_ = true;
        sm.timeCounter_ = MST_SLV_START_DELAY_S;
        sm.idleCounter_ = 3;
        for (auto* a : {&lo, &hi}) {
          a->productionEnable = a->seq_.productionStop = true;
          a->enableDelay = openDelay; a->disableDelay = closeDelay;
          a->data_.status_.startupFinsished = true;
          a->trajectory.setAcc(1); a->trajectory.setDec(1);
          a->trajectory.setTargetVel(.4);
        }
        auto check = [&]() {
          assert(!lo.getBusy() && !hi.getBusy());
          assert(!lo.seq_.getBusy() && !hi.seq_.getBusy());
          assert(sm.state_ == ECMC_MST_SLV_STATE_IDLE);
          assert(slaves.enableCalls == 0 && masters.enableCalls == 0);
          assert(!slaves.blocked && !masters.blocked);
          assert(lo.executed == 0 && hi.executed == 0);
        };
        auto cycle = [&]() {
          check();
          if (smBeforeAxisTick) { sm.execute(); check(); }
          assert(lo.tick() == 0); check();
          assert(hi.tick() == 0); check();
          if (!smBeforeAxisTick) { sm.execute(); check(); }
        };
        for (auto* disabled : {&lo, &hi}) {
          auto* retained = disabled == &lo ? &hi : &lo;
          assert(lo.setEnable(true) == 0 && hi.setEnable(true) == 0);
          for (int i = 0; i < openDelay + 250; ++i) cycle();
          assert(loData.status_.statusWord_.enabled && hiData.status_.statusWord_.enabled);
          assert(disabled->setEnable(false) == 0);
          assert(!disabled->data_.control_.controlWord_.enableCmd);
          assert(disabled->mrStopRequests > 0);
          check();
          for (int i = 0; i < closeDelay + 250; ++i) {
            cycle();
            assert(!disabled->getEnable());
            assert(retained->getEnable() && retained->data_.status_.statusWord_.enabled);
            assert(retained->data_.control_.controlWord_.enableCmd);
          }
          assert(!disabled->data_.status_.statusWord_.enabled);
        }
      }
    }
  }
  // Regression: STOP (including motor-record STOP after a drive fault)
  // can arrive after enable feedback but before queued motion executes.
  // No DISABLED cycle may be needed to release global Busy.
  for (bool driveFault : {false, true}) {
    ecmcAxisData d;
    ecmcTrajectoryTrapetz t(d, .001);
    ecmcAxisBase a(d, t);
    t.setAcc(1); t.setDec(1); t.setTargetVel(.4); t.setTargetPos(.2);
    assert(a.setExecute(true) == 0);
    assert(a.autoEnableRequest_ && a.getBusy() && !t.getBusy());
    a.setEnable(true);
    a.autoEnableTimeCounter_ = .1;
    if (driveFault) a.setErrorID(ERROR_AXIS_SLAVED_AXIS_IN_ERROR);
    assert(a.setExecute(false) == 0);
    assert(!a.autoEnableRequest_ && !a.motionStartPending_);
    assert(!d.status_.statusWord_.globalBusy && !a.getBusy());
    assert(a.autoEnableTimeCounter_ == 0 && a.executed == 0);
    a.errorReset();
    for (int cycle = 0; cycle < 10; ++cycle) assert(a.tick() == 0);
    assert(!a.getBusy() && a.executed == 0);
  }
  // Exercise the shared cancellation path for each command kind.
  // The sequencer boundary in this harness is a trapezoidal trajectory stub:
  // this tests pending ownership, not actual homing/PVT execution.
  for (auto command : {ECMC_CMD_MOVEABS, ECMC_CMD_MOVEREL, ECMC_CMD_MOVEVEL,
                       ECMC_CMD_HOMING, ECMC_CMD_MOVEPVTABS}) {
    for (bool encoderWake : {false, true}) {
      ecmcAxisData d;
      ecmcTrajectoryTrapetz t(d, .001);
      ecmcAxisBase a(d, t);
      d.control_.command = command;
      d.status_.command = command;
      t.setAcc(1); t.setDec(1); t.setTargetVel(.4); t.setTargetPos(.2);
      assert(a.setExecute(true) == 0 && a.autoEnableRequest_);
      if (encoderWake) {
        a.encoderPowerEnablePending_ = true;
        a.motionStartPending_ = true;
      } else {
        a.setEnable(true);
      }
      assert(a.setExecute(false) == 0);
      assert(!a.autoEnableRequest_ && !a.motionStartPending_);
      assert(!a.encoderPowerEnablePending_ && !a.getBusy());
      for (int cycle = 0; cycle < 10; ++cycle) assert(a.tick() == 0);
      assert(a.executed == 0);
    }
  }
  // Cancel and explicitly request a new target before the next RT tick.
  {
    ecmcAxisData d;
    ecmcTrajectoryTrapetz t(d, .001);
    ecmcAxisBase a(d, t);
    t.setAcc(1); t.setDec(1); t.setTargetVel(.4); t.setTargetPos(.2);
    assert(a.setExecute(true) == 0);
    a.setEnable(true);
    assert(a.setExecute(false) == 0 && !a.getBusy());
    t.setTargetPos(.1);
    // Compare against an independent, explicitly enabled axis without an
    // abandoned request. The legacy trapezoidal algorithm can finish
    // slightly short of an arbitrary target at finite cycle resolution.
    ecmcAxisData referenceData;
    ecmcTrajectoryTrapetz referenceTraj(referenceData, .001);
    ecmcAxisBase reference(referenceData, referenceTraj);
    reference.setEnable(true);
    referenceTraj.setAcc(1); referenceTraj.setDec(1);
    referenceTraj.setTargetVel(.4); referenceTraj.setTargetPos(.1);
    assert(reference.setExecute(true) == 0);
    assert(a.setExecute(true) == 0);
    for (int cycle = 0; cycle < 2000; ++cycle) {
      const double actual = a.tick();
      const double expected = reference.tick();
      assert(actual == expected);
      assert(t.getNextVel() == referenceTraj.getNextVel());
      assert(a.getBusy() == reference.getBusy());
      assert(a.getExecute() == reference.getExecute());
    }
    assert(a.executed == 1 && reference.executed == 1);
    assert(!a.getBusy() && !reference.getBusy());
    assert(!a.getError() && !reference.getError());
    assert(std::abs(t.ecmcTrajectoryBase::getCurrentPosSet() - .1) < 3e-5);
  }
  // A slave fault before the first trajectory execution must release
  // master ownership, cancel the queued request and prevent replay.
  {
    ecmcAxisData d;
    ecmcTrajectoryTrapetz t(d, .001);
    ecmcAxisBase a(d, t);
    ecmcAxisGroup masters, slaves;
    masters.axis = &a; masters.data = &d; masters.trajectory = &t;
    ecmcMasterSlaveStateMachine machine(nullptr, 0, "first move fault", .001, &masters, &slaves, 0, 0);
    machine.validationOK_ = true;
    machine.timeCounter_ = MST_SLV_START_DELAY_S;
    machine.idleCounter_ = 3;
    t.setAcc(1); t.setDec(1); t.setTargetVel(.4); t.setTargetPos(.2);
    assert(a.setExecute(true) == 0 && a.autoEnableRequest_);
    a.setEnable(true);
    slaves.status.allEnableCmd = slaves.status.allEnabled = slaves.status.anyEnabled = true;
    machine.stateIdle();
    assert(machine.state_ == ECMC_MST_SLV_STATE_MASTERS);
    slaves.error = ERROR_AXIS_SLAVED_AXIS_IN_ERROR;
    for (int cycle = 0; cycle < 10 && machine.state_ != ECMC_MST_SLV_STATE_IDLE; ++cycle) {
      machine.stateMaster();
    }
    assert(machine.state_ == ECMC_MST_SLV_STATE_IDLE);
    assert(!a.getBusy() && !a.autoEnableRequest_ && a.executed == 0);
    assert(slaves.requestedSource == ECMC_DATA_SOURCE_INTERNAL);
    slaves.error = 0;
    masters.setErrorReset();
    slaves.status.allEnableCmd = slaves.status.allEnabled = slaves.status.anyEnabled = false;
    slaves.status.allTrajExternal = slaves.status.anyTrajExternal = false;
    for (int cycle = 0; cycle < 10; ++cycle) {
      machine.stateIdle();
      assert(a.tick() == 0);
    }
    assert(!slaves.blocked && !a.getBusy() && a.executed == 0);
  }
  // Cancel during IDLE preparation and MASTER source acknowledgement.
  // The other master remains enabled until the state machine handles disable.
  for (bool enteredMaster : {false, true}) {
    ecmcAxisData d, peerData;
    ecmcTrajectoryTrapetz t(d, .001), peerTraj(peerData, .001);
    ecmcAxisBase a(d, t), peer(peerData, peerTraj);
    ecmcAxisGroup masters, slaves;
    masters.axis = &a; masters.peer = &peer;
    masters.data = &d; masters.trajectory = &t;
    masters.realisticEnable = slaves.realisticEnable = true;
    ecmcMasterSlaveStateMachine sm(nullptr, 0, "pending disable group", .001, &masters, &slaves, 0, 0);
    sm.validationOK_ = true; sm.timeCounter_ = MST_SLV_START_DELAY_S; sm.idleCounter_ = 3;
    for (auto* axis : {&a, &peer}) {
      axis->trajectory.setAcc(1); axis->trajectory.setDec(1);
      axis->trajectory.setTargetVel(.4);
    }
    a.setEnable(true);
    t.setTargetPos(.2);
    assert(a.setExecute(true) == 0 && a.motionStartPending_);
    sm.stateIdle();
    assert(peer.getEnable() && a.getBusy());
    if (enteredMaster) {
      slaves.status.allEnabled = slaves.status.anyEnabled = slaves.status.allEnableCmd = true;
      sm.stateIdle();
      assert(sm.state_ == ECMC_MST_SLV_STATE_MASTERS);
    }
    assert(a.setEnable(false) == 0 && !a.getBusy());
    for (int i = 0; i < 50; ++i) {
      sm.execute(); assert(a.tick() == 0); assert(peer.tick() == 0);
      assert(!a.getEnable() && !peer.getEnable() && !a.getBusy());
      assert(a.executed == 0 && !a.getError() && !sm.lastFaultCode_);
    }
    assert(sm.state_ == ECMC_MST_SLV_STATE_IDLE);
    // A genuinely new command is allowed, including subsequent hot moves.
    a.setEnable(true);
    t.setTargetPos(.15);
    assert(a.setExecute(true) == 0 && a.getBusy());
    sm.stateIdle();
    slaves.status.allEnabled = slaves.status.anyEnabled = slaves.status.allEnableCmd = true;
    sm.stateIdle();
    slaves.status.allTrajExternal = true;
    sm.stateMaster();
    for (int i = 0; i < 2000; ++i) { a.tick(); peer.tick(); sm.execute(); }
    assert(a.executed == 1 && !a.getBusy() && !sm.lastFaultCode_);
    assert(sm.state_ == ECMC_MST_SLV_STATE_MASTERS && sm.masterTrajectoryStartAllowed_);
    sm.masterAtTargetTimeoutS_ = .01;
    for (int i = 0; i < 100; ++i) sm.execute();
    assert(sm.state_ == ECMC_MST_SLV_STATE_MASTERS && !sm.lastFaultCode_);
    a.setExecute(false);
    t.setTargetPos(.3);
    assert(a.setExecute(true) == 0 && a.executed == 2 && !a.motionStartPending_);
    for (int i = 0; i < 2000; ++i) { a.tick(); peer.tick(); sm.execute(); }
    assert(!a.getBusy() && !sm.lastFaultCode_);
    a.setEnable(false);
    sm.execute();
    assert(sm.state_ == ECMC_MST_SLV_STATE_IDLE && !a.getEnable() && !peer.getEnable());
    assert(!sm.lastFaultCode_ && !a.getError());
  }
  // Native execute may arrive on the final DISABLED cycle after explicit
  // enable. Losing globalBusy here leaves the group waiting for a master
  // request while the master waits for group readiness, until 0x1432f.
  {
    ecmcAxisData d;
    ecmcTrajectoryTrapetz t(d, .001);
    ecmcAxisBase a(d, t);
    bool ready = false;
    a.motionStartPermissive_ = &ready;
    a.setEnable(true);
    t.setAcc(1); t.setDec(1); t.setTargetVel(.4); t.setTargetPos(.2);
    assert(a.setExecute(true) == 0 && a.motionStartPending_);
    a.clearDisabledBusy();
    assert(a.getBusy());
    for (int i = 0; i < 50; ++i) assert(a.tick() == 0);
    ready = true;
    for (int i = 0; i < 2000; ++i) a.tick();
    assert(a.executed == 1 && !a.getError());
    assert(std::abs(t.ecmcTrajectoryBase::getCurrentPosSet() - .2) < 1e-9);
    // Ordinary disabled cleanup still clears stale global busy.
    a.setEnable(false);
    a.seq_.setGlobalBusy(true);
    a.clearDisabledBusy();
    assert(!a.getBusy());
  }
  // Encoder-power live fixture: disabling the axis auto-disable flag invokes
  // the physical group's immediate-disable fallback when SLAVE completes.
  // A long positive timeout retains enable without changing that SM policy.
  for (bool axisAutoDisable : {false,true}) {
    ecmcAxisGroup masters, slaves;
    slaves.status.allEnabled = slaves.status.anyEnabled = slaves.status.allEnableCmd = true;
    slaves.autoDisableEnabled = axisAutoDisable;
    ecmcMasterSlaveStateMachine machine(nullptr, 0, "physical completion", .001, &masters, &slaves, 0, 0);
    machine.state_ = ECMC_MST_SLV_STATE_SLAVES;
    machine.stateSlave();
    assert(machine.state_ == ECMC_MST_SLV_STATE_IDLE);
    assert(slaves.enableCalls == (axisAutoDisable ? 0 : 1));
    if (!axisAutoDisable) assert(!slaves.enableRequested);
  }
  // Live failure: slaves are already enabled after physical preparation, CEN
  // receives enable/move, and the idle GAP master is still disabled. The fast
  // path must prepare the whole master group before entering MASTER state.
  for (bool skipMasterPreparation : {true, false}) {
    ecmcAxisData data;
    ecmcTrajectoryTrapetz trajectory(data, .001);
    ecmcAxisBase axis(data, trajectory);
    ecmcAxisGroup masters, slaves;
    masters.axis = &axis; masters.data = &data; masters.trajectory = &trajectory;
    masters.otherMasterEnabled = masters.otherMasterEnableCmd = false;
    slaves.status.allEnabled = slaves.status.anyEnabled = slaves.status.allEnableCmd = true;
    ecmcMasterSlaveStateMachine machine(nullptr, 0, "partial master", .001, &masters, &slaves, 0, 0);
    machine.validationOK_ = true;
    machine.timeCounter_ = MST_SLV_START_DELAY_S;
    machine.idleCounter_ = 3;
    data.status_.statusWord_.enable = data.status_.statusWord_.enabled = true;
    trajectory.setEnable(true); trajectory.setAcc(1); trajectory.setDec(1);
    trajectory.setTargetVel(.4); trajectory.setTargetPos(.6);
    assert(axis.setExecute(true) == 0);
    axis.tick();
    if (skipMasterPreparation) {
      // Negative control: the old fast path entered MASTER with GAP disabled.
      // The production abort path then produces exactly the reported error.
      machine.state_ = ECMC_MST_SLV_STATE_MASTERS;
      machine.stateMaster();
      assert(machine.lastFaultCode_ == ERROR_AXIS_SLAVED_AXIS_INTERLOCK);
      assert(masters.error == ERROR_AXIS_SLAVED_AXIS_INTERLOCK);
      continue;
    }
    machine.stateIdle();
    assert(machine.state_ == ECMC_MST_SLV_STATE_IDLE);
    assert(machine.status_ == ECMC_MST_SLV_STATUS_PREPARING_MASTER);
    assert(masters.enableCalls == 1 && masters.otherMasterEnableCmd);
    assert(!trajectory.getExecute() && axis.getBusy());
    machine.stateIdle();
    assert(machine.state_ == ECMC_MST_SLV_STATE_MASTERS);
    slaves.status.allTrajExternal = true;
    for (int i = 0; i < 3000; ++i) {
      axis.tick(); machine.execute();
      assert(machine.lastFaultCode_ == 0 && masters.error == 0);
    }
    assert(std::abs(trajectory.ecmcTrajectoryBase::getCurrentPosSet() - .6) < 1e-9);
  }
  for (bool guarded : {false, true}) for (int brakeDelay : {0, 50, 250, 1000}) {
    ecmcAxisData data;
    ecmcTrajectoryTrapetz trajectory(data, .001);
    ecmcAxisBase axis(data, trajectory);
    ecmcAxisGroup masters, slaves;
    masters.axis = &axis;
    masters.trajectory = &trajectory;
    masters.data = &data;
    ecmcMasterSlaveStateMachine machine(nullptr, 0, "slit", .001, &masters, &slaves, 0, 0);
    // Removing only the start permission reproduces the old sequencing while
    // keeping exactly the same trajectory and state-machine calculations.
    if (!guarded) axis.motionStartPermissive_ = nullptr;
    machine.validationOK_ = true;
    data.status_.statusWord_.enabled = data.status_.statusWord_.enable = true;
    trajectory.setAcc(1); trajectory.setDec(1); trajectory.setEmergDec(2);
    trajectory.setTargetVel(.4); trajectory.setStartPos(0); trajectory.setEnable(true);
    trajectory.setTargetPos(.15); axis.setExecute(true);
    if (guarded) {
      assert(axis.motionStartPending_ && axis.getBusy());
      assert(!trajectory.getExecute() && !trajectory.getBusy() && axis.executed == 0);
    }
    double physical = 0, previous = 0, maxLag = 0;
    int enabledTicks = 0, sourceTicks = 0;
    for (int cycle = 0; cycle < 3000; ++cycle) {
      const double setpoint = axis.tick();
      if (slaves.status.allEnabled && slaves.status.allTrajExternal) physical += setpoint - previous;
      // This detects lost initial motion even if the final master position is correct.
      maxLag = std::max(maxLag, std::abs(setpoint - physical));
      if (guarded) assert(std::abs(setpoint - physical) < 1e-12);
      previous = setpoint;
      machine.execute();
      if (slaves.enableRequested && ++enabledTicks > brakeDelay) {
        slaves.status.allEnableCmd = slaves.status.allEnabled = slaves.status.anyEnabled = true;
      }
      if (slaves.requestedSource == ECMC_DATA_SOURCE_EXTERNAL && ++sourceTicks > 3) {
        slaves.status.allTrajExternal = slaves.status.anyTrajExternal = true;
      }
      assert(machine.lastFaultCode_ == 0 && masters.error == 0);
    }
    assert(!trajectory.getBusy());
    if (guarded) assert(std::abs(physical - .15) < 1e-9);
    else {
      assert(physical < .15 && maxLag > 0);
      if (brakeDelay >= 250) assert(maxLag > .03); // live following-error threshold
    }
    // A subsequent cold start must re-arm the barrier, not inherit readiness.
    machine.stateReset();
    assert(!machine.masterTrajectoryStartAllowed_);
    // Disabled state machine leaves standalone master movement available.
    machine.control_.enable = false;
    machine.execute();
    assert(machine.masterTrajectoryStartAllowed_);
  }
  // No acknowledgement is bounded by the existing preparation timeout.
  ecmcAxisData data;
  ecmcTrajectoryTrapetz trajectory(data, .001);
  ecmcAxisBase axis(data, trajectory);
  ecmcAxisGroup masters, slaves;
  masters.axis = &axis;
  masters.trajectory = &trajectory; masters.data = &data;
  ecmcMasterSlaveStateMachine machine(nullptr, 0, "timeout", .001, &masters, &slaves, 0, 0);
  machine.validationOK_ = true;
  machine.masterPrepareTimeoutS_ = .05;
  data.status_.statusWord_.enable = data.status_.statusWord_.enabled = true;
  trajectory.setEnable(true); trajectory.setAcc(1); trajectory.setDec(1);
  trajectory.setTargetVel(.4); trajectory.setTargetPos(.15); axis.setExecute(true);
  for (int cycle = 0; cycle < 250; ++cycle) {
    assert(axis.tick() == 0);
    machine.execute();
  }
  assert(machine.lastFaultCode_ == ERROR_MST_SLV_SM_PREPARE_MASTER_TIMEOUT);
  assert(!trajectory.getBusy());

  // Drive readiness alone cannot start motion if source acknowledgement fails.
  machine.stateReset();
  machine.masterPrepareTimeoutS_ = 1;
  data.status_.statusWord_.enable = data.status_.statusWord_.enabled = true;
  trajectory.setEnable(true); trajectory.setTargetPos(.15); axis.setExecute(true);
  slaves.status.allEnableCmd = slaves.status.allEnabled = slaves.status.anyEnabled = true;
  slaves.status.allTrajExternal = false;
  slaves.requestedSource = ECMC_DATA_SOURCE_INTERNAL;
  for (int cycle = 0; cycle < 50; ++cycle) {
    assert(axis.tick() == 0);
    machine.execute();
  }
  assert(machine.lastFaultCode_ == ERROR_MST_SLV_SM_SLAVE_TRAJ_SRC_TIMEOUT);

  // A genuine slave interlock remains fatal and is logged before group cleanup.
  machine.stateReset();
  machine.state_ = machine.trackedState_ = ECMC_MST_SLV_STATE_MASTERS;
  data.status_.statusWord_.enable = data.status_.statusWord_.enabled = true;
  masters.otherMasterEnabled = masters.otherMasterEnableCmd = true;
  data.status_.statusWord_.globalBusy = true;
  slaves.status.allEnableCmd = slaves.status.allEnabled = true;
  slaves.status.allTrajExternal = true;
  slaves.status.anyIlocked = true;
  machine.stateMaster();
  assert(machine.lastFaultCode_ == ERROR_AXIS_SLAVED_AXIS_INTERLOCK);
  assert(slaves.interlockLogs == 1 && masters.error == ERROR_AXIS_SLAVED_AXIS_INTERLOCK);

  // Pending starts cancel on STOP, disable, errors, holds and command blocking;
  // returning readiness later must not replay an abandoned command.
  for (int cancellation = 0; cancellation < 5; ++cancellation) {
    ecmcAxisData d;
    ecmcTrajectoryTrapetz t(d, .001);
    ecmcAxisBase a(d, t);
    bool ready = false;
    a.motionStartPermissive_ = &ready;
    d.status_.statusWord_.enable = d.status_.statusWord_.enabled = true;
    t.setEnable(true); t.setAcc(1); t.setDec(1); t.setTargetVel(.4); t.setTargetPos(.15);
    assert(a.setExecute(true) == 0 && a.motionStartPending_ && a.getBusy());
    if (cancellation == 0) a.setExecute(false);
    if (cancellation == 1) a.setEnable(false);
    if (cancellation == 2) a.setErrorID(ERROR_AXIS_SLAVED_AXIS_INTERLOCK);
    if (cancellation == 3) a.startupHeld = true;
    if (cancellation == 4) a.blocked = true;
    a.tick();
    assert(!a.motionStartPending_ && !a.getBusy());
    ready = true; a.errorReset(); a.startupHeld = a.blocked = false;
    for (int i = 0; i < 20; ++i) assert(a.tick() == 0);
    assert(a.executed == 0 && !t.getExecute());
  }

  // Coordinated waiting also works with explicit enable and auto-enable off.
  ecmcAxisData manualData;
  ecmcTrajectoryTrapetz manualTraj(manualData, .001);
  ecmcAxisBase manual(manualData, manualTraj);
  bool manualReady = false;
  manual.motionStartPermissive_ = &manualReady;
  manual.enableAutoEnable_ = false;
  manual.autoEnableTimoutS_ = -1;
  manualData.status_.statusWord_.enable = manualData.status_.statusWord_.enabled = true;
  manualTraj.setEnable(true); manualTraj.setAcc(1); manualTraj.setDec(1);
  manualTraj.setTargetVel(.4); manualTraj.setTargetPos(.15);
  manual.ignoredMotionMessage_ = ECMC_CMD_MOVEABS;
  manual.setExecute(true);
  for (int i = 0; i < 250; ++i) assert(manual.tick() == 0);
  assert(manual.getBusy() && manual.executed == 0);
  assert(manual.ignoredMotionMessage_ == ECMC_CMD_MOVEABS);
  manualReady = true;
  for (int i = 0; i < 2000; ++i) manual.tick();
  assert(std::abs(manualTraj.ecmcTrajectoryBase::getCurrentPosSet() - .15) < 1e-9);
  assert(manual.executed == 1);
  assert(manual.ignoredMotionMessage_ == ECMC_CMD_NOCMD);
  std::cout << "Master/slave startup: real state transitions wait for drive/brake/source acknowledgement; no missed motion, reset/disabled behavior and timeout verified.\n";
}
'''
with tempfile.TemporaryDirectory(prefix='ecmc-master-start-') as directory:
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
