#!/usr/bin/env python3
"""Offline regression of the actual send-interval parser and activation code."""
from pathlib import Path
import os
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
parser = (root / 'devEcmcSup/com/ecmcCmdParser.c').read_text()
interface = (root / 'devEcmcSup/ethercat/ecmcEthercat.cpp').read_text()
master = (root / 'devEcmcSup/ethercat/ecmcEc.cpp').read_text()
header = (root / 'devEcmcSup/ethercat/ecmcEc.h').read_text()
assert 'unsigned int sendIntervalUs_{0};' in header
start = parser.index('  if (strncmp(myarg_1, "EcSetSendIntervalUs("')
parse = parser[start:parser.index('  /// "Cfg.EcResetMaster', start)]
start = interface.index('int ecSetSendIntervalUs(')
wrapper = interface[start:interface.index('int ecResetMaster(', start)]
start = master.index('int ecmcEc::setSendIntervalUs(')
setter = master[start:master.index('int ecmcEc::activate()', start)]
start = master.index('  if (sendIntervalUs_) {')
activation = master[start:master.index('  sdoQueue_.setRunning(true);', start)]
source = r'''
#include <cassert>
#include <cerrno>
#include <cctype>
#include <climits>
#include <cstdlib>
#include <cstring>
const int ERROR_MAIN_PARSER_INVALID_FORMAT=1, ERROR_MAIN_APP_MODE_ALREADY_RUNTIME=2,
 ERROR_MAIN_EC_MASTER_NULL=3, ERROR_EC_MAIN_MASTER_ACTIVATE_FAILED=4, ECMC_MODE_CONFIG=0;
int appModeCmd=0, appModeStat=0, simulation=0, calls=0, activations=0, reject=0;
unsigned last=0;
void *ecmcSelectedSimulation() { return simulation ? &simulation : nullptr; }
void ecmcRtLoggerLogError(const char*,...) {}
void ecmcRtLoggerLogInfo(const char*,...) {}
int ecrt_master_set_send_interval(void *handle,unsigned us) {
 assert(handle==&calls); ++calls; last=us; return reject;
}
int ecrt_master_activate(void *handle) { assert(handle==&calls); ++activations; return 0; }
struct ecmcEc {
 void *master_=&calls;
 int masterIndex_=0;
 unsigned int sendIntervalUs_{0};
 int setSendIntervalUs(int);
 int activate();
 int setErrorID(const char*,const char*,int,int code) { return code; }
} instance;
ecmcEc *ec=&instance;
#define RETURN_ERROR_IF_RUNTIME_CFG_CMD(name) if(appModeCmd || appModeStat) return ERROR_MAIN_APP_MODE_ALREADY_RUNTIME
''' + setter + wrapper + 'int parse(const char *myarg_1) {\n' + parse + r'''
 return ERROR_MAIN_PARSER_INVALID_FORMAT;
}
int ecmcEc::activate() {
''' + activation + r'''
 return 0;
}
int main() {
 assert(instance.activate()==0 && calls==0 && activations==1);
 for(auto s: {"EcSetSendIntervalUs(0)","EcSetSendIntervalUs(-1)",
              "EcSetSendIntervalUs(1.5)","EcSetSendIntervalUs(1000)x",
              "EcSetSendIntervalUs(99999999999999999999999)",
              "EcSetSendIntervalUs(1000","EcSetSendIntervalUs()"})
   assert(parse(s)==1);
 assert(parse("EcSetSendIntervalUs(1000)")==0 && calls==0);
 assert(instance.activate()==0 && calls==1 && last==1000 && activations==2);
 simulation=1;
 assert(parse("EcSetSendIntervalUs(500)")==0 && instance.sendIntervalUs_==1000);
 simulation=0;
 appModeCmd=1;
 assert(parse("EcSetSendIntervalUs(500)")==2 && ecSetSendIntervalUs(500)==2);
 appModeCmd=0; appModeStat=1;
 assert(parse("EcSetSendIntervalUs(500)")==2);
 appModeStat=0;
 assert(parse("EcSetSendIntervalUs(500)")==0);
 reject=-22;
 assert(instance.activate()==4 && calls==2 && last==500 && activations==2);
 instance.master_=nullptr;
 assert(parse("EcSetSendIntervalUs(1000)")==3);
}
'''
with tempfile.TemporaryDirectory() as d:
    cpp = Path(d) / 'test.cpp'
    binary = Path(d) / 'test'
    cpp.write_text('#include <initializer_list>\n' + source)
    subprocess.run([os.environ.get('CXX', 'c++'), '-std=c++17', '-Wall', '-Wextra',
                    str(cpp), '-o', str(binary)], check=True)
    subprocess.run([str(binary)], check=True)
print('PASS: send interval configuration and activation')
