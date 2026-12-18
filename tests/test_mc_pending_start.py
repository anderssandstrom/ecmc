#!/usr/bin/env python3
"""Run the production MC runtime against controlled axis/drive feedback.

The fixture models the exact pending flags, delayed publication of LocalBusy,
and request generations, independently of EPICS and EtherCAT.
"""
import os
from pathlib import Path
import subprocess
import tempfile

repo = Path(__file__).resolve().parents[1]
motion = repo / "devEcmcSup/motion"
header = (motion / "ecmcAxisBase.h").read_text()
getter = header[header.index("  bool getMotionStartPending() const {"):]
getter = getter[:getter.index("}") + 1]

axis = r'''
#pragma once
#include <stdint.h>
enum motionCommandTypes { ECMC_CMD_NOCMD, ECMC_CMD_MOVEABS, ECMC_CMD_MOVEREL,
                         ECMC_CMD_MOVEVEL, ECMC_CMD_HOMING };
enum { ECMC_DATA_SOURCE_INTERNAL, ECMC_DATA_SOURCE_EXTERNAL };
struct ecmcAxisDataStatus {
  struct { bool attarget = true, busy = false; } statusWord_;
};
struct Monitor { bool getEnableAtTargetMon() { return true; } };
class ecmcAxisBase {
public:
  bool autoEnableRequest_ = false, motionStartPending_ = false;
  bool deferred = false, encoderWake = false, manualPower = false;
  bool execute = false, local = false, traj = false, homed = true;
  int error = 0, source = ECMC_DATA_SOURCE_INTERNAL;
  unsigned request = 0, motorRequest = 0, starts = 0;
  motionCommandTypes command = ECMC_CMD_NOCMD;
  ecmcAxisDataStatus status;
  Monitor monitor;
  GETTER
  unsigned getMotionCommandRequestCounter() { return request; }
  unsigned getMotionCommandMotorRecordRequestCounter() { return motorRequest; }
  int getTrajDataSourceType() { return source; }
  int getErrorID() { return error; }
  bool getExecute() { return execute; }
  bool getLocalBusy() { return local; }
  bool getTrajBusy() { return traj; }
  bool getBusy() { return local || getMotionStartPending() ||
                         (command == ECMC_CMD_HOMING && traj); }
  motionCommandTypes getCommand() { return command; }
  ecmcAxisDataStatus *getAxisStatusDataPtr() { return &status; }
  Monitor *getMon() { return &monitor; }
  bool getEnable() { return manualPower; }
  bool getEnabled() { return manualPower; }
  int setEnable(bool val) { manualPower = val; if (!val) setExecute(false); return 0; }
  int setReset(bool) { return 0; }
  int getAxisHomed(bool *value) { *value = homed; return 0; }
  int getPosAct(double *value) { *value = 0; return 0; }
  int getVelAct(double *value) { *value = 0; return 0; }
  int setExecute(bool val) {
    execute = val;
    if (!val) autoEnableRequest_ = motionStartPending_ = local = traj = false;
    return 0;
  }
  void start() {
    autoEnableRequest_ = motionStartPending_ = false;
    execute = traj = true;
    // The trajectory starts before statusWord.localBusy is published.
    local = command == ECMC_CMD_HOMING;
    status.statusWord_.attarget = false;
    ++starts;
  }
  int issue(motionCommandTypes cmd) {
    ++request;
    if (execute && local && command == cmd) return 0; // live update
    command = cmd;
    if (deferred) {
      autoEnableRequest_ = !manualPower || encoderWake;
      motionStartPending_ = manualPower || encoderWake;
    } else start();
    return 0;
  }
  int moveAbsolutePosition(double,double,double,double) { return issue(ECMC_CMD_MOVEABS); }
  int moveRelativePosition(double,double,double,double) { return issue(ECMC_CMD_MOVEREL); }
  int moveVelocity(double,double,double) { return issue(ECMC_CMD_MOVEVEL); }
  int moveHome(int,double,double,double,double,double) { return issue(ECMC_CMD_HOMING); }
};
'''.replace("GETTER", getter)

test = r'''
#include "ecmcMcRuntime.h"
#include "ecmcAxisBase.h"
#include <cassert>
#include <iostream>
#include <type_traits>

ecmcAxisBase *axes[8] = {};
ecmcMcAxisRef ref{0};

int run(ecmcMcMoveAbsolute &fb, bool execute=true) {
  return fb.run(ref, execute, 2,1,1,1);
}
int run(ecmcMcMoveRelative &fb, bool execute=true) {
  return fb.run(ref, execute, 2,1,1,1);
}
int run(ecmcMcMoveVelocity &fb, bool execute=true) {
  return fb.run(ref, execute, 1,1,1);
}
int run(ecmcMcHome &fb, bool execute=true) {
  return fb.run(ref, execute, 1,0,1,1,1,1);
}

template<class FB> void check(bool velocity=false) {
  // Direct, auto-enable, master/slave permission, encoder wake-up.
  for (int mode : {1, 2, 3, 0}) {
    ecmcAxisBase a;
    axes[0] = &a;
    a.deferred = mode != 0;
    a.manualPower = mode == 0 || mode >= 2;
    a.encoderWake = mode == 3;
    FB fb;
    assert(run(fb)==0);
    assert(fb.Busy && !fb.Done && !fb.CommandAborted && !fb.Error);
    if (mode) {
      for (int i=0; i<250; ++i) {
        assert(run(fb)==0 && fb.Busy && !fb.Active && !fb.Done &&
               !fb.CommandAborted && !fb.Error && a.request==1 && a.starts==0);
        if constexpr (std::is_same_v<FB, ecmcMcMoveVelocity>) assert(!fb.InVelocity);
      }
      a.start();
      assert(run(fb)==0 && fb.Busy && fb.Active && !fb.Done && !fb.CommandAborted);
      assert(a.request==1 && a.starts==1);
    }
    a.local = true;
    assert(run(fb)==0 && fb.Busy && fb.Active && !fb.Done);
    a.traj = a.local = false;
    a.status.statusWord_.attarget = true;
    if (velocity) {
      a.setExecute(false);
      assert(run(fb)==0 && fb.CommandAborted && !fb.Done);
    } else {
      assert(run(fb)==0 && fb.Done && !fb.CommandAborted && !fb.Busy);
    }
    assert(run(fb, false)==0);
    a.deferred = false;
    assert(run(fb)==0 && fb.Busy && !fb.CommandAborted);
  }
  // STOP, disable, same-command replacement, motor-record replacement,
  // source change, and a real axis error during the pending window.
  for (int how=0; how<6; ++how) {
    ecmcAxisBase a;
    axes[0] = &a;
    a.deferred = true;
    FB fb;
    assert(run(fb)==0 && fb.Busy && !fb.Done);
    if (how==0) a.setExecute(false);
    if (how==1) a.setEnable(false);
    if (how==2) a.issue(a.command);
    if (how==3) ++a.motorRequest;
    if (how==4) a.source = ECMC_DATA_SOURCE_EXTERNAL;
    if (how==5) a.error = 42;
    run(fb);
    assert(!fb.Busy && !fb.Done && !fb.Active);
    assert(how==5 ? fb.Error && fb.ErrorID==42 : fb.CommandAborted);
    assert(a.starts==0);
    unsigned request = a.request;
    run(fb);
    assert(a.request==request && !fb.Done);
  }
}
int main() {
  check<ecmcMcMoveAbsolute>();
  check<ecmcMcMoveRelative>();
  check<ecmcMcMoveVelocity>(true);
  check<ecmcMcHome>();
  std::cout << "MC runtime: direct/deferred starts, no reissue, cancellation and errors passed.\n";
}
'''

with tempfile.TemporaryDirectory(prefix="ecmc-mc-pending-") as directory:
    temp = Path(directory)
    (temp / "ecmcAxisBase.h").write_text(axis)
    (temp / "ecmcAxisData.h").write_text('#include "ecmcAxisBase.h"\n')
    (temp / "ecmcErrorsList.h").write_text(
        "#define ERROR_MAIN_AXIS_INDEX_OUT_OF_RANGE 1\n"
        "#define ERROR_MAIN_AXIS_OBJECT_NULL 2\n")
    (temp / "ecmcGlobalsExtern.h").write_text(
        '#include "ecmcAxisBase.h"\n#define ECMC_MAX_AXES 8\nextern ecmcAxisBase *axes[8];\n')
    # Copy intact production source so quote includes resolve to fixture headers.
    (temp / "ecmcMcRuntime.cpp").write_text((motion / "ecmcMcRuntime.cpp").read_text())
    (temp / "test.cpp").write_text(test)
    executable = temp / "check"
    subprocess.run([os.environ.get("CXX", "c++"), "-std=c++17", "-O0", "-UNDEBUG",
                    "-fsanitize=address,undefined", "-fno-sanitize-recover=all",
                    "-I" + str(motion), str(temp / "ecmcMcRuntime.cpp"),
                    str(temp / "test.cpp"), "-o", str(executable)], check=True)
    subprocess.run([str(executable)], check=True)
