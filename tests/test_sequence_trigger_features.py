#!/usr/bin/env python3
"""Exercise the production sequencer helpers without EPICS or EtherCAT."""
from pathlib import Path
import os
import subprocess
import tempfile

repo = Path(__file__).resolve().parents[1]
source = (repo / "devEcmcSup/sequence/ecmcMotionSequence.cpp").read_text()
header = (repo / "devEcmcSup/sequence/ecmcMotionSequence.h").read_text()
definitions = (repo / "devEcmcSup/main/ecmcDefinitions.h").read_text()


def extract(text, signature):
    start = text.index(signature)
    opening = text.index("{", start)
    depth = 1
    end = opening + 1
    while depth:
        depth += (text[end] == "{") - (text[end] == "}")
        end += 1
    if text[end:end+1] == ";":
        end += 1
    return text[start:end] + "\n"


fixture = r'''
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <limits>
#include <map>
#include <string>
#include <vector>
#define ECMC_SEQ_TEXT_LEN 128
#define ECMC_SEQ_SOFT_TRIGGER_COUNT 8
#define ECMC_MAX_AXES 2
enum { ERROR_MAIN_SEQUENCE_OBJECT_NULL=1, ERROR_MAIN_ASYN_PORT_DRIVER_NULL,
       ERROR_MAIN_AXIS_OBJECT_NULL };
'''
for enum in ("enum ecmcSeqAction", "enum ecmcSeqCompareOp"):
    fixture += extract(header, enum)
fixture += extract(definitions, "enum ecmcEcDataType")
fixture += r'''
struct ecmcDataItem {
  ecmcEcDataType type;
  uint64_t word = 0;
  size_t size;
  bool writable = true;
  struct { bool dataPointerValid = true; } info;
  ecmcDataItem(ecmcEcDataType t, size_t s) : type(t), size(s) {}
  auto getDataItemInfo() -> decltype(&info) { return &info; }
  auto getEcmcDataType() -> ecmcEcDataType { return type; }
  size_t getEcmcDataSize() { return size; }
  bool getAllowWriteToEcmc() { return writable; }
  int read(uint8_t *p, size_t n) { assert(n <= size); memcpy(p,&word,n); return 0; }
  int write(uint8_t *p, size_t n) { assert(n <= size); memcpy(&word,p,n); return 0; }
};
struct ecmcAsynPortDriver {
  std::map<std::string,ecmcDataItem*> items;
  ecmcDataItem* findAvailDataItem(const char* name) {
    auto i = items.find(name); return i == items.end() ? nullptr : i->second;
  }
} port, *asynPort = &port;
using ecmcBackendPort = ecmcAsynPortDriver;
struct Axis {
  double pos = 0, vel = 3, acc = 4, dec = 5;
  Axis* getSeq() { return this; }
  Axis* getTraj() { return this; }
  double getTargetVel() { return vel; }
  double getAcc() { return acc; }
  double getDec() { return dec; }
  int getPosAct(double* p) { *p = pos; return 0; }
} axis, *axes[ECMC_MAX_AXES] = {&axis, nullptr};
class ecmcMotionSequence;
'''
for struct in ("struct ecmcSeqStep", "struct ecmcSeqPosTrigger"):
    fixture += extract(header, struct)
for signature in ("std::string getArgValue(", "bool isScalarNumericType(",
                  "bool parseCompareOp(", "bool calcTriggerCountFromRange(",
                  "size_t scalarTypeSize(", "int integerBitWidth(",
                  "ecmcDataItem *resolveSequenceItem(", "bool validSequenceBit(",
                  "bool validSequenceBitValue(", "template<class T>\nbool readSequenceBit(",
                  "template<class T>\nbool writeSequenceBit(", "void incrementTriggerCounter("):
    fixture += extract(source, signature)
fixture += r'''
class ecmcMotionSequence {
public:
  std::vector<ecmcSeqStep> activePlan_;
  std::vector<ecmcSeqPosTrigger> rtTriggers_;
  bool rtPvtTriggerArmed_ = false;
  int32_t statTriggerId_ = -1, statTriggerCount_ = 0, statSoftTriggerId_ = -1,
          statSoftTriggerCount_ = 0, statSoftTriggerCounts_[8] = {}, statSoftTriggerPulses_[8] = {};
  int error = 0, index = -1;
  int setError(int code, const char*) { return error = code; }
  void failStepRT(int code, const char*) { error = code; }
  void setPlanStepIndex(int i) { index = i; }
  int preparePosTriggerStep(int, ecmcSeqStep&);
  int prepareItemStep(int, ecmcSeqStep&);
  bool writeItemScalarRT(ecmcSeqStep&);
  bool readItemScalarRT(ecmcSeqStep&, double*);
  bool snapshotMotionDefaultsRT();
  void armPosTriggerRT(const ecmcSeqStep&);
  void evalTriggersRT(double);
  void clearTriggersRT();
  void writeTriggerOutputRT(ecmcSeqPosTrigger&, double, int);
  bool waitTriggerDoneRT(int) const;
};
'''
for name in ("int ecmcMotionSequence::preparePosTriggerStep(", "int ecmcMotionSequence::prepareItemStep(",
             "bool ecmcMotionSequence::writeItemScalarRT(", "bool ecmcMotionSequence::readItemScalarRT(",
             "bool ecmcMotionSequence::snapshotMotionDefaultsRT(", "void ecmcMotionSequence::armPosTriggerRT(",
             "void ecmcMotionSequence::evalTriggersRT(", "void ecmcMotionSequence::clearTriggersRT(",
             "void ecmcMotionSequence::writeTriggerOutputRT(", "bool ecmcMotionSequence::waitTriggerDoneRT("):
    fixture += extract(source, name)
fixture += r'''
int main() {
  ecmcMotionSequence seq;
  // Production reserves trigger storage at construction, outside RT.
  seq.rtTriggers_.reserve(8);
  ecmcDataItem bit(ECMC_EC_B1,1), word(ECMC_EC_U16,2), wide(ECMC_EC_S64,8), fp(ECMC_EC_F64,8);
  port.items = {{"bit",&bit}, {"word",&word}, {"wide",&wide}, {"fp",&fp}};
  ecmcSeqStep step;
  step.action = ECMC_SEQ_ACTION_SET_ITEM;
  double actual;
  for (const char *args : {"item=bit;value=1", "item=word.0;value=1", "item=word.3;value=1",
                          "item=wide.63;value=1"}) {
    strcpy(step.args,args);
    assert(!seq.prepareItemStep(0,step));
    assert(seq.writeItemScalarRT(step));
    assert(seq.readItemScalarRT(step,&actual) && actual == 1);
  }
  assert(bit.word == 1 && word.word == 9 && wide.word == (uint64_t(1)<<63));
  strcpy(step.args,"item=word.0;value=0");
  assert(!seq.prepareItemStep(0,step) && seq.writeItemScalarRT(step) && word.word == 8);
  for (const char *args : {"item=word.16;value=1","item=word.64;value=1",
                           "item=fp.0;value=1","item=word.0;value=2","item=bit;value=2"}) {
    strcpy(step.args,args); assert(seq.prepareItemStep(0,step));
  }
  port.items["word.0"] = &bit;
  int32_t index;
  assert(resolveSequenceItem(&port,"word.0",index) == &bit && index == -1);
  port.items.erase("word.0");
  step = ecmcSeqStep();
  step.action = ECMC_SEQ_ACTION_ARM_TIME_TRIGGER;
  step.velocity = 4; step.acceleration = -1; step.deceleration = 1;
  strcpy(step.args,"id=0;item=word.0;value=1");
  assert(!seq.preparePosTriggerStep(0, step));
  seq.armPosTriggerRT(step);
  for (int cycle = 1; cycle <= 20; ++cycle) {
    seq.evalTriggersRT(.001);
    assert((word.word & ~uint64_t(1)) == 8);
  }
  assert(seq.statTriggerCount_ > 3 && !seq.waitTriggerDoneRT(0));
  assert(word.word == 9);
  seq.clearTriggersRT(); assert(word.word == 8);
  step.acceleration = 2;
  assert(!seq.preparePosTriggerStep(0,step));
  seq.armPosTriggerRT(step);
  for (int cycle=0;cycle<10;++cycle) seq.evalTriggersRT(.001);
  assert(seq.waitTriggerDoneRT(0) && word.word==8);
  seq.clearTriggersRT();
  step.acceleration=-1; step.deceleration=0;
  assert(seq.preparePosTriggerStep(0,step));
  strcpy(step.args,"id=0;item=soft;value=1");
  assert(!seq.preparePosTriggerStep(0,step));
  seq.armPosTriggerRT(step);
  seq.statTriggerCount_=std::numeric_limits<int32_t>::max();
  seq.evalTriggersRT(.001);
  assert(seq.statTriggerCount_==0 && !seq.waitTriggerDoneRT(0));
  seq.clearTriggersRT();
  // Exhaust the preallocated storage without allowing an RT allocation.
  {
    ecmcMotionSequence full;
    full.rtTriggers_.reserve(1);
    const auto capacity = full.rtTriggers_.capacity();
    for (size_t i = 0; i < capacity; ++i) {
      step.cmdData = static_cast<int32_t>(i);
      full.armPosTriggerRT(step);
    }
    assert(full.rtTriggers_.size() == capacity && full.error == 0);
    step.cmdData = static_cast<int32_t>(capacity);
    full.armPosTriggerRT(step);
    assert(full.error != 0 && full.rtTriggers_.size() == capacity &&
           full.rtTriggers_.capacity() == capacity);
  }
  ecmcSeqStep move; move.axis=0; move.action=ECMC_SEQ_ACTION_MC_MOVE_ABSOLUTE;
  move.useAxisDefaults=true;
  ecmcSeqStep explicitMove=move; explicitMove.useAxisDefaults=false; explicitMove.velocity=12;
  ecmcSeqStep reverse=move; reverse.action=ECMC_SEQ_ACTION_MC_MOVE_VELOCITY; reverse.reverseDefaultVelocity=true;
  seq.activePlan_={move,explicitMove,reverse};
  assert(seq.snapshotMotionDefaultsRT());
  assert(seq.activePlan_[0].velocity==3 && seq.activePlan_[0].acceleration==4 &&
         seq.activePlan_[0].deceleration==5 && seq.activePlan_[1].velocity==12 &&
         seq.activePlan_[2].velocity==-3);
  axis.vel=7; assert(seq.snapshotMotionDefaultsRT() && seq.activePlan_[0].velocity==7);
  axis.vel=0; assert(!seq.snapshotMotionDefaultsRT());
}
'''
with tempfile.TemporaryDirectory() as temp:
    path = Path(temp)
    (path / "test.cpp").write_text(fixture)
    subprocess.run([os.environ.get("CXX", "g++"), "-std=c++14", "-Wall", "-Wextra",
                    "-fsanitize=undefined", "-fno-sanitize-recover=all", str(path / "test.cpp"),
                    "-o", str(path / "test")], check=True)
    subprocess.run([str(path / "test")], check=True)
print("Sequence trigger/default tests passed")
