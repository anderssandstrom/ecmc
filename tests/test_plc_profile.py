"""Exercise the PLC profile mailbox and reset without EPICS."""
from pathlib import Path
import subprocess, tempfile, os
root=Path(__file__).resolve().parents[1]/'devEcmcSup'
with tempfile.TemporaryDirectory() as tmp:
    src=Path(tmp)/'test.cpp'
    src.write_text(r'''
#include "ecmcPlcProfile.h"
#include <cassert>
int main() {
  using namespace ecmcPlcProfile;
  configureWindow(100);
  enable(0,true);
  Statistics s;
  assert(!collect(0,s));
  Clock::time_point t[5];
  auto scan=[&](int ms,int ns) {
    for(int i=0;i<5;++i)
      t[i]=Clock::time_point{}+std::chrono::milliseconds(ms)+std::chrono::nanoseconds(i*ns);
    record(0,command(0),t);
  };
  scan(0,100);
  scan(50,200);
  assert(!collect(0,s));
  scan(100,300);
  assert(collect(0,s) && s.scans==3 && s.sum[0]==600 && s.maximum[4]==1200);
  scan(150,50);
  scan(201,50);
  assert(collect(0,s) && s.scans==2 && s.sum[0]==100 && s.maximum[4]==200);
  // A slow consumer extends the next window instead of losing scans.
  scan(250,100);
  scan(302,200);
  scan(350,300);
  scan(403,400);
  assert(collect(0,s) && s.scans==2 && s.sum[0]==300);
  scan(450,500);
  assert(collect(0,s) && s.scans==3 && s.sum[0]==1200);
  // Reset rejects any pre-reset snapshot.
  scan(600,100);
  reset(0);
  assert(!collect(0,s));
  scan(610,70);
  assert(!collect(0,s));
  scan(710,80);
  assert(collect(0,s) && s.scans==2 && s.sum[0]==150);
  enable(0,false);
  assert(!(command(0)&1u));
  enable(0,true);
  scan(900,10);
  assert(!collect(0,s));
  scan(1000,20);
  assert(collect(0,s) && s.scans==2 && s.sum[0]==30);
  assert(!(command(1)&1u));
}
''')
    exe=Path(tmp)/'test'
    subprocess.run([os.environ.get('CXX','c++'),'-std=c++11','-Wall','-Wextra','-Werror',
                    '-I'+str(root/'plc'),'-I'+str(root/'main'),str(src),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
print('PLC profile mailbox and reset passed.')
