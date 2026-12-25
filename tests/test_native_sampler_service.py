#!/usr/bin/env python3
"""Exercise native host sampler admission against the production runtime gate.

The source resolver boundary is controlled here; full-core integration must
also exercise actual axis, EtherCAT and PLC source name resolution.
"""
from pathlib import Path
import os
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
SUP = ROOT / "devEcmcSup"
service = (SUP / "com/ecmcFastSamplerService.cpp").read_text()
native = service.split("#else // ECMC_NATIVE_RUNTIME\n}\n", 1)[1].rsplit("#endif", 1)[0]
source = r'''
#include "ecmcFastSamplerService.h"
#include "ecmcNativePlatform.h"
#include <cassert>
#include <cstring>
#include <string>
ecmcSamplerRuntime ecmcSampler;
using Core=ecmcSamplerRuntime::Core;
std::mutex control;
bool accepting=false;
ecmcDataItem item("axis");
bool resolve(const std::string &name, ecmcSamplerRuntime::Sampler::Binding &binding) {
  if (name!="ax1.position") return false;
  binding.access=item.getDataAccess();
  return true;
}
''' + native + r'''
int main() {
  double value=1;
  item.setEcmcDataPointer(reinterpret_cast<uint8_t *>(&value),sizeof(value));
  item.setEcmcDataType(ECMC_EC_F64);
  item.setAllowWriteToEcmc(false);
  const char *names[]={"ax1.position"}, *bad[]={"invalid"};
  assert(!ecmcNativeSamplerArm(names,1,1,2,4,false));
  ecmcFastSamplerRuntimeOpen();
  assert(!ecmcNativeSamplerArm(nullptr,1,1,2,4,false));
  assert(!ecmcNativeSamplerArm(bad,1,1,2,4,false));
  assert(!ecmcNativeSamplerArm(names,0,1,2,4,false));
  assert(ecmcNativeSamplerArm(names,1,1,2,4,false));
  assert(!ecmcNativeSamplerArm(names,1,1,2,4,false));
  ecmcSampler.tick(10); value=2; ecmcSampler.tick(11);
  Core::Result result{};
  assert(ecmcSampler.result(result) && result.state==Core::Complete);
  assert(result.samples==2 && ecmcSampler.channel(0)[1]==2);
  assert(ecmcNativeSamplerRelease());
  assert(ecmcNativeSamplerArm(names,1,1,2,0,true));
  ecmcSampler.tick(12); value=3; ecmcSampler.tick(13);
  const auto *block=ecmcSampler.acquireBlock();
  assert(block && block->samples==2 && block->data[0][1]==3);
  ecmcSampler.releaseBlock();
  ecmcNativeSamplerRequestStop();
  ecmcSampler.tick(14);
  assert(ecmcNativeSamplerRelease());
  ecmcFastSamplerRuntimeClose();
  assert(ecmcSampler.closed());
  assert(!ecmcNativeSamplerArm(names,1,1,2,4,false));
}
'''
with tempfile.TemporaryDirectory() as d:
    cpp, exe = Path(d)/"test.cpp", Path(d)/"test"
    cpp.write_text(source)
    subprocess.run([os.environ.get("CXX","c++"), "-std=c++17", "-O2",
                    "-Wall", "-Wextra", "-Werror", "-pthread", "-fsanitize=address,undefined",
                    "-DECMC_NATIVE_RUNTIME", "-I"+str(SUP/"com"), "-I"+str(SUP/"main"),
                    str(cpp), str(SUP/"com/ecmcDataItem.cpp"),
                    str(SUP/"com/ecmcDataAccess.cpp"), "-o", str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
print("Native sampler host admission, finite and streaming captures and stop passed.")
