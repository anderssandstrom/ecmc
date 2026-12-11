from pathlib import Path
import subprocess
import tempfile

root=Path(__file__).resolve().parents[1]
source=r"""
#include "ecmcPluginProfile.h"
#include <cassert>
using namespace ecmcPluginProfile;
int main() {
  configureWindow(100);
  assert(!(command(5)&1));
  Statistics out;
  assert(!collect(5,out));
  enable(5,true);
  auto cmd=command(5);
  auto t=Clock::time_point{};
  record(5,cmd,t,t+std::chrono::microseconds(10));
  record(5,cmd,t+std::chrono::milliseconds(100),t+std::chrono::milliseconds(100)+std::chrono::microseconds(20));
  assert(collect(5,out));
  assert(out.executions==2 && out.sum==30000 && out.maximum==20000 && out.minimum==10000);
  assert(!collect(0,out));
  reset(5);
  cmd=command(5);
  record(5,cmd,t,t+std::chrono::microseconds(3));
  record(5,cmd,t+std::chrono::milliseconds(101),t+std::chrono::milliseconds(101)+std::chrono::microseconds(4));
  assert(collect(5,out) && out.executions==2 && out.maximum==4000);
  assert(safetyId==16 && valid(safetyId) && !valid(safetyId+1));
  assert(!collect(safetyId,out));
  enable(safetyId,true);
  auto safetyCmd=command(safetyId);
  record(safetyId,safetyCmd,t,t+std::chrono::microseconds(7));
  record(safetyId,safetyCmd,t+std::chrono::milliseconds(101),t+std::chrono::milliseconds(101)+std::chrono::microseconds(9));
  assert(collect(safetyId,out) && out.executions==2 && out.minimum==7000 && out.maximum==9000);
  assert(command(5)==cmd);
  enable(safetyId,false);
  enable(5,false);
  assert(!(command(5)&1));
}
"""
def test_plugin_profile():
    with tempfile.TemporaryDirectory() as tmp:
        p=Path(tmp)
        (p/"ecmcDefinitions.h").write_text("#define ECMC_MAX_PLUGINS 16\n")
        (p/"test.cpp").write_text(source)
        subprocess.run(["c++","-std=c++11","-I"+tmp,"-I"+str(root/"devEcmcSup/main"),str(p/"test.cpp"),"-o",str(p/"test")],check=True)
        subprocess.run([str(p/"test")],check=True)

if __name__=="__main__":
    test_plugin_profile()
