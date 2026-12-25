#!/usr/bin/env python3
"""Exercise native exact-type C++ logic export access with a controlled owner.

Uses production access methods; plugin loading and actual cyclic execution are
covered separately by the full native build/integration path.
"""
from pathlib import Path
import os
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
src = (ROOT / 'devEcmcSup/logic/ecmcCppLogicLib.cpp').read_text()
native = src[src.index('namespace {\nExportedParamBinding *nativeExport('):].rsplit('#endif',1)[0]
fixture = r'''
#include <cassert>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>
#include <cmath>
constexpr const char *kBuiltinControlWordName="logic.ctrl.word";
constexpr const char *kBuiltinRequestedRateMsName="logic.ctrl.rate_ms";
constexpr const char *kBuiltinRequestedUpdateRateMsName="logic.ctrl.update_rate_ms";
struct ExportedParamBinding {
  std::string name;
  uint32_t type, writable;
  void *data;
  size_t bytes;
};
class ecmcCppLogicLib {
public:
  struct Impl {
    bool loaded=true, enteredRt=false, timingEnabled=false;
    uint32_t controlWord=1;
    double requestedSampleRateMs=1, requestedUpdateRateMs=2;
    double lastExecTimeMs=4,lastInputTimeMs=4,lastOutputTimeMs=4,lastTotalTimeMs=4;
    std::vector<ExportedParamBinding> builtinParams, exportedParams;
    int diagnostics=0, controlUpdates=0, statusUpdates=0;
  };
  Impl state;
  Impl *impl_=&state;
  bool readNativeExport(const char *, uint32_t, void *, size_t);
  bool writeNativeExport(const char *, uint32_t, const void *, size_t);
};
void updateControlStateFromWord(ecmcCppLogicLib::Impl *p) { ++p->controlUpdates; }
void updateStatusWord(ecmcCppLogicLib::Impl *p) { ++p->statusUpdates; }
void publishCppDiagnostics(ecmcCppLogicLib::Impl *p) { ++p->diagnostics; }
bool applyRuntimeSampleRateMs(ecmcCppLogicLib::Impl *p,double v,void *) {
  if (!std::isfinite(v) || v<0) return false;
  p->requestedSampleRateMs=v; return true;
}
bool applyRuntimeUpdateRateMs(ecmcCppLogicLib::Impl *p,double v,void *) {
  if (!std::isfinite(v) || v<0) return false;
  p->requestedUpdateRateMs=v; return true;
}
''' + native + r'''
int main() {
  ecmcCppLogicLib logic;
  auto &s=logic.state;
  const uint32_t integer=1, floating=2;
  double val=4, dest=0;
  s.exportedParams={{"read",floating,0,&val,sizeof(val)},{"write",floating,1,&val,sizeof(val)}};
  s.builtinParams={{kBuiltinControlWordName,integer,1,&s.controlWord,sizeof(s.controlWord)},
    {kBuiltinRequestedRateMsName,floating,1,&s.requestedSampleRateMs,sizeof(double)},
    {kBuiltinRequestedUpdateRateMsName,floating,1,&s.requestedUpdateRateMs,sizeof(double)}};
  assert(logic.readNativeExport("read",floating,&dest,sizeof(dest)) && dest==4);
  assert(!logic.readNativeExport("read",integer,&dest,sizeof(dest)));
  assert(!logic.readNativeExport("read",floating,&dest,1));
  assert(!logic.readNativeExport("missing",floating,&dest,sizeof(dest)));
  assert(!logic.writeNativeExport("read",floating,&dest,sizeof(dest)));
  dest=9; assert(logic.writeNativeExport("write",floating,&dest,sizeof(dest)) && val==9);
  uint32_t control=3;
  assert(logic.writeNativeExport(kBuiltinControlWordName,integer,&control,sizeof(control)));
  assert(s.controlWord==3 && s.controlUpdates==1 && s.statusUpdates==1 && s.lastTotalTimeMs==0);
  dest=-1; assert(!logic.writeNativeExport(kBuiltinRequestedRateMsName,floating,&dest,sizeof(dest)));
  dest=3; assert(logic.writeNativeExport(kBuiltinRequestedRateMsName,floating,&dest,sizeof(dest)));
  assert(s.requestedSampleRateMs==3 && s.requestedUpdateRateMs==2);
  s.loaded=false;
  assert(!logic.readNativeExport("read",floating,&dest,sizeof(dest)));
}
'''
with tempfile.TemporaryDirectory() as d:
    cpp, exe = Path(d)/"test.cpp", Path(d)/"test"
    cpp.write_text(fixture)
    subprocess.run([os.environ.get("CXX","c++"), "-std=c++17", "-Wall", "-Wextra",
                    "-Werror", "-fsanitize=undefined", "-fno-sanitize-recover=all",
                    str(cpp), "-o", str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
print("Native C++ logic export exact types, permissions, control and rate validation passed.")
