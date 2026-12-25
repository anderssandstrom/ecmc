#!/usr/bin/env python3
"""Run production PVT controller lifecycle methods with controlled axis boundaries.

The axis double records accepted motion, stop requests and trigger activity.
This isolates group rollback from hardware, not the actual axis stop ramp.
"""
from pathlib import Path
import os
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
source = (root / 'devEcmcSup/motion/ecmcPVTController.cpp').read_text()
header = (root / 'devEcmcSup/motion/ecmcPVTController.h').read_text()

def method(signature):
    start = source.index(signature)
    brace = source.index('{', start)
    depth, end = 1, brace + 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end]

program = r'''
#include <vector>
#include <cmath>
#include <cstddef>
#include <memory>
#include <iostream>
#include <cassert>
#include "ecmcErrorsList.h"
using std::size_t;
#define ecmcRtLoggerLogDebug(...) ((void)0)
#define ecmcRtLoggerLogError(...) ((void)0)
#define ECMC_RT_LOG_AXIS_PVT_DEBUG(...) ((void)0)
#define ECMC_CMD_MOVEABS 3
#define ECMC_MAX_AXES 128
enum trgMode { TRG_INT_ON_SEG_CHANGE, TRG_EXT_ON_PULSE_TRG };
class ecmcError {
public:
  int error = 0;
  int setErrorID(int e) { error = e; return e; }
  int getErrorID() const { return error; }
  void errorReset() { error = 0; }
};
class ecmcDataLink : public ecmcError {
public:
  int output = 0;
  int writeDataValue(size_t, int value) { output = value; return 0; }
};
class ecmcDataAccess;
class ecmcAsynPortDriver;
class ecmcAsynDataItem;
struct ecmcAxisPVTSequence {
  bool busy = false;
  int triggers = 0;
  size_t getResultCapacity() const { return 4096; }
  size_t getResultBufferSize() const { return triggers; }
  bool resultOverflow() const { return false; }
  void setBusy(bool value) { busy = value; }
  bool getBusy() { return busy; }
  void setExecute(bool value) { busy = value; }
  void setNextTime(double) {}
  void setCurrTime(double) {}
  double endTime() { return 1.; }
  void setTrgDAQMode(trgMode) {}
  void setTrgDAQ() { ++triggers; }
  void startPosition(double *value) { *value = .25; }
  bool getRelMode() { return false; }
  void setPositionOffset(double) {}
};
struct ecmcAxisBase {
  struct Seq {
    bool globalBusy = false;
    ecmcAxisPVTSequence *binding = nullptr;
    int setPVTObject(ecmcAxisPVTSequence *p) { binding = p; return 0; }
    void setGlobalBusy(bool value) { globalBusy = value; }
  } seq;
  struct Mon {
    bool getEnableAtTargetMon() { return false; }
    bool getAtTarget() { return true; }
  } mon;
  ecmcAxisPVTSequence pvt;
  bool enabled = true, enable = true, moving = false, interlocked = false;
  int fault = 0, startError = 0, pvtError = 0, enableError = 0;
  int stops = 0, moves = 0, pvtStarts = 0;
  int stopDelay = 0;
  int getAxisID() { return 1; }
  ecmcAxisBase() { seq.binding = &pvt; }
  ecmcAxisPVTSequence *getPVTObject() { return seq.binding; }
  Seq *getSeq() { return &seq; }
  Mon *getMon() { return &mon; }
  int getErrorID() { return fault; }
  bool getError() { return fault != 0; }
  bool getSumInterlockOrStop() { return interlocked; }
  bool getEnable() { return enable; }
  bool getEnabled() { return enabled; }
  int setEnable(bool value) {
    if (value && enableError) return enableError;
    enabled = enable = value;
    return 0;
  }
  bool getTrajBusy() { return moving; }
  bool getLocalBusy() { return moving; }
  bool getGlobalBusy() { return seq.globalBusy; }
  double getCurrentPositionSetpoint() { return 0.; }
  int moveAbsolutePosition(double) {
    if (startError) return startError;
    ++moves; moving = true; return 0;
  }
  int movePVTAbs(bool) {
    if (pvtError) return pvtError;
    ++pvtStarts; moving = true; pvt.busy = true; return 0;
  }
  int stopMotion(int) { ++stops; if (!stopDelay) moving = false; pvt.busy = false; return 0; }
  void tick() { if (stops && stopDelay && --stopDelay == 0) moving = false; }
  void setTargetPosToCurrSetPos() {}
  int setCommand(int) { return 0; }
};
'''
program += r'''
class ecmcPVTProfileStore {
public:
  static constexpr unsigned int Capacity = 32;
  struct AxisProfile { int axis; std::unique_ptr<ecmcAxisPVTSequence> trajectory; };
  struct Profile { std::vector<AxisProfile> axes; std::vector<double> triggerTimes; size_t triggerCapacity = 0, expectedTriggers = 0; unsigned int acquisitionRun = 0; bool acquisitionDone = false, acquisitionValid = false; };
  std::unique_ptr<Profile> entry;
  bool publish(unsigned int id, std::unique_ptr<Profile> p) {
    if (id || entry) return false;
    entry = std::move(p);
    return true;
  }
  bool exchange(unsigned int id, std::unique_ptr<Profile> &p) { if (id || !p) return false; entry.swap(p); return true; }
  Profile *getMutable(unsigned int id) { return id ? nullptr : entry.get(); }
  const Profile *get(unsigned int id) const { return id ? nullptr : entry.get(); }
};
'''
program += '\n' + (root / 'devEcmcSup/com/ecmcBackend.h').read_text() + '\n'
program += '\n'.join(line for line in header.splitlines() if not line.startswith('#include'))
program += '\n' + '\n'.join(method(sig) for sig in (
    'ecmcPVTController::ecmcPVTController(',
    'ecmcPVTController::~ecmcPVTController()',
    'void ecmcPVTController::addAxis(',
    'void ecmcPVTController::clearPVTAxes()',
    'void ecmcPVTController::setExecute(',
    'void ecmcPVTController::execute()',
    'bool ecmcPVTController::containsAxis(',
    'void ecmcPVTController::prepareIndependentBindings()',
    'bool ecmcPVTController::registerProfile(',
    'bool ecmcPVTController::exchangeProfile(',
    'bool ecmcPVTController::hasProfile(',
    'int ecmcPVTController::selectProfile(',
    'int ecmcPVTController::startIndependentBoundProfile()',
    'bool ecmcPVTController::independentBindingsActive()',
    'int ecmcPVTController::bindIndependentProfile(',
    'void ecmcPVTController::finishProfileAcquisition(',
    'void ecmcPVTController::restoreIndependentBindings()',
    'int ecmcPVTController::startBoundProfile()',
    'int ecmcPVTController::startTriggeredBoundProfile(',
    'void ecmcPVTController::restoreSequenceTrigger()',
    'int ecmcPVTController::setTriggerInfo(',
    'bool  ecmcPVTController::getBusy()',
    'int ecmcPVTController::triggMoveAxesToStart()',
    'int ecmcPVTController::axesAtStart()',
    'int ecmcPVTController::triggPVT()',
    'void ecmcPVTController::errorReset()',
    'int ecmcPVTController::validate()',
    'int ecmcPVTController::validateAxisBindings()',
    'int ecmcPVTController::anyAxisInterlocked()',
    'int ecmcPVTController::abortPVT()',
    'int ecmcPVTController::axisNotBusy()',
    'void ecmcPVTController::initPVT()',
    'int ecmcPVTController::setTriggerDuration(',
    'int ecmcPVTController::setAxesBusy(',
    'ecmcPVTSMType  ecmcPVTController::getSMState()',
    'void ecmcPVTController::setTriggerOutput(',
    'int ecmcPVTController::setEnable(',
    'int ecmcPVTController::checkEnabledState('))
program += r'''
int ecmcPVTController::initAsyn() { return 0; }
void ecmcPVTController::refreshAsyn() {}
int main() {
  int failures = 0;
  for (int scenario = 0; scenario < 4; ++scenario) {
    ecmcAxisBase first, second;
    ecmcPVTController controller(nullptr, .001);
    controller.addAxis(&first);
    controller.addAxis(&second);
    const char *name = "";
    if (scenario == 0) {
      name = "partial move-to-start failure stops previously started axis";
      second.startError = ERROR_AXIS_BLOCKED;
    } else if (scenario == 1) {
      name = "partial PVT start failure stops previously started axis";
      second.pvtError = ERROR_AXIS_BLOCKED;
    } else if (scenario == 2) {
      name = "enable failure terminates profile without starting motion";
      second.enabled = second.enable = false;
      second.enableError = ERROR_AXIS_BLOCKED;
    } else {
      name = "axis error during enable cannot be overwritten by feedback";
      second.fault = ERROR_AXIS_BLOCKED;
    }
    controller.setExecute(true);
    for (int cycle = 0; cycle < 20; ++cycle) {
      controller.execute();
      // Successful positioning completes only in the PVT startup scenario.
      if (scenario == 1 && controller.getSMState() == ECMC_PVT_WAIT_FOR_AXES_TO_REACH_START) {
        first.moving = second.moving = false;
      }
    }
    const bool attempted = scenario == 0 ? first.moves == 1 :
                           scenario == 1 ? first.pvtStarts == 1 : first.moves == 0;
    const bool stopped = scenario < 2 ? first.stops > 0 : true;
    const bool pass = attempted && stopped && !first.moving && !second.moving &&
                      !first.pvt.busy && !second.pvt.busy && !controller.getBusy() &&
                      !first.seq.globalBusy && !second.seq.globalBusy &&
                      controller.getErrorID() != 0 && first.pvt.triggers == 0 &&
                      second.pvt.triggers == 0 && controller.output == 0;
    std::cout << (pass ? "PASS " : "FAIL ") << name
              << " moves=" << first.moves << " pvtStarts=" << first.pvtStarts
              << " stops=" << first.stops << " busy=" << controller.getBusy()
              << " firstMoving=" << first.moving << " error=" << controller.getErrorID()
              << " state=" << controller.getSMState() << std::endl;
    failures += !pass;
  }
  // Model a deceleration ramp: controller Busy must remain until both axes
  // report trajectory idle, and no extra stop is required to finish the ramp.
  {
    ecmcAxisBase first, second;
    first.stopDelay = 5;
    second.startError = ERROR_AXIS_BLOCKED;
    ecmcPVTController controller(nullptr, .001);
    controller.addAxis(&first);
    controller.addAxis(&second);
    controller.setExecute(true);
    controller.execute();
    controller.execute();
    bool pass = first.moving && first.stops == 1 &&
                controller.getBusy() && controller.getSMState() == ECMC_PVT_ABORT;
    // Simulate external abort cleanup and a premature restart request.
    controller.clearPVTAxes();
    controller.setExecute(false);
    controller.setExecute(true);
    pass &= controller.getSMState() == ECMC_PVT_ABORT && first.stops == 1;
    for (int cycle = 0; cycle < 5; ++cycle) {
      controller.execute();
      pass &= controller.getBusy() && first.moving;
      first.tick();
    }
    controller.execute();
    pass &= !controller.getBusy() && !first.moving &&
            controller.getSMState() == ECMC_PVT_IDLE &&
            controller.getErrorID() == ERROR_AXIS_BLOCKED && first.stops == 1;
    std::cout << (pass ? "PASS " : "FAIL ") << "partial startup abort waits for deceleration" << std::endl;
    failures += !pass;
  }
  // A disabled axis is enabled before any profile positioning is issued.
  {
    ecmcAxisBase first, second;
    first.enabled = first.enable = false;
    second.enabled = second.enable = false;
    ecmcPVTController controller(nullptr, .001);
    controller.addAxis(&first);
    controller.addAxis(&second);
    controller.setExecute(true);
    controller.execute();
    bool pass = first.enabled && second.enabled &&
                first.moves == 0 && second.moves == 0 &&
                controller.getSMState() == ECMC_PVT_TRIGG_MOVE_AXES_TO_START;
    controller.execute();
    pass &= first.moves == 1 && second.moves == 1;
    controller.abortPVT();
    controller.execute();
    pass &= !first.moving && !second.moving && !controller.getBusy() &&
            !first.pvt.busy && !second.pvt.busy;
    std::cout << (pass ? "PASS " : "FAIL ") << "auto-enable and abort during positioning" << std::endl;
    failures += !pass;
  }
  // A prepared binding can be started repeatedly, but not while busy.
  {
    ecmcAxisBase first, second;
    ecmcPVTController controller(nullptr, .001);
    controller.addAxis(&first);
    controller.addAxis(&second);
    bool pass = controller.containsAxis(&first) && controller.containsAxis(&second);
    const auto generation = controller.abortGeneration();
    pass &= controller.startBoundProfile() == 0;
    pass &= controller.startBoundProfile() == ERROR_AXIS_BUSY;
    controller.abortPVT();
    pass &= controller.abortGeneration() == generation + 1;
    controller.execute();
    pass &= !controller.getBusy();
    pass &= controller.startBoundProfile() == 0;
    controller.abortPVT();
    controller.execute();
    pass &= !controller.getBusy();
    std::cout << (pass ? "PASS " : "FAIL ") << "repeat bound profile start" << std::endl;
    failures += !pass;
  }
  // A sequence can temporarily bind another trajectory and restore asyn.
  {
    ecmcAxisBase first, second;
    ecmcAxisPVTSequence independent;
    ecmcPVTController controller(nullptr, .001);
    controller.addAxis(&first);
    controller.prepareIndependentBindings();
    ecmcPVTController::ProfileBinding group[] = {{&second, &independent}};
    bool pass = controller.bindIndependentProfile(group, 1) == 0;
    pass &= controller.independentBindingsActive() &&
            second.getPVTObject() == &independent &&
            controller.containsAxis(&second) && !controller.containsAxis(&first);
    pass &= controller.startBoundProfile() == 0;
    controller.abortPVT();
    controller.execute();
    pass &= !controller.independentBindingsActive() &&
            second.getPVTObject() == &second.pvt &&
            controller.containsAxis(&first) && !controller.containsAxis(&second);
    std::cout << (pass ? "PASS " : "FAIL ") << "independent binding restoration" << std::endl;
    failures += !pass;
  }
  // Axis STOP/interlock during positioning must never launch interpolation.
  {
    ecmcAxisBase first, second;
    ecmcPVTController controller(nullptr, .001);
    controller.addAxis(&first);
    controller.addAxis(&second);
    bool pass = controller.startBoundProfile() == 0;
    controller.execute();
    controller.execute();
    pass &= controller.getSMState() == ECMC_PVT_WAIT_FOR_AXES_TO_REACH_START;
    first.interlocked = true;
    first.moving = false;
    controller.execute();
    controller.execute();
    pass &= first.pvtStarts == 0 && second.pvtStarts == 0 &&
            first.stops == 1 && second.stops == 1 &&
            !controller.getBusy() && controller.getErrorID() != 0;
    std::cout << (pass ? "PASS " : "FAIL ") << "positioning interlock prevents PVT start" << std::endl;
    failures += !pass;
  }
  // Repeat independent binding/abort, then start the original group again.
  {
    ecmcAxisBase first, second;
    ecmcAxisPVTSequence independent;
    ecmcPVTController controller(nullptr, .001);
    controller.addAxis(&first);
    controller.prepareIndependentBindings();
    ecmcPVTController::ProfileBinding group[] = {{&second, &independent}};
    bool pass = true;
    for (int run = 0; run < 3; ++run) {
      pass &= controller.bindIndependentProfile(group, 1) == 0;
      pass &= controller.startIndependentBoundProfile() == 0;
      controller.execute();
      controller.execute();
      controller.abortPVT();
      controller.execute();
      pass &= !controller.getBusy() && !controller.independentBindingsActive() &&
              second.getPVTObject() == &second.pvt &&
              controller.containsAxis(&first) && !controller.containsAxis(&second);
    }
    pass &= controller.startBoundProfile() == 0;
    controller.execute();
    controller.execute();
    pass &= first.moves == 1 && second.moves == 3;
    controller.abortPVT();
    controller.execute();
    pass &= !controller.getBusy();
    std::cout << (pass ? "PASS " : "FAIL ") << "repeated independent abort and original group restart" << std::endl;
    failures += !pass;
  }
  // Non-RT reservation excludes sequence ownership without RT locking.
  {
    ecmcPVTController controller(nullptr, .001);
    bool pass = controller.beginAsynOperation() && controller.asynReserved();
    pass &= controller.beginAsynOperation();
    controller.endAsynOperation();
    pass &= controller.asynReserved();
    controller.endAsynOperation();
    pass &= !controller.asynReserved();
    controller.setAsynRunPending(true);
    pass &= controller.asynReserved();
    controller.setAsynRunPending(false);
    controller.setSequenceOwned(true);
    pass &= !controller.beginAsynOperation();
    controller.setSequenceOwned(false);
    pass &= controller.beginAsynOperation();
    controller.endAsynOperation();
    std::cout << (pass ? "PASS " : "FAIL ") << "asyn sequence arbitration" << std::endl;
    failures += !pass;
  }
  // Trigger timing must follow interpolation, not the positioning phase.
  {
    ecmcAxisBase first;
    ecmcPVTController controller(nullptr, .001);
    controller.addAxis(&first);
    bool pass = controller.startTriggeredBoundProfile(.1, .2, 3, .01) == 0;
    for (int cycle = 0; cycle < 30; ++cycle) controller.execute();
    pass &= first.pvt.triggers == 0;
    first.moving = false;
    for (int cycle = 0; cycle < 950; ++cycle) controller.execute();
    pass &= first.pvt.triggers == 3;
    controller.abortPVT();
    controller.execute();
    pass &= !controller.getBusy();
    std::cout << (pass ? "PASS " : "FAIL ") << "trajectory-clock trigger" << std::endl;
    failures += !pass;
  }
  // Successful profile execution and completion must not call stopMotion.
  {
    ecmcAxisBase first, second;
    ecmcPVTController controller(nullptr, .001);
    controller.addAxis(&first);
    controller.addAxis(&second);
    controller.setExecute(true);
    for (int cycle = 0; cycle < 1050; ++cycle) {
      controller.execute();
      if (controller.getSMState() == ECMC_PVT_WAIT_FOR_AXES_TO_REACH_START)
        first.moving = second.moving = false;
    }
    bool pass = first.moves == 1 && second.moves == 1 &&
                first.pvtStarts == 1 && second.pvtStarts == 1 &&
                first.stops == 0 && second.stops == 0 &&
                !first.pvt.busy && !second.pvt.busy && !controller.getBusy() &&
                controller.getSMState() == ECMC_PVT_IDLE && controller.getErrorID() == 0 &&
                !first.seq.globalBusy && !second.seq.globalBusy;
    std::cout << (pass ? "PASS " : "FAIL ") << "normal multi-axis profile completion" << std::endl;
    failures += !pass;
  }
  return failures ? 1 : 0;
}
'''
with tempfile.TemporaryDirectory(prefix='ecmc-pvt-lifecycle-') as tmp:
    cpp, binary = Path(tmp) / 'checks.cpp', Path(tmp) / 'checks'
    cpp.write_text(program)
    subprocess.run([os.environ.get('CXX', 'c++'), '-std=c++17', '-O0', '-UNDEBUG',
                    '-fsanitize=address,undefined', '-fno-sanitize-recover=all',
                    '-I' + str(root / 'devEcmcSup/main'), str(cpp), '-o', str(binary)],
                   check=True)
    subprocess.run([str(binary)], check=True)
