"""Exercise compact asyn report filtering and formatting without EPICS."""
from pathlib import Path
import os
import subprocess
import tempfile
root = Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory() as tmp:
    src = Path(tmp)/"test.cpp"
    src.write_text(r'''
#include "ecmcAsynSettingsReport.h"
#include <cassert>
int main() {
  using namespace ecmcAsynSettings;
  Filter f;
  assert(parseFilter(nullptr,f) && matches(f,false,true,-1));
  assert(parseFilter("0",f) && matches(f,true,true,0) && !matches(f,true,true,1));
  assert(parseFilter("auto",f) && matches(f,true,true,-1) && !matches(f,false,true,-1));
  assert(parseFilter("none",f) && matches(f,false,true,-1));
  assert(!parseFilter("-2",f) && !parseFilter("bad",f));
  std::vector<Row> rows={{"ax2.actpos","MCU","Float64","0",10,10,2,true,true,false},
                         {"ax1.actpos","MCU","Float64","0",10,10,2,true,true,false},
                         {"plcs.global.x","MCU","Float64","-",1,1,-1,true,true,false}};
  FILE* fp=tmpfile(); assert(fp);
  print(fp,rows,"balanced",2);
  rewind(fp);
  char buf[4096]={};
  assert(fread(buf,1,sizeof(buf)-1,fp)>0);
  fclose(fp);
  std::string output(buf);
  assert(output.find("ax1.actpos")<output.find("ax2.actpos"));
  assert(output.find("period=10 cycles  phase=2  count=2")!=std::string::npos);
  assert(output.find("Other/unassigned parameters: 1")!=std::string::npos);
  assert(object("ec1.s10.positionActual01")=="ec1.s10");
  assert(object("ax1.actpos")=="ax1");
  assert(object("plcs.global.x")=="(other)");
  for (int details=0;details<=1;++details) {
    fp=tmpfile(); assert(fp);
    print(fp,rows,"balanced",details);
    rewind(fp);
    char summary[4096]={};
    assert(fread(summary,1,sizeof(summary)-1,fp)>0);
    fclose(fp);
    std::string report(summary);
    assert(report.find("Parameters by configured group")!=std::string::npos);
    assert(report.find("ax1.actpos")==std::string::npos);
    assert((report.find("ax1")!=std::string::npos)==(details==1));
    assert(report.find("period=10 cycles  phase=2  count=2")!=std::string::npos);
  }
}
''')
    exe = Path(tmp)/"test"
    subprocess.run([os.environ.get("CXX","c++"),"-std=c++11","-Wall","-Wextra","-Werror",
                    "-I"+str(root/"devEcmcSup/com"),str(src),"-o",str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
