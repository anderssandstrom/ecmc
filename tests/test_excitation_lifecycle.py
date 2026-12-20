#!/usr/bin/env python3
"""Exercise the production trapezoidal excitation trajectory (no IOC)."""
from pathlib import Path
import os
import subprocess
import tempfile

repo = Path(__file__).resolve().parents[1]
sup = repo / 'devEcmcSup'
program = r'''
#include "ecmcTrajectoryTrapetz.h"
#include <cassert>
#include <algorithm>
#include <cmath>
#include <iostream>
class TestTrajectory : public ecmcTrajectoryTrapetz {
 public:
  using ecmcTrajectoryTrapetz::ecmcTrajectoryTrapetz;
  using ecmcTrajectoryBase::startPositionExcitation;
  using ecmcTrajectoryBase::stopPositionExcitation;
  using ecmcTrajectoryBase::positionExcitationActive;
  void attach(ecmcPositionExcitation &generator) { excitation_ = &generator; }
};
int main() {
  for (int abortCycle : {-1, 25, 125, 175, 925}) {
    ecmcAxisData d;
    TestTrajectory t(d, .001);
    ecmcPositionExcitation generator;
    t.attach(generator);
    d.status_.statusWord_.enable = d.status_.statusWord_.enabled = true;
    d.status_.statusWord_.homed = true;
    d.status_.statusWord_.trajsource = ECMC_DATA_SOURCE_INTERNAL;
    d.status_.statusWord_.encsource = ECMC_DATA_SOURCE_INTERNAL;
    d.control_.controlWord_.enableSoftLimitFwd = true;
    d.control_.controlWord_.enableSoftLimitBwd = true;
    d.control_.softLimitFwd = 2;
    d.control_.softLimitBwd = -2;
    t.setEnable(true);
    t.setAcc(100);
    t.setDec(100);
    t.setEmergDec(200);
    t.setCurrentPosSet(.5);
    assert(t.startPositionExcitation(10, .01, 1, .01, 1.1, 80, .1));
    assert(t.positionExcitationActive());
    for (int i=0; i<1001; ++i) {
      const double p = t.getNextPosSet();
      assert(std::isfinite(p));
      assert(std::abs(p-.5) <= .01000000001);
      if (i==abortCycle) {
        const double velocity = t.getNextVel();
        t.stopPositionExcitation();
        assert(t.positionExcitationActive());
        double prev = p;
        for (int j=0; t.getBusy() && j<1000; ++j) {
          const double next = t.getNextPosSet();
          assert(std::isfinite(next));
          assert(std::abs(next-prev) <= .002);
          assert(std::abs(next-.5) < .03);
          if (velocity > 1e-6) assert(next >= prev-1e-10);
          if (velocity < -1e-6) assert(next <= prev+1e-10);
          prev = next;
        }
        break;
      }
    }
    assert(!t.getBusy());
    assert(!t.positionExcitationActive());
    if (abortCycle < 0) assert(std::abs(t.ecmcTrajectoryBase::getCurrentPosSet()-.5)<1e-12);
    // Reuse the same trajectory after normal completion or a controlled stop.
    for (int repeat=0; repeat<5; ++repeat) {
      const double origin=t.ecmcTrajectoryBase::getCurrentPosSet();
      assert(t.startPositionExcitation(1, .003, 10, .003, .2, .5, 0));
      double peak=0;
      for (int i=0; i<10001; ++i) {
        const double p=t.getNextPosSet();
        assert(std::isfinite(p));
        peak=std::max(peak,std::abs(p-origin));
        assert(std::abs(p-origin)<=.00300000001);
      }
      assert(peak>.0029);
      assert(!t.getBusy());
      assert(!t.positionExcitationActive());
      assert(std::abs(t.ecmcTrajectoryBase::getCurrentPosSet()-origin)<1e-12);
    }
    assert(t.startPositionExcitation(10, .01, 1, .01, 1.1, 80, .1));
    t.getNextPosSet();
    t.setEnable(false);
    assert(!t.getBusy());
    assert(!t.positionExcitationActive());
  }

  // True sampled steps use the same trajectory lifecycle and stop path.
  for(bool disable : {false,true}) {
  for(int abortCycle : {-1,100,249,250,251,500,749,750,751,900}) {
    ecmcAxisData d;
    TestTrajectory t(d,.001);
    ecmcPositionExcitation g;
    t.attach(g);
    d.status_.statusWord_.enable=d.status_.statusWord_.enabled=true;
    d.status_.statusWord_.homed=true;
    d.status_.statusWord_.trajsource=d.status_.statusWord_.encsource=ECMC_DATA_SOURCE_INTERNAL;
    d.control_.controlWord_.enableSoftLimitFwd=d.control_.controlWord_.enableSoftLimitBwd=true;
    d.control_.softLimitFwd=2; d.control_.softLimitBwd=-2;
    t.setEnable(true); t.setAcc(100); t.setDec(100); t.setEmergDec(200);
    t.setCurrentPosSet(.5);
    assert(t.startPositionExcitation(1,.05,1,.05,20,200,0,true,false,3));
    assert(t.startPositionExcitation(1,.0001,1,.0001,1,200,0,false,false,3));
    for(int i=0;i<=1000;++i) {
      const double pos=t.getNextPosSet();
      assert(std::abs(pos-(i>=250 && i<750?.5001:.5))<1e-12);
      assert(t.getNextVel()==0 && t.getCurrentAcc()==0);
      if(i==abortCycle) {
        d.status_.currentPositionActual=pos;
        d.status_.currentVelocityActual=.01;
        d.statusOld_.currentVelocityActual=.01;
        if (disable) t.setEnable(false);
        else t.stopPositionExcitation();
        for(int j=0;t.getBusy() && j<1000;++j) {
          const double stopped=t.getNextPosSet();
          assert(std::isfinite(stopped) && std::abs(stopped-.5)<.002);
        }
        break;
      }
    }
    assert(!t.positionExcitationActive() && !t.getBusy());
    // A fresh run must be possible after either stop or disable.
    t.setEnable(true);
    t.setCurrentPosSet(.5);
    assert(t.startPositionExcitation(1,.0001,1,.0001,1,200,0,false,false,3));
    for(int i=0;i<=1000;++i) assert(std::isfinite(t.getNextPosSet()));
    assert(!t.positionExcitationActive() && !t.getBusy());
  }
  }

  // Switch modes repeatedly on the same production trajectory and generator.
  ecmcAxisData d;
  TestTrajectory t(d,.001);
  ecmcPositionExcitation generator;
  t.attach(generator);
  d.status_.statusWord_.enable=d.status_.statusWord_.enabled=true;
  d.status_.statusWord_.homed=true;
  d.status_.statusWord_.trajsource=d.status_.statusWord_.encsource=ECMC_DATA_SOURCE_INTERNAL;
  d.control_.controlWord_.enableSoftLimitFwd=d.control_.controlWord_.enableSoftLimitBwd=true;
  d.control_.softLimitFwd=2; d.control_.softLimitBwd=-2;
  t.setEnable(true); t.setAcc(100); t.setDec(100); t.setEmergDec(200);
  for (int mode : {1,2,0,2,1,0}) {
    for (bool stop : {false,true}) {
      const double origin=t.ecmcTrajectoryBase::getCurrentPosSet();
      assert(t.startPositionExcitation(5,.001,2,.001,1,20,.2,false,false,mode,10));
      for (int i=0;i<2100;++i) {
        const double p=t.getNextPosSet();
        assert(std::isfinite(p) && std::abs(p-origin)<.002);
        if (stop && i==500) t.stopPositionExcitation();
      }
      assert(!t.positionExcitationActive());
      if (!stop) assert(std::abs(t.ecmcTrajectoryBase::getCurrentPosSet()-origin)<1e-12);
    }
  }
  std::cout << "Production trapezoidal excitation lifecycle checks passed\n";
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
