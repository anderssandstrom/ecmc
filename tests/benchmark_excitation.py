#!/usr/bin/env python3
"""Offline active-trajectory cost and allocation check; not an IOC latency bound."""
from pathlib import Path
import os, subprocess, tempfile
root=Path(__file__).resolve().parents[1]; sup=root/'devEcmcSup'
program=r'''
#include "ecmcTrajectoryTrapetz.h"
#include <cassert>
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <new>
static size_t allocations=0;
void *operator new(size_t size) { ++allocations; if (void *p=std::malloc(size)) return p; throw std::bad_alloc(); }
void operator delete(void *p) noexcept { std::free(p); }
void operator delete(void *p,size_t) noexcept { std::free(p); }
class Trajectory: public ecmcTrajectoryTrapetz {
public:
 using ecmcTrajectoryTrapetz::ecmcTrajectoryTrapetz;
 using ecmcTrajectoryBase::startPositionExcitation;
 void attach(ecmcPositionExcitation &g) { excitation_=&g; }
};
int main() {
 for (int mode : {-1,0,1,2,3}) {
  ecmcAxisData d; Trajectory t(d,.001); ecmcPositionExcitation g;
  d.status_.statusWord_.enable=d.status_.statusWord_.enabled=true;
  d.status_.statusWord_.homed=true;
  d.status_.statusWord_.trajsource=d.status_.statusWord_.encsource=ECMC_DATA_SOURCE_INTERNAL;
  d.control_.controlWord_.enableSoftLimitFwd=d.control_.controlWord_.enableSoftLimitBwd=true;
  d.control_.softLimitFwd=1; d.control_.softLimitBwd=-1;
  t.setEnable(true); t.setAcc(100); t.setDec(100); t.setEmergDec(200);
  if (mode>=0) { t.attach(g); assert(t.startPositionExcitation(5,mode==3?.00001:.001,1000,.001,1,20,.2,false,false,mode,10)); }
  const auto count=allocations;
  const auto start=std::chrono::steady_clock::now();
  double sum=0;
  for(int i=0;i<1000001;++i) sum+=t.getNextPosSet();
  const auto elapsed=std::chrono::steady_clock::now()-start;
  assert(allocations==count);
  std::cout<<"mode="<<mode<<" ns/sample="<<std::chrono::duration<double,std::nano>(elapsed).count()/1000001
           <<" allocations=0 checksum="<<sum<<"\n";
 }
}
'''
with tempfile.TemporaryDirectory() as d:
    src=Path(d)/'bench.cpp'; exe=Path(d)/'bench'; src.write_text(program)
    includes=[root/'tests/drive/offline',root/'tools/plc-test/offline']+[sup/n for n in ('motion','main','com','misc','ethercat')]
    sources=[root/'tests/drive/support.cpp',sup/'motion/ecmcTrajectoryBase.cpp',sup/'motion/ecmcTrajectoryTrapetz.cpp',sup/'motion/ecmcAxisData.cpp',sup/'main/ecmcError.cpp']
    subprocess.run([os.environ.get('CXX','c++'),'-std=c++17','-O2','-UNDEBUG']+['-I'+str(p) for p in includes]+[str(src)]+[str(p) for p in sources]+['-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
