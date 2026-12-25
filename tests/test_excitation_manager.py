#!/usr/bin/env python3
"""Production manager with fake hardware, plus real-header integration checks."""
from pathlib import Path
import os, subprocess, tempfile
root=Path(__file__).resolve().parents[1]; sup=root/'devEcmcSup'
axis=(sup/'motion/ecmcAxisBase.cpp').read_text()
def method(sig):
    a=axis.index(sig); return axis[a:axis.index('\n}',a)+2]
args=['-I'+str(p) for p in [root/'tools/plc-test/offline']+[sup/n for n in ('motion','main','com','misc','ethercat')]]
cc=[os.environ.get('CXX','c++'),'-std=c++17']
with tempfile.TemporaryDirectory() as d:
    tmp=Path(d)
    code='#include "ecmcAxisBase.h"\n#include "ecmcExcitationManager.h"\n'
    for sig in ('ecmcBackendStatus ecmcAxisBase::writeExcCommand(', 'void ecmcAxisBase::checkExcProtection()', 'void ecmcAxisBase::refreshExcStatus()', 'bool ecmcAxisBase::positionExcitationActive()', 'bool ecmcAxisBase::startPositionExcitation(', 'void ecmcAxisBase::abortPositionExcitation()', 'bool ecmcAxisBase::checkExcOutputProtection()', 'bool ecmcAxisBase::checkExcStepOutput('):
        code+=method(sig)+'\n'
    (tmp/'integration.cpp').write_text(code)
    subprocess.run(cc+args+['-fsyntax-only',str(tmp/'integration.cpp'),str(sup/'motion/ecmcExcitationManager.cpp'),str(sup/'motion/ecmcAxisReal.cpp')],check=True)
    fake=r'''
#include "ecmcExcitationManager.h"
#include <cassert>
const int ERROR_AXIS_ASYN_PORT_OBJ_NULL=1, ERROR_MAIN_ASYN_CREATE_PARAM_FAIL=2, ERROR_AXIS_BLOCKED=3;
const int ECMC_S_CURVE=1;
struct Trajectory {
  bool stopping=false;
  double pos=0, vel=0, acc=0;
  bool positionExcitationActive() { return excitation_ && (excitation_->active() || stopping); }
  double getCurrentPosSet() { return pos; }
  double getNextVel() { return vel; }
  double getCurrentAcc() { return acc; }
  double getDec() { return 10; }
  double getEmergDec() { return 20; }
  double getJerk() { return 100; }
  double getSampleTime() { return .001; }
  void stopPositionExcitation() { excitation_->abort(); stopping=true; }
  ecmcPositionExcitation *excitation_ = nullptr;
  void setEnable(bool) {}
};
class ecmcAxisBase {
public:
  ecmcExcitationManager *excManager_=nullptr;
  bool excEligible_=true, autoEnableRequest_=false, busy=false, blocked=false;
  Trajectory trajectory, *traj_=&trajectory;
  int state=0, commands=0, currentTrajType_=0;
  bool feedback=true;
  struct { struct { double currentPositionActual=0, currentPositionSetpoint=0, currentVelocityActual=0; } status_, statusOld_;
    struct { double softLimitBwd=-1,softLimitFwd=1; } control_; } data_;
  bool encoderPowerFeedbackReady() { return feedback; }
  void checkExcProtection();
  bool checkExcOutputProtection();
  bool checkExcStepOutput(double output);
  bool excitationTrajectoryActive() const;
  bool excitationReferenceStep() const;
  void abortPositionExcitation();
  int reason() { return excManager_->excAbortReason_; }
  void prepareProtection() {
    traj_->excitation_->abort();
    excManager_->excMinPos_=-1; excManager_->excMaxPos_=1;
    excManager_->excitationMaxFollowingError_=.1;
    excManager_->excWaveformMode_=0; excManager_->excMaxVel_=20; excManager_->excMaxAcc_=200;
    excManager_->excAbortReason_=0;
    traj_->stopping=false; traj_->pos=traj_->vel=traj_->acc=0;
    data_.status_.currentPositionActual=0; data_.status_.currentPositionSetpoint=0;
    data_.status_.currentVelocityActual=data_.statusOld_.currentVelocityActual=0; feedback=true;
    autoEnableRequest_=false; busy=true; state=2;
    assert(traj_->excitation_->configure(1000,5,.001,2,.001,1,20,.2));
    assert(traj_->excitation_->start());
  }
  void prepareStep() {
    prepareProtection();
    traj_->excitation_->abort();
    excManager_->excWaveformMode_=3;
    assert(traj_->excitation_->configureStep(1000,.05,1,.05,20,200));
    assert(traj_->excitation_->start());
    data_.status_.currentPositionSetpoint=.05;
  }
  bool getBusy() { return busy; }
  bool getTrajBusy() { return busy; }
  bool getBlocked() { return blocked; }
  void *getDrv() { return this; }
  void *getCntrl() { return this; }
  bool positionExcitationActive() { return state==7 || busy; }
  void setEnable(bool) { busy=false; autoEnableRequest_=false; state=6; }
  void refreshExcStatus() { excManager_->excState_=state; }
  asynStatus writeExcCommand(unsigned index, void *, size_t, asynParamType) {
    if (index==2) return asynSuccess;
    if (index==1) { state=5; busy=true; autoEnableRequest_=false; return asynSuccess; }
    if (!excManager_->acquire()) return asynError;
    ++commands; state=7; autoEnableRequest_=true; excManager_->excState_=7;
    return asynSuccess;
  }
};
ecmcAxisBase *axes[ECMC_MAX_AXES] = {};
ecmcAsynPortDriver port, *asynPort=&port;
app_mode_type appModeStat=ECMC_MODE_CONFIG;
'''
    header=(sup/'motion/ecmcAxisBase.h').read_text()
    start=header.index('  bool excitationTrajectoryActive() const {')
    guard=header[start:header.index('\n  }',start)+4]
    fake += guard.replace('bool excitationTrajectoryActive()', 'bool ecmcAxisBase::excitationTrajectoryActive()')+'\n'
    start=header.index('  bool excitationReferenceStep() const {')
    step_guard=header[start:header.index('\n  }',start)+4]
    fake += step_guard.replace('bool excitationReferenceStep()', 'bool ecmcAxisBase::excitationReferenceStep()')+'\n'
    fake += method('bool ecmcAxisBase::checkExcOutputProtection()')+'\n'
    fake += method('bool ecmcAxisBase::checkExcStepOutput(')+'\n'
    fake += method('void ecmcAxisBase::checkExcProtection()')+'\n'+method('void ecmcAxisBase::abortPositionExcitation()')+'\n'
    code=(sup/'motion/ecmcExcitationManager.cpp').read_text().replace('#include "ecmcAxisBase.h"','')
    test=r'''
asynStatus write(const char *name, int32_t value) {
  auto *p=port.find(name); assert(p && p->handler);
  return p->handler(&value,sizeof(value),asynParamInt32,p->context);
}
int main() {
  ecmcAxisBase a,b; axes[1]=&a; axes[2]=&b;
  ecmcExcitation.cycle(); assert(port.parameterCount()==0);
  assert(ecmcExcitation.enable(1)==0);
  auto count=port.parameterCount(); assert(count==29);
  assert(ecmcExcitation.enable(1)==0 && port.parameterCount()==count);
  assert(write("mcu.exc.axis",0)==asynError);
  assert(write("mcu.exc.axis",3)==asynError);
  for (int repeat=0;repeat<4;++repeat) {
    int id=repeat%2+1; auto &axis=*axes[id];
    assert(write("mcu.exc.axis",id)==asynSuccess);
    assert(axes[3-id]->excManager_==nullptr);
    assert(write("mcu.exc.execute",3-id)==asynError);
    assert(write("mcu.exc.execute",id)==asynSuccess);
    assert(!axis.excitationTrajectoryActive()); // auto-enable alone is not output excitation
    assert(write("mcu.exc.axis",3-id)==asynError);
    assert(write("mcu.exc.execute",id)==asynError);
    double value=1; auto *amp=port.find("mcu.exc.amp");
    assert(amp->handler(&value,sizeof(value),asynParamFloat64,amp->context)==asynError);
    axis.state=6; ecmcExcitation.cycle();
    assert(write("mcu.exc.axis",3-id)==asynError);
    axis.autoEnableRequest_=false; axis.busy=true; ecmcExcitation.cycle();
    assert(write("mcu.exc.axis",3-id)==asynError);
    axis.busy=false; ecmcExcitation.cycle();
    assert(write("mcu.exc.execute",id)==asynSuccess);
    axis.autoEnableRequest_=false; axis.busy=true; axis.state=2; ecmcExcitation.cycle();
    assert(write("mcu.exc.stop",3-id)==asynError);
    assert(write("mcu.exc.stop",id)==asynSuccess); ecmcExcitation.cycle();
    assert(write("mcu.exc.axis",3-id)==asynError);
    axis.busy=false; axis.state=6; ecmcExcitation.cycle();
    assert(write("mcu.exc.execute",id)==asynSuccess);
    axis.autoEnableRequest_=false; axis.busy=false; axis.state=4; ecmcExcitation.cycle();
  }
  assert(write("mcu.exc.axis",1)==asynSuccess);
  a.prepareProtection();
  assert(!a.excitationReferenceStep());
  a.traj_->excitation_->abort();
  assert(a.traj_->excitation_->configureStep(1000,.0001,1,.001,1,200));
  assert(a.traj_->excitation_->start());
  assert(a.excitationReferenceStep());
  a.abortPositionExcitation();
  assert(a.excitationReferenceStep()); // suppress feed-forward through controlled stop
  a.traj_->stopping=false;
  assert(!a.excitationReferenceStep());
  for (int fault=0;fault<6;++fault) {
    a.prepareStep();
    if(fault==1) a.data_.status_.currentVelocityActual=a.data_.statusOld_.currentVelocityActual=21;
    if(fault==2) a.data_.status_.currentVelocityActual=.3;
    if(fault==3) a.data_.status_.currentVelocityActual=std::nan("");
    if(fault==4) a.data_.status_.currentPositionActual=a.data_.status_.currentPositionSetpoint=.99;
    if(fault==5) a.data_.status_.currentPositionSetpoint=.2;
    assert(a.checkExcOutputProtection()==(fault==0));
    const int reasons[]={0,25,26,3,5,4};
    assert(a.reason()==reasons[fault]);
  }
  a.prepareStep();
  assert(a.checkExcStepOutput(19));
  assert(!a.checkExcStepOutput(21));
  assert(a.reason()==25 && !a.busy);
  for (int fault=0;fault<4;++fault) {
    a.prepareProtection();
    if (fault==0) a.feedback=false;
    if (fault==1) a.data_.status_.currentPositionActual=2;
    if (fault==2) a.data_.status_.currentPositionActual=.2;
    if (fault==3) { a.traj_->pos=.95; a.data_.status_.currentPositionActual=.95; a.traj_->vel=2; }
    a.checkExcProtection();
    assert(a.reason()==(fault==0?3:fault==1?2:fault==2?4:5));
    assert(a.traj_->stopping);
    assert(!a.traj_->excitation_->active());
    assert((fault<2) == !a.busy);
  }
  // The post-sequencer check must still reject the final sample, even
  // after the trajectory has cleared active/busy during this cycle.
  for (int fault=0; fault<4; ++fault) {
    a.prepareProtection();
    a.traj_->excitation_->abort(); a.busy=false; a.traj_->stopping=false;
    a.data_.status_.currentPositionSetpoint=0;
    if (fault==1) a.feedback=false;
    if (fault==2) a.data_.status_.currentPositionActual=1.01;
    if (fault==3) a.data_.status_.currentPositionSetpoint=-1.01;
    assert(!a.excitationTrajectoryActive());
    assert(a.checkExcOutputProtection()==(fault==0));
    assert(a.reason()==(fault==0?0:fault==1?3:2));
  }
  a.busy=false; a.state=6; a.traj_->stopping=false;
  ecmcExcitation.cycle();
  // Shutdown while an auto-enable request owns the shared generator.
  assert(write("mcu.exc.axis",1)==asynSuccess);
  assert(write("mcu.exc.execute",1)==asynSuccess);
  ecmcExcitation.shutdown();
  assert(!a.autoEnableRequest_ && !a.busy);
  assert(write("mcu.exc.axis",2)==asynSuccess);
  // Destroy/detach the selected axis and reject stale commands.
  ecmcExcitation.detach(&b);
  axes[2]=nullptr;
  assert(write("mcu.exc.execute",2)==asynError);
  assert(write("mcu.exc.stop",2)==asynError);
  assert(write("mcu.exc.axis",2)==asynError);
  assert(write("mcu.exc.axis",1)==asynSuccess);
  assert(write("mcu.exc.execute",1)==asynSuccess);
  ecmcExcitation.shutdown();
  ecmcExcitation.shutdown(); // idempotent
  assert(ecmcExcitation.enable(0)==0);
}
'''
    (tmp/'test.cpp').write_text(fake+code+test)
    subprocess.run(cc+args+['-fsanitize=address,undefined','-fno-sanitize-recover=all',str(tmp/'test.cpp'),'-o',str(tmp/'test')],check=True)
    subprocess.run([str(tmp/'test')],check=True)
print('Central ownership, guarded commands, stopping and integration checks passed.')
