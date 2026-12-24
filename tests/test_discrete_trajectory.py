#!/usr/bin/env python3
"""Production trapezoidal trajectory numerical regression."""
from pathlib import Path
import os
import subprocess
import tempfile
repo = Path(__file__).resolve().parents[1]
sup = repo / 'devEcmcSup'
program = r'''
#include "ecmcTrajectoryTrapetz.h"
#include "ecmcExcitationOwnership.h"
#include <cassert>
#include <cmath>
#include <algorithm>
#include <iostream>
class ecmcExcitationManager {
public:
  static void attach(ecmcTrajectoryBase &t, ecmcPositionExcitation &g) { t.excitation_ = &g; }
  static void detach(ecmcTrajectoryBase &t) { t.excitation_ = nullptr; }
  static bool start(ecmcTrajectoryBase &t) {
    return t.startPositionExcitation(5,.01,1,.1,10,100,.1,false,false,0,5);
  }
  static bool active(const ecmcTrajectoryBase &t) { return t.positionExcitationActive(); }
};
int main() {
  for(double dt : {.001,.0005}) {
    ecmcAxisData d;
    ecmcPositionExcitation g;
    ecmcTrajectoryTrapetz t(d,dt);
    d.status_.statusWord_.enable=d.status_.statusWord_.enabled=true;
    d.status_.statusWord_.homed=true;
    d.status_.statusWord_.trajsource=ECMC_DATA_SOURCE_INTERNAL;
    d.status_.statusWord_.encsource=ECMC_DATA_SOURCE_INTERNAL;
    d.control_.controlWord_.enableSoftLimitFwd=true;
    d.control_.controlWord_.enableSoftLimitBwd=true;
    d.control_.softLimitFwd=10; d.control_.softLimitBwd=-10;
    t.setAcc(100); t.setDec(100); t.setEmergDec(200);
    t.setCurrentPosSet(0); t.setStartPos(0); t.setEnable(true);
    auto start=[&]() { return ecmcExcitationManager::start(t); };
    assert(!start());
    ecmcExcitationManager::attach(t,g);
    for(int repeat=0;repeat<3;++repeat) {
      assert(start());
      assert(ecmcExcitationManager::active(t));
      for(int j=0;j<100;++j) assert(std::isfinite(t.getNextPosSet()));
      const double stopped=t.getCurrentPosSet();
      t.setEnable(false);
      assert(!ecmcExcitationManager::active(t) && !g.active() && !t.getBusy());
      for(int j=0;j<10;++j) assert(t.getNextPosSet()==stopped);
      t.setStartPos(stopped); t.setEnable(true);
      for(int j=0;j<10;++j) assert(t.getNextPosSet()==stopped);
      assert(!ecmcExcitationManager::active(t));
    }
    ecmcExcitationManager::detach(t);
    assert(!start());
  }
  // Central ownership must survive rejected releases and allow clean reuse.
  {
    ecmcExcitationOwnership owner;
    assert(!owner.acquire());
    for(int repeat=0;repeat<100;++repeat) {
      assert(owner.select(1));
      assert(owner.acquire());
      assert(!owner.select(2));
      assert(!owner.clearSelection());
      assert(!owner.release(2,true));
      assert(!owner.release(1,false));
      assert(owner.active() && owner.ownerAxis()==1);
      assert(owner.release(1,true));
      assert(owner.clearSelection());
      assert(owner.selectedAxis()==-1 && !owner.active());
      assert(!owner.acquire());
      assert(owner.select(2) && owner.acquire());
      assert(owner.release(2,true));
      assert(owner.clearSelection());
    }
  }
  for(double dt : {.01,.001,.0005,.0001}) {
    for(double scale : {1e-9,1e-6,1e-3,1.,1000.}) {
      for(double sign : {-1.,1.}) {
        ecmcAxisData d;
        ecmcTrajectoryTrapetz t(d,dt);
        d.status_.statusWord_.enable=d.status_.statusWord_.enabled=true;
        d.status_.statusWord_.trajsource=ECMC_DATA_SOURCE_INTERNAL;
        t.setEnable(true);
        t.setAcc(scale); t.setDec(scale*.7); t.setEmergDec(scale*2);
        t.setCurrentPosSet(0);
        t.setMotionMode(ECMC_MOVE_MODE_VEL);
        const double v=sign*scale*dt*1.5;
        t.setTargetVel(v);
        t.setExecute(true);
        for(int i=0;i<20;++i) {
          assert(std::isfinite(t.getNextPosSet()));
          assert(std::abs(t.getNextVel())<=std::abs(v)*(1+1e-12));
        }
        assert(std::abs(t.getNextVel()-v)<=std::abs(v)*1e-12);
        t.setTargetVel(0);
        for(int i=0;i<20;++i) t.getNextPosSet();
        assert(t.getNextVel()==0);
        for(double ratio : {.01,.5,1.,1.5,10.,100.}) {
          t.setExecute(false);
          t.setCurrentPosSet(0);
          t.setMotionMode(ECMC_MOVE_MODE_POS);
          const double target=sign*scale*dt*dt*ratio;
          t.setTargetVel(std::abs(v));
          t.setTargetPos(target);
          t.setExecute(true);
          double prev=0;
          for(int i=0;i<1000;++i) {
            double p=t.getNextPosSet();
            assert(std::isfinite(p));
            assert(sign*(p-prev)>=-std::abs(target)*1e-12);
            assert(sign*(p-target)<=std::abs(target)*1e-12);
            prev=p;
            if(!t.getBusy()) break;
          }
          assert(!t.getBusy());
          assert(std::abs(prev-target)<=std::abs(target)*1e-12);
        }
      }
    }
  }
  // Signed acceleration must match the velocity derivative in both directions.
  for(double dt : {.001,.0005}) for(double sign : {-1.,1.})
    for(bool emergency : {false,true}) {
      ecmcAxisData d;
      ecmcTrajectoryTrapetz t(d,dt);
      d.status_.statusWord_.enable=d.status_.statusWord_.enabled=true;
      d.status_.statusWord_.trajsource=ECMC_DATA_SOURCE_INTERNAL;
      t.setEnable(true); t.setAcc(2); t.setDec(1); t.setEmergDec(4);
      t.setCurrentPosSet(0); t.setStartPos(0);
      t.setMotionMode(ECMC_MOVE_MODE_VEL);
      t.setTargetVel(sign*.05); assert(t.setExecute(true)==0);
      auto cycle = [&]() {
        const double prev=t.getNextVel();
        t.getNextPosSet();
        assert(std::abs(t.getCurrentAcc()-(t.getNextVel()-prev)/dt)<1e-10);
      };
      for(int j=0;j<100;++j) cycle();
      t.setTargetVel(-sign*.05);
      for(int j=0;j<200;++j) cycle();
      d.interlocks_.currStopMode=emergency?ECMC_STOP_MODE_EMERGENCY:ECMC_STOP_MODE_NORMAL;
      d.status_.statusWord_.trajsource=ECMC_DATA_SOURCE_EXTERNAL;
      for(int j=0;j<200 && t.getBusy();++j) cycle();
      assert(!t.getBusy() && t.getNextVel()==0);
    }
  // Retarget a moving axis, including targets inside its braking envelope.
  for(double dt : {.001,.0005}) {
    for(double sign : {-1.,1.}) {
      for(double target : {-.02,0.,.00001,.02,.2}) {
        ecmcAxisData d;
        ecmcTrajectoryTrapetz t(d,dt);
        d.status_.statusWord_.enable=d.status_.statusWord_.enabled=true;
        d.status_.statusWord_.trajsource=ECMC_DATA_SOURCE_INTERNAL;
        t.setEnable(true); t.setAcc(2); t.setDec(1); t.setEmergDec(4);
        t.setCurrentPosSet(0); t.setStartPos(0);
        t.setMotionMode(ECMC_MOVE_MODE_POS);
        t.setTargetVel(.1); t.setTargetPos(sign);
        assert(t.setExecute(true)==0);
        for(int i=0;i<200;++i) t.getNextPosSet();
        const double destination=sign*target;
        t.setTargetPos(destination);
        double prev=t.getNextVel(), p=0;
        for(int i=0;i<20000;++i) {
          p=t.getNextPosSet();
          double v=t.getNextVel();
          assert(std::isfinite(p) && std::isfinite(v));
          assert(std::abs(v)<=.1+1e-12);
          assert(std::abs(v-prev)<=2*dt+1e-12);
          if(v*prev>=0 && std::abs(v)<std::abs(prev))
            assert(std::abs(v-prev)<=dt+1e-12);
          prev=v;
          if(!t.getBusy()) break;
        }
        assert(!t.getBusy());
        assert(std::abs(p-destination)<1e-12);
        assert(t.getNextVel()==0);
      }
    }
  }
  // Exercise normal and emergency interlock stops at every sampled phase.
  for(double dt : {.001,.0005}) {
    for(double sign : {-1.,1.}) {
      for(bool emergency : {false,true}) {
        for(double distance : {.0001,.01}) {
          for(int stopCycle=0;stopCycle<250;++stopCycle) {
            ecmcAxisData d;
            ecmcTrajectoryTrapetz t(d,dt);
            d.status_.statusWord_.enable=d.status_.statusWord_.enabled=true;
            d.status_.statusWord_.trajsource=ECMC_DATA_SOURCE_INTERNAL;
            t.setEnable(true); t.setAcc(2); t.setDec(1); t.setEmergDec(4);
            t.setCurrentPosSet(0); t.setStartPos(0);
            t.setMotionMode(ECMC_MOVE_MODE_POS);
            t.setTargetVel(.05); t.setTargetPos(sign*distance);
            assert(t.setExecute(true)==0);
            double p=0;
            for(int i=0;i<=stopCycle && t.getBusy();++i) p=t.getNextPosSet();
            if(!t.getBusy()) continue;
            const double origin=p;
            double speed=std::abs(t.getNextVel());
            const double dec=emergency?4.:1.;
            double expected=0;
            for(double v=speed;v>0;) {
              v=std::max(0.,v-dec*dt);
              expected+=v*dt;
            }
            d.interlocks_.currStopMode=emergency?ECMC_STOP_MODE_EMERGENCY:ECMC_STOP_MODE_NORMAL;
            d.status_.statusWord_.trajsource=ECMC_DATA_SOURCE_EXTERNAL;
            for(int i=0;i<1000 && t.getBusy();++i) {
              double next=t.getNextPosSet();
              assert(std::isfinite(next));
              assert(sign*(next-p)>=-1e-14);
              double v=std::abs(t.getNextVel());
              assert(std::abs(v-std::max(0.,speed-dec*dt))<1e-12);
              speed=v; p=next;
            }
            assert(!t.getBusy() && t.getNextVel()==0);
            assert(std::abs(sign*(p-origin)-expected)<1e-12);
            for(int i=0;i<10;++i) assert(t.getNextPosSet()==p);
          }
        }
      }
    }
  }
  // Explicit Execute=false, repeated STOP and restart at very low speed.
  for(double dt : {.001,.0005}) {
    for(double scale : {1e-9,1e-6,1.,100.}) {
      for(double sign : {-1.,1.}) {
        for(int cycle : {0,1,2,5,20,100}) {
          ecmcAxisData d;
          ecmcTrajectoryTrapetz t(d,dt);
          d.status_.statusWord_.enable=d.status_.statusWord_.enabled=true;
          d.status_.statusWord_.trajsource=ECMC_DATA_SOURCE_INTERNAL;
          t.setEnable(true); t.setAcc(scale); t.setDec(scale*.7);
          t.setEmergDec(scale*2); t.setCurrentPosSet(0); t.setStartPos(0);
          t.setMotionMode(ECMC_MOVE_MODE_VEL);
          t.setTargetVel(sign*scale*dt*5.5);
          assert(t.setExecute(true)==0);
          double p=0;
          for(int j=0;j<=cycle;++j) p=t.getNextPosSet();
          double v=std::abs(t.getNextVel());
          const double origin=p;
          double expected=0;
          for(double u=v;u>0;) {
            u=std::max(0.,u-scale*.7*dt); expected+=u*dt;
          }
          assert(t.setExecute(false)==0);
          for(int j=0;j<100 && t.getBusy();++j) {
            assert(t.setExecute(false)==0);
            double next=t.getNextPosSet();
            assert(sign*(next-p)>=-scale*dt*dt*1e-10);
            p=next;
          }
          assert(!t.getBusy() && t.getNextVel()==0);
          assert(std::abs(sign*(p-origin)-expected)<=scale*dt*dt*1e-9);
          for(int j=0;j<10;++j) assert(t.getNextPosSet()==p);
          t.setStartPos(p);
          t.setTargetVel(-sign*scale*dt*5.5);
          assert(t.setExecute(true)==0);
          for(int j=0;j<20;++j) t.getNextPosSet();
          assert(std::abs(t.getNextVel()+sign*scale*dt*5.5)<=scale*dt*1e-10);
        }
      }
    }
  }
  // Directional hardware-limit interlocks must stop motion into the limit
  // and permit a subsequent move away from it.
  for(double dt : {.001,.0005}) {
    for(double sign : {-1.,1.}) {
      ecmcAxisData d;
      ecmcTrajectoryTrapetz t(d,dt);
      d.status_.statusWord_.enable=d.status_.statusWord_.enabled=true;
      d.status_.statusWord_.trajsource=ECMC_DATA_SOURCE_INTERNAL;
      t.setEnable(true); t.setAcc(2); t.setDec(1); t.setEmergDec(4);
      t.setCurrentPosSet(0); t.setStartPos(0);
      t.setMotionMode(ECMC_MOVE_MODE_VEL);
      t.setTargetVel(sign*.05); assert(t.setExecute(true)==0);
      double p=0;
      for(int j=0;j<100;++j) p=t.getNextPosSet();
      if(sign>0) d.interlocks_.fwdLimitInterlock=true;
      else d.interlocks_.bwdLimitInterlock=true;
      d.refreshInterlocks();
      double v=std::abs(t.getNextVel());
      for(int j=0;j<1000 && t.getBusy();++j) {
        double next=t.getNextPosSet();
        assert(sign*(next-p)>=-1e-14);
        v=std::max(0.,v-dt);
        assert(std::abs(std::abs(t.getNextVel())-v)<1e-12);
        p=next;
      }
      assert(!t.getBusy() && t.getNextVel()==0);
      t.setExecute(false); t.setStartPos(p);
      t.setTargetVel(-sign*.05); assert(t.setExecute(true)==0);
      for(int j=0;j<100;++j) t.getNextPosSet();
      assert(std::abs(t.getNextVel()+sign*.05)<1e-12);
    }
  }
  // Position moves crossing the modulo boundary in both directions.
  for(double dt : {.001,.0005}) {
    for(double sign : {-1.,1.}) {
      ecmcAxisData d;
      ecmcTrajectoryTrapetz t(d,dt);
      d.status_.statusWord_.enable=d.status_.statusWord_.enabled=true;
      d.status_.statusWord_.trajsource=ECMC_DATA_SOURCE_INTERNAL;
      d.control_.moduloRange=360;
      d.control_.moduloType=sign>0?ECMC_MOD_MOTION_FWD:ECMC_MOD_MOTION_BWD;
      const double start=sign>0?359.9:.1, target=sign>0?.1:359.9;
      t.setEnable(true); t.setAcc(10); t.setDec(5); t.setEmergDec(20);
      t.setCurrentPosSet(start); t.setStartPos(start);
      t.setMotionMode(ECMC_MOVE_MODE_POS);
      t.setTargetVel(1); t.setTargetPos(target);
      assert(t.setExecute(true)==0);
      double p=start, travel=0;
      for(int j=0;j<10000 && t.getBusy();++j) {
        double next=t.getNextPosSet();
        double delta=std::remainder(next-p,360.);
        assert(sign*delta>=-1e-12);
        assert(std::abs(t.getNextVel()-delta/dt)<1e-8);
        assert(std::abs(t.getNextVel())<=1+1e-12);
        travel+=delta; p=next;
      }
      assert(!t.getBusy() && t.getNextVel()==0);
      assert(std::abs(p-target)<1e-10);
      assert(std::abs(travel-sign*.2)<1e-10);
    }
  }
  // Stop-ramp velocity must not depend on absolute coordinate magnitude.
  for(double dt : {.001,.0005}) for(double origin : {-1e6,1e6})
    for(double sign : {-1.,1.}) {
      ecmcAxisData d;
      ecmcTrajectoryTrapetz t(d,dt);
      d.status_.statusWord_.enable=d.status_.statusWord_.enabled=true;
      d.status_.statusWord_.trajsource=ECMC_DATA_SOURCE_INTERNAL;
      t.setEnable(true); t.setAcc(1e-4); t.setDec(1e-4); t.setEmergDec(4e-4);
      t.setCurrentPosSet(origin); t.setStartPos(origin);
      t.setMotionMode(ECMC_MOVE_MODE_VEL);
      t.setTargetVel(sign*1e-5); assert(t.setExecute(true)==0);
      for(int j=0;j<500;++j) t.getNextPosSet();
      assert(std::abs(t.getNextVel()-sign*1e-5)<1e-15);
      double v=std::abs(t.getNextVel());
      assert(t.setExecute(false)==0);
      for(int j=0;j<1000 && t.getBusy();++j) {
        t.getNextPosSet();
        v=std::max(0.,v-1e-4*dt);
        assert(std::abs(t.getNextVel()-sign*v)<1e-15);
      }
      assert(!t.getBusy() && t.getNextVel()==0);
    }
  // Bouncing directional limits: exercise the real interlock aggregation.
  for(double dt : {.001,.0005}) for(double sign : {-1.,1.})
    for(bool positionMode : {false,true})
      for(int bounce : {1,2,5,10,20}) for(int phase : {1,10,50,100,200,400}) {
        ecmcAxisData d;
        ecmcTrajectoryTrapetz t(d,dt);
        d.status_.statusWord_.enable=d.status_.statusWord_.enabled=true;
        d.status_.statusWord_.trajsource=ECMC_DATA_SOURCE_INTERNAL;
        t.setEnable(true); t.setAcc(2); t.setDec(1); t.setEmergDec(4);
        t.setCurrentPosSet(0); t.setStartPos(0);
        t.setMotionMode(positionMode?ECMC_MOVE_MODE_POS:ECMC_MOVE_MODE_VEL);
        t.setTargetVel(positionMode?.05:sign*.05);
        if(positionMode) t.setTargetPos(sign*.1);
        assert(t.setExecute(true)==0);
        double p=0;
        for(int j=0;j<phase;++j) p=t.getNextPosSet();
        auto setLimit=[&](bool active) {
          if(sign>0) d.interlocks_.fwdLimitInterlock=active;
          else d.interlocks_.bwdLimitInterlock=active;
          d.refreshInterlocks();
        };
        for(int j=0;j<8*bounce;++j) {
          const bool active=(j/bounce)%2==0;
          setLimit(active);
          const double before=std::abs(t.getNextVel());
          const double next=t.getNextPosSet();
          const double after=std::abs(t.getNextVel());
          assert(std::isfinite(next) && std::isfinite(after));
          assert(after<=.05+1e-12);
          if(active) assert(after<=std::max(0.,before-dt)+1e-12);
          p=next;
        }
        // Hold the limit until standstill, then command a retreat.
        setLimit(true);
        for(int j=0;j<1000 && t.getBusy();++j) p=t.getNextPosSet();
        assert(!t.getBusy() && t.getNextVel()==0);
        for(int j=0;j<10;++j) assert(t.getNextPosSet()==p);
        t.setExecute(false); t.setStartPos(p);
        t.setMotionMode(ECMC_MOVE_MODE_VEL);
        t.setTargetVel(-sign*.05); assert(t.setExecute(true)==0);
        for(int j=0;j<100;++j) t.getNextPosSet();
        assert(std::abs(t.getNextVel()+sign*.05)<1e-12);
      }
  // Exercise real emergency interlock propagation, not external-source STOP.
  for(double dt : {.001,.0005}) for(double sign : {-1.,1.})
    for(bool positionMode : {false,true}) for(int cause : {0,1,2})
      for(int phase : {5,100}) {
        ecmcAxisData d;
        ecmcTrajectoryTrapetz t(d,dt);
        d.status_.statusWord_.enable=d.status_.statusWord_.enabled=true;
        d.status_.statusWord_.trajsource=ECMC_DATA_SOURCE_INTERNAL;
        t.setEnable(true); t.setAcc(2); t.setDec(1); t.setEmergDec(4);
        t.setCurrentPosSet(0); t.setStartPos(0);
        t.setMotionMode(positionMode?ECMC_MOVE_MODE_POS:ECMC_MOVE_MODE_VEL);
        t.setTargetVel(positionMode?.05:sign*.05);
        if(positionMode) t.setTargetPos(sign*.1);
        assert(t.setExecute(true)==0);
        double p=0;
        for(int j=0;j<phase;++j) p=t.getNextPosSet();
        if(cause==0) d.interlocks_.safetyInterlock=true;
        if(cause==1) d.interlocks_.bothLimitsLowInterlock=true;
        if(cause==2) d.interlocks_.hardwareInterlock=true;
        double v=std::abs(t.getNextVel());
        for(int j=0;j<1000 && t.getBusy();++j) {
          // Bounce the directional limit while the emergency cause persists.
          d.interlocks_.fwdLimitInterlock=sign>0 && j%2==0;
          d.interlocks_.bwdLimitInterlock=sign<0 && j%2==0;
          assert(d.refreshInterlocks()==ECMC_STOP_MODE_EMERGENCY);
          assert(d.interlocks_.trajSummaryInterlockFWD);
          assert(d.interlocks_.trajSummaryInterlockBWD);
          const double next=t.getNextPosSet();
          v=std::max(0.,v-4*dt);
          assert(std::abs(t.getNextVel()-sign*v)<1e-12);
          assert(std::abs(next-p-sign*v*dt)<1e-12);
          p=next;
        }
        assert(!t.getBusy() && t.getNextVel()==0);
        d.clearInterlocks();
        for(int j=0;j<10;++j) assert(t.getNextPosSet()==p);
        t.setExecute(false); t.setStartPos(p);
        t.setMotionMode(ECMC_MOVE_MODE_VEL);
        t.setTargetVel(-sign*.05); assert(t.setExecute(true)==0);
        for(int j=0;j<100;++j) t.getNextPosSet();
        assert(std::abs(t.getNextVel()+sign*.05)<1e-12);
      }
  // Sub-ULP integration: individual steps are smaller than the coordinate
  // spacing, but their cumulative displacement is readily representable.
  for(double dt : {.001,.0005}) for(double origin : {-1e6,1e6})
    for(double sign : {-1.,1.}) {
      ecmcAxisData d;
      ecmcTrajectoryTrapetz t(d,dt);
      d.status_.statusWord_.enable=d.status_.statusWord_.enabled=true;
      d.status_.statusWord_.trajsource=ECMC_DATA_SOURCE_INTERNAL;
      t.setEnable(true); t.setAcc(1e-3); t.setDec(1e-3); t.setEmergDec(4e-3);
      t.setCurrentPosSet(origin); t.setStartPos(origin);
      t.setMotionMode(ECMC_MOVE_MODE_VEL);
      const double v=sign*1e-8;
      t.setTargetVel(v); assert(t.setExecute(true)==0);
      const double ulp=std::abs(std::nextafter(origin,origin+sign)-origin);
      assert(std::abs(v*dt)<ulp/2);
      double p=origin;
      const int cycles=10000;
      for(int j=0;j<cycles;++j) {
        const double next=t.getNextPosSet();
        assert(sign*(next-p)>=0);
        assert(std::abs(t.getNextVel()-v)<1e-18);
        p=next;
      }
      assert(std::abs((p-origin)-v*dt*cycles)<=2*ulp);
    }
  // A rounded position reaching the target is not sufficient for completion:
  // the integral of the commanded velocity must also reach that target.
  // Test absolute moves spanning one to many representable position increments.
  for(double dt : {.001,.0005})
    for(double origin : {-1e9,-1e6,1e6,1e9})
      for(double sign : {-1.,1.})
        for(int increments : {1,3,16,64})
          for(double fraction : {.125,.17,.4}) {
            ecmcAxisData d;
            ecmcTrajectoryTrapetz t(d,dt);
            d.status_.statusWord_.enable=d.status_.statusWord_.enabled=true;
            d.status_.statusWord_.trajsource=ECMC_DATA_SOURCE_INTERNAL;
            const double ulp=std::abs(std::nextafter(origin,origin+sign)-origin);
            const double target=origin+sign*increments*ulp;
            const double step=fraction*ulp;
            const double v=step/dt;
            t.setEnable(true);
            t.setAcc(4*v/dt); t.setDec(4*v/dt); t.setEmergDec(8*v/dt);
            t.setCurrentPosSet(origin); t.setStartPos(origin);
            t.setMotionMode(ECMC_MOVE_MODE_POS);
            t.setTargetVel(v); t.setTargetPos(target);
            assert(t.setExecute(true)==0);
            long double travel=0;
            double p=origin;
            for(int j=0;j<2000 && t.getBusy();++j) {
              const double next=t.getNextPosSet();
              const double velo=t.getNextVel();
              assert(std::isfinite(next) && std::isfinite(velo));
              assert(sign*(next-p)>=0);
              assert(sign*(next-target)<=0);
              assert(sign*velo>=0 && std::abs(velo)<=v*(1+1e-12));
              travel+=static_cast<long double>(velo)*dt;
              p=next;
            }
            assert(!t.getBusy() && t.getNextVel()==0 && p==target);
            // Use a relative-coordinate integral so the assertion itself
            // does not lose sub-ULP motion through large-coordinate addition.
            const long double expected=static_cast<long double>(target)-origin;
            if(std::abs(travel-expected)>step*1e-6L)
              std::cerr<<"Sub-ULP endpoint integral mismatch: dt="<<dt
                       <<" origin="<<origin<<" fraction="<<fraction
                       <<" increments="<<increments<<" travel="<<travel
                       <<" expected="<<expected<<"\n";
            assert(std::abs(travel-expected)<=step*1e-6L);
            for(int j=0;j<10;++j) assert(t.getNextPosSet()==target);
          }
  // Retarget before or after the first representable displacement.
  // Include a request to return to the original coordinate while the
  // published position still equals that coordinate.
  for(double dt : {.001,.0005})
    for(double origin : {-1e9,-1e6,1e6,1e9})
      for(double sign : {-1.,1.})
        for(int phase : {1,5,21})
          for(int destination : {-3,0,50}) {
            ecmcAxisData d;
            ecmcTrajectoryTrapetz t(d,dt);
            d.status_.statusWord_.enable=d.status_.statusWord_.enabled=true;
            d.status_.statusWord_.trajsource=ECMC_DATA_SOURCE_INTERNAL;
            const double ulp=std::abs(std::nextafter(origin,origin+sign)-origin);
            const double step=.17*ulp, v=step/dt;
            t.setEnable(true); t.setAcc(4*v/dt); t.setDec(4*v/dt);
            t.setEmergDec(8*v/dt);
            t.setCurrentPosSet(origin); t.setStartPos(origin);
            t.setMotionMode(ECMC_MOVE_MODE_POS);
            t.setTargetVel(v); t.setTargetPos(origin+sign*64*ulp);
            assert(t.setExecute(true)==0);
            long double travel=0;
            for(int j=0;j<phase;++j) {
              t.getNextPosSet();
              travel+=static_cast<long double>(t.getNextVel())*dt;
            }
            const double target=origin+sign*destination*ulp;
            t.setTargetPos(target);
            double p=t.getCurrentPosSet(), prev=t.getNextVel();
            for(int j=0;j<2000 && t.getBusy();++j) {
              p=t.getNextPosSet();
              const double velocity=t.getNextVel();
              assert(std::isfinite(p) && std::isfinite(velocity));
              assert(std::abs(velocity)<=v*(1+1e-12));
              assert(std::abs(velocity-prev)<=4*v*(1+1e-12));
              travel+=static_cast<long double>(velocity)*dt;
              prev=velocity;
            }
            assert(!t.getBusy() && t.getNextVel()==0 && p==target);
            const long double expected=static_cast<long double>(target)-origin;
            assert(std::abs(travel-expected)<=step*1e-6L);
            for(int j=0;j<10;++j) assert(t.getNextPosSet()==target);
          }
  // Directional and emergency interlocks must operate even when the
  // coordinate rounding hides all movement in the first motion sample.
  for(double dt : {.001,.0005})
    for(double origin : {-1e9,-1e6,1e6,1e9})
      for(double sign : {-1.,1.})
        for(bool positionMode : {false,true})
          for(bool emergency : {false,true})
            for(int phase : {1,4}) {
              ecmcAxisData d;
              ecmcTrajectoryTrapetz t(d,dt);
              d.status_.statusWord_.enable=d.status_.statusWord_.enabled=true;
              d.status_.statusWord_.trajsource=ECMC_DATA_SOURCE_INTERNAL;
              const double ulp=std::abs(std::nextafter(origin,origin+sign)-origin);
              const double step=.17*ulp, v=step/dt;
              const double dec=v/(4*dt), emergDec=v/(2*dt);
              t.setEnable(true); t.setAcc(4*v/dt); t.setDec(dec);
              t.setEmergDec(emergDec);
              t.setCurrentPosSet(origin); t.setStartPos(origin);
              t.setMotionMode(positionMode?ECMC_MOVE_MODE_POS:ECMC_MOVE_MODE_VEL);
              t.setTargetVel(positionMode?v:sign*v);
              if(positionMode) t.setTargetPos(origin+sign*64*ulp);
              assert(t.setExecute(true)==0);
              long double travel=0;
              double p=origin;
              for(int j=0;j<phase;++j) {
                p=t.getNextPosSet();
                travel+=static_cast<long double>(t.getNextVel())*dt;
              }
              if(phase==1) assert(p==origin && t.getNextVel()!=0);
              if(emergency) d.interlocks_.safetyInterlock=true;
              else if(sign>0) d.interlocks_.fwdLimitInterlock=true;
              else d.interlocks_.bwdLimitInterlock=true;
              assert(d.refreshInterlocks()==(emergency?ECMC_STOP_MODE_EMERGENCY:
                                                        ECMC_STOP_MODE_NORMAL));
              double speed=std::abs(t.getNextVel());
              for(int j=0;j<100 && t.getBusy();++j) {
                const double next=t.getNextPosSet();
                speed=std::max(0.,speed-(emergency?emergDec:dec)*dt);
                assert(sign*(next-p)>=0);
                assert(std::abs(t.getNextVel()-sign*speed)<=v*1e-12);
                travel+=static_cast<long double>(t.getNextVel())*dt;
                p=next;
              }
              assert(!t.getBusy() && t.getNextVel()==0);
              // STOP has no prescribed absolute endpoint: the rounded
              // position must be within half a coordinate ULP of the integral.
              assert(std::abs((static_cast<long double>(p)-origin)-travel)
                     <=ulp*.500001L);
              d.clearInterlocks();
              for(int j=0;j<10;++j) assert(t.getNextPosSet()==p);
            }
  // Explicit re-reference must discard fractional displacement from old origin.
  for(double dt : {.001,.0005}) for(double sign : {-1.,1.}) {
    ecmcAxisData d;
    ecmcTrajectoryTrapetz t(d,dt);
    d.status_.statusWord_.enable=d.status_.statusWord_.enabled=true;
    d.status_.statusWord_.trajsource=ECMC_DATA_SOURCE_INTERNAL;
    t.setEnable(true); t.setAcc(1e-3); t.setDec(1e-3); t.setEmergDec(4e-3);
    const double origin=1e6, v=sign*1e-8;
    t.setCurrentPosSet(origin); t.setStartPos(origin);
    t.setMotionMode(ECMC_MOVE_MODE_VEL);
    t.setTargetVel(v); assert(t.setExecute(true)==0);
    for(int j=0;j<5;++j) t.getNextPosSet();
    t.setExecute(false);
    for(int j=0;j<100 && t.getBusy();++j) t.getNextPosSet();
    assert(!t.getBusy());
    t.setCurrentPosSet(-origin); t.setStartPos(-origin);
    t.setTargetVel(-v); assert(t.setExecute(true)==0);
    for(int j=0;j<10000;++j) t.getNextPosSet();
    const double ulp=std::abs(std::nextafter(-origin,0.)+origin);
    assert(std::abs((t.getCurrentPosSet()+origin)+v*dt*10000)<=ulp);
    t.setExecute(false);
    for(int j=0;j<100 && t.getBusy();++j) t.getNextPosSet();
    assert(!t.getBusy() && t.getNextVel()==0);
    const double p=t.getCurrentPosSet();
    for(int j=0;j<100;++j) assert(t.getNextPosSet()==p);
  }
  // Repeated STOP/restart at a large coordinate, followed by position moves.
  for(double dt : {.001,.0005}) for(double sign : {-1.,1.}) {
    ecmcAxisData d;
    ecmcTrajectoryTrapetz t(d,dt);
    d.status_.statusWord_.enable=d.status_.statusWord_.enabled=true;
    d.status_.statusWord_.trajsource=ECMC_DATA_SOURCE_INTERNAL;
    t.setEnable(true); t.setAcc(1e-3); t.setDec(1e-3); t.setEmergDec(4e-3);
    const double origin=1e6;
    const double ulp=std::nextafter(origin,INFINITY)-origin;
    t.setCurrentPosSet(origin); t.setStartPos(origin);
    for(int repeat=0;repeat<12;++repeat) {
      const double direction=repeat%2 ? -sign : sign;
      t.setMotionMode(ECMC_MOVE_MODE_VEL);
      t.setTargetVel(direction*ulp/(4*dt));
      assert(t.setExecute(true)==0);
      for(int j=0;j<7;++j) t.getNextPosSet();
      assert(t.setExecute(false)==0);
      for(int j=0;j<100 && t.getBusy();++j) t.getNextPosSet();
      assert(!t.getBusy() && t.getNextVel()==0);
      const double stopped=t.getCurrentPosSet();
      for(int j=0;j<5;++j) assert(t.getNextPosSet()==stopped);
      // Relative requests are represented as absolute targets at this layer.
      const double target=repeat%2 ? stopped+direction*8*ulp : origin+sign*16*ulp;
      t.setStartPos(stopped);
      t.setMotionMode(ECMC_MOVE_MODE_POS);
      t.setTargetVel(ulp/(4*dt)); t.setTargetPos(target);
      assert(t.setExecute(true)==0);
      for(int j=0;j<1000 && t.getBusy();++j) {
        const double p=t.getNextPosSet();
        assert(std::isfinite(p));
        assert(p>=std::min(stopped,target)-ulp && p<=std::max(stopped,target)+ulp);
      }
      assert(!t.getBusy() && t.getNextVel()==0);
      assert(t.getCurrentPosSet()==target);
      assert(t.setExecute(false)==0);
    }
  }
  // Stop across a modulo wrap and restart in the opposite direction.
  for(double dt : {.001,.0005}) for(double sign : {-1.,1.})
    for(bool emergency : {false,true}) {
      ecmcAxisData d;
      ecmcTrajectoryTrapetz t(d,dt);
      d.status_.statusWord_.enable=d.status_.statusWord_.enabled=true;
      d.status_.statusWord_.trajsource=ECMC_DATA_SOURCE_INTERNAL;
      d.control_.moduloRange=360;
      t.setEnable(true); t.setAcc(10); t.setDec(5); t.setEmergDec(20);
      const double start=sign>0?359.99:.01;
      t.setCurrentPosSet(start); t.setStartPos(start);
      t.setMotionMode(ECMC_MOVE_MODE_VEL);
      t.setTargetVel(sign*.5); assert(t.setExecute(true)==0);
      double p=start;
      auto cycle=[&]() {
        const double prev=t.getNextVel();
        const double next=t.getNextPosSet();
        const double delta=std::remainder(next-p,360.);
        assert(std::abs(delta-t.getNextVel()*dt)<1e-12);
        assert(std::abs(t.getCurrentAcc()-(t.getNextVel()-prev)/dt)<1e-9);
        p=next;
      };
      for(int j=0;j<20;++j) cycle();
      d.interlocks_.currStopMode=emergency?ECMC_STOP_MODE_EMERGENCY:ECMC_STOP_MODE_NORMAL;
      d.status_.statusWord_.trajsource=ECMC_DATA_SOURCE_EXTERNAL;
      for(int j=0;j<1000 && t.getBusy();++j) cycle();
      assert(!t.getBusy() && t.getNextVel()==0);
      assert(t.setExecute(false)==0);
      d.clearInterlocks();
      d.status_.statusWord_.trajsource=ECMC_DATA_SOURCE_INTERNAL;
      t.setStartPos(p); t.setTargetVel(-sign*.5);
      assert(t.setExecute(true)==0);
      for(int j=0;j<200;++j) cycle();
      assert(std::abs(t.getNextVel()+sign*.5)<1e-12);
    }
  // Zero deceleration is permitted during configuration at standstill.
  // The stopping estimate must not produce 0/0 before commissioning.
  for(double dt : {.001,.0005}) {
    ecmcAxisData d;
    ecmcTrajectoryTrapetz t(d,dt);
    t.setCurrentPosSet(0);
    t.setDec(0);
    assert(t.distToStop(0)==0);
    t.setDec(1);
    assert(t.distToStop(0)==0);
    t.setDec(0);
    assert(t.distToStop(0)==0);
  }
  // Public braking estimate retains the RC2 continuous-time convention.
  for(double dt : {.001,.0005}) for(double sign : {-1.,1.})
    for(double scale : {1e-9,1e-3,1.,100.}) {
      ecmcAxisData d;
      ecmcTrajectoryTrapetz t(d,dt);
      d.status_.statusWord_.enable=d.status_.statusWord_.enabled=true;
      d.status_.statusWord_.trajsource=ECMC_DATA_SOURCE_INTERNAL;
      t.setEnable(true); t.setAcc(scale); t.setDec(.7*scale);
      t.setEmergDec(4*scale); t.setCurrentPosSet(0); t.setStartPos(0);
      t.setMotionMode(ECMC_MOVE_MODE_VEL);
      t.setTargetVel(sign*scale*dt*5.5); assert(t.setExecute(true)==0);
      for(int j=0;j<30;++j) {
        t.getNextPosSet();
        const double v=t.getNextVel();
        const double expected=v*std::abs(v)/(1.4*scale);
        assert(std::abs(t.distToStop(v)-expected)<=scale*dt*dt*1e-10);
      }
      // Loss of hardware enable must abort without subsequent motion.
      d.status_.statusWord_.enabled=false;
      const double p=t.getCurrentPosSet();
      assert(t.getNextPosSet()==p);
      assert(!t.getBusy() && t.getNextVel()==0);
      t.setExecute(false); t.setEnable(false);
      for(int j=0;j<10;++j) assert(t.getNextPosSet()==p);
      d.status_.statusWord_.enabled=true;
      t.setEnable(true); t.setCurrentPosSet(p); t.setStartPos(p);
      for(int j=0;j<10;++j) assert(t.getNextPosSet()==p);
      t.setTargetVel(-sign*scale*dt*5.5); assert(t.setExecute(true)==0);
      for(int j=0;j<30;++j) t.getNextPosSet();
      assert(std::abs(t.getNextVel()+sign*scale*dt*5.5)<=scale*dt*1e-10);
    }
  std::cout<<"Discrete trapezoidal regression passed\n";
}
'''
with tempfile.TemporaryDirectory() as directory:
    src = Path(directory) / 'excitation.cpp'
    exe = Path(directory) / 'excitation'
    src.write_text(program)
    includes = [repo / 'tests/drive/offline', repo / 'tools/plc-test/offline']
    includes += [sup / name for name in ('motion', 'main', 'com', 'misc', 'ethercat')]
    sources = [repo / 'tests/drive/support.cpp', sup / 'motion/ecmcTrajectoryBase.cpp',
               sup / 'motion/ecmcTrajectoryTrapetz.cpp', sup / 'motion/ecmcAxisData.cpp',
               sup / 'main/ecmcError.cpp']
    command = [os.environ.get('CXX', 'c++'), '-std=c++17', '-O0', '-g0', '-UNDEBUG',
               '-fsanitize=address,undefined', '-fno-sanitize-recover=all']
    command += ['-I' + str(p) for p in includes]
    subprocess.run(command + [str(src)] + [str(p) for p in sources] + ['-o', str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
    # Verify the atomic types used by the RT notch configuration mailbox.
    # Run on the actual CI target; do not add checks to the production loop.
    src.write_text(r'''
#include <atomic>
#include <cassert>
int main() {
  std::atomic<bool> flag{false};
  std::atomic<unsigned int> sequence{0};
  std::atomic<double> coefficient{0.0};
  assert(flag.is_lock_free());
  assert(sequence.is_lock_free());
  assert(coefficient.is_lock_free());
}
''')
    subprocess.run(command + [str(src), '-o', str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
    # Compile the actual notch method bodies in isolation from EPICS/asyn.
    # This tests filter history, not upstream PID fault handling.
    pid = (sup / 'motion/ecmcPIDController.cpp').read_text()
    methods = pid[pid.index('void ecmcPIDController::resetNotchState()'):
                  pid.index('bool ecmcPIDController::axisUsesEcmcPositionController()')]
    src.write_text(r'''
#include <cmath>
#include <cassert>
#include <limits>
class ecmcPIDController {
public:
  bool notchStateValid_ = false;
  double notchX1_=0, notchX2_=0, notchY1_=0, notchY2_=0;
  double notchB0_=.9, notchB1_=-1.7, notchB2_=.9;
  double notchA1_=-1.7, notchA2_=.8;
  void resetNotchState();
  double applyNotch(double input);
};
''' + methods + r'''
int main() {
  ecmcPIDController p;
  for(double invalid : {std::numeric_limits<double>::quiet_NaN(),
                        std::numeric_limits<double>::infinity(),
                        -std::numeric_limits<double>::infinity()}) {
    assert(p.applyNotch(2.)==2.);
    assert(std::abs(p.applyNotch(2.)-2.)<1e-12);
    assert(!std::isfinite(p.applyNotch(invalid)));
    assert(!p.notchStateValid_);
    assert(p.applyNotch(3.)==3.);
    for(int i=0;i<100;++i) assert(std::abs(p.applyNotch(3.)-3.)<1e-10);
    p.resetNotchState();
  }
  p.applyNotch(0.);
  p.notchB0_=2.;
  assert(!std::isfinite(p.applyNotch(std::numeric_limits<double>::max())));
  assert(!p.notchStateValid_);
  assert(p.applyNotch(1.)==1.);
}
'''.replace('#include <cmath>', '#include <cmath>'))
    # initializer-list support is required by the range-for above.
    src.write_text('#include <initializer_list>\n' + src.read_text())
    subprocess.run(command + [str(src), '-o', str(exe)], check=True)
    subprocess.run([str(exe)], check=True)

