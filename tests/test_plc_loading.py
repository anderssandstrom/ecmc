#!/usr/bin/env python3
"""Test real PLC file loading/alias expansion with a fake task/asyn endpoint.

Does not compile or execute expressions through exprtk. The file reader,
index checks, alias parser, substitution and enable code are production code.
"""
# Expectation basis: INFERRED: loading/substitution correctness; COMPAT: parser/reload policy.
# Rationale, sources and open questions: EXPECTATIONS.md
from pathlib import Path
import os
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
source = (ROOT / 'devEcmcSup/plc/ecmcPLCMain.cpp').read_text()
header = (ROOT / 'devEcmcSup/plc/ecmcPLCMain.h').read_text()
task_source = (ROOT / 'devEcmcSup/plc/ecmcPLCTask.cpp').read_text()
data_source = (ROOT / 'devEcmcSup/plc/ecmcPLCDataIF.cpp').read_text()
definitions = (ROOT / 'devEcmcSup/main/ecmcDefinitions.h').read_text()


def method(signature):
    start = source.index(signature)
    return source[start:source.index('\n}', start) + 2] + '\n'


scalar_start = data_source.index('int ecmcPLCDataIF::updateAsyn(int force)')
scalar_refresh = data_source[scalar_start:data_source.index('\n}', scalar_start) + 2].replace('ecmcPLCDataIF::', 'ScalarRefresh::')

def task_method(signature):
    start = task_source.index(signature)
    return task_source[start:task_source.index('\n}', start) + 2].replace('ecmcPLCTask::', 'StaticTask::')

task_execute = task_method('int ecmcPLCTask::execute(bool ecOK)')
access_rebuild = task_method('void ecmcPLCTask::rebuildVariableAccessLists()')
global_registration = task_method('int ecmcPLCTask::registerGlobalVector(')
static_registration = task_method('int ecmcPLCTask::addAndRegisterVector(')
static_destructor = task_method('ecmcPLCTask::~ecmcPLCTask()').replace('~ecmcPLCTask', '~StaticTask')
refresh_start = task_source.index('  // No array refresh or data copy for vectors without subscribers.')
refresh_end = task_source.index('\n\n', refresh_start)
static_refresh = 'void StaticTask::refresh() {\n' + task_source[refresh_start:refresh_end] + '\n}\n'

constants = '#define ERROR_PLC_DATA_SOURCE_BOUND 0x20511\n' + '\n'.join(line for line in definitions.splitlines() if line.startswith(
    ('#define ECMC_MAX_PLCS ', '#define ECMC_MAX_AXES ', '#define ECMC_PLC_FILE_COMMENT_CHAR ')))
checks = header[header.index('#define ERROR_PLCS_INDEX_OUT_OF_RANGE'):header.index('class ecmcPLCMain')]
stubs = r'''
#include <cassert>
#include <chrono>

#include <cstdint>
#include <fstream>
#include <sstream>
#include <iostream>
#include <unordered_map>
#include <algorithm>
#include <cctype>
#include <vector>
std::vector<int> scanTrace;
#include <map>
#include <regex>
#include <cmath>
#include <cstdlib>
#define ERROR_PLC_ADD_VARIABLE_FAIL 0x20512
#define ERROR_MAIN_ASYN_CREATE_PARAM_FAIL 0x20513
#define ECMC_PLCS_DATA_STR "plcs"
#define ECMC_EC_F64 0
#define asynParamFloat64Array 0
struct VectorItem {
  bool linked = false, callback = false, writable = false, invalidated = false;
  void invalidateDataBindings() { invalidated = true; data = nullptr; }
  int refreshes = 0, lastForce = -1;
  uint8_t* data = nullptr;
  size_t bytes = 0;
  bool linkedToAsynClient() { return linked; }
  bool hasDataUpdatedCallbacks() { return callback; }
  void refreshParamRT(int force) { ++refreshes; lastForce = force; }
  void setAllowWriteToEcmc(bool value) { writable = value; }
};
struct ScalarRefresh {
  VectorItem* asynDataItem_ = nullptr;
  int updateAsyn(int force);
};
struct VectorPort {
  VectorItem item;
  bool fail = false, failAllocation = false;
  VectorItem* addNewAvailParam(const char*, int, uint8_t* data, size_t bytes, int, double, int) {
    if (fail) return nullptr;
    item.data = data; item.bytes = bytes;
    if (failAllocation) throw std::bad_alloc();
    return &item;
  }
};
void ecmcRtLoggerLogError(const char *, ...) {}
int allowCallbackEpicsState = 1;
std::vector<int> dispatched;
struct ecmcPLCDataIF {
  double getData() const { return value; }
  double value = 0; int updates = 0;
  bool linkedSource = false, writable = true;
  int traceId = 0;
  bool needsWrite() const { return linkedSource && writable; }
  void read() { scanTrace.push_back(traceId); }
  void write() { scanTrace.push_back(traceId + 10); }
  bool needsRead() const { return linkedSource; }
  void setData(double v) { value = v; }
  void updateAsyn(int) { ++updates; if (traceId) scanTrace.push_back(traceId + 20); }
};
struct ecmcPLCTask {
  std::map<std::string, ecmcPLCDataIF> scalars;
  bool hasLocalVector(const std::string& n) { return vectors.count(n); }
  ecmcPLCDataIF* findBindingVariable(const char* n) {
    auto i = scalars.find(n); return i == scalars.end() ? nullptr : &i->second;
  }
  int id = -1;
  void execute(bool) { dispatched.push_back(id); }
  int getFirstScanDone() { return 1; }
  std::string code;
  std::map<std::string, std::vector<double>> vectors;
  int addAndRegisterVector(const std::string& name, const std::vector<double>& values) {
    return vectors.emplace(name, values).second ? 0 : ERROR_PLC_ADD_VARIABLE_FAIL;
  }
  int calls = 0, failAt = 0;
  bool hasDataBindings() const { return false; }
  int appendRawExpr(const char *line) {
    if (++calls == failAt) return 71;
    code += line; return 0;
  }
};
using Task = ecmcPLCTask;
using Enable = ecmcPLCDataIF;
#define ECMC_MAX_PLC_VARIABLES 64
#define ECMC_PLC_DATA_STR "plc"
#define ECMC_AX_STR "ax"
#define ERROR_MAIN_EXCEPTION 0x20514
struct ecmcPlcDiagnostic { static void invalidate(int) {} };
struct ecmcPlcProfile {
  using Clock = std::chrono::steady_clock;
  static unsigned command(int) { return 0; }
  static void record(int, unsigned, Clock::time_point*) {}
};
struct FakeExpression {
  void refresh() { scanTrace.push_back(9); }
  bool failAllocation = false, reject = false;
  double* bound = nullptr;
  bool addVector(const std::string&, double* data, size_t) {
    if (reject) return true;
    bound = data;
    if (failAllocation) throw std::bad_alloc();
    return false;
  }
};
struct StaticTask {
  FakeExpression* exprtk_ = new FakeExpression;
  std::map<std::string, double*> globalVectorBindings_;
  int registerGlobalVector(const std::string&, std::vector<double>&);
  std::map<std::string, std::vector<double>> vectors_;
  std::vector<VectorItem*> vectorAsynItems_;
  VectorPort* asynPortDriver_ = nullptr;
  int plcIndex_ = 0;
  double plcScanTimeInSecs_ = 0.001;
  ecmcPLCDataIF* localArray_[ECMC_MAX_PLC_VARIABLES] = {};
  int localVariableCount_ = 0, globalVariableCount_ = 0;
  int readVariableCount_ = 0, globalWriteVariableCount_ = 0;
  ecmcPLCDataIF* globalArray_[ECMC_MAX_PLC_VARIABLES] = {};
  ecmcPLCDataIF* readArray_[2*ECMC_MAX_PLC_VARIABLES] = {};
  ecmcPLCDataIF* globalWriteArray_[ECMC_MAX_PLC_VARIABLES] = {};
  bool compiled_ = true, inStartup_ = true;
  int skipCyclesCounter_ = 0, skipCycles_ = 0, firstScanDone_ = 0;
  int execute(bool);
  int error = 0;
  int setErrorID(const char*, const char*, int, int code) { error = code; return code; }
  void rebuildVariableAccessLists();
  void findLocalVar(const char*, ecmcPLCDataIF** p) { *p = nullptr; }
  int addAndRegisterVector(const std::string&, const std::vector<double>&);
  void refresh();
  ~StaticTask();
};
'''
cls = r'''
class ecmcPLCMain {
public:
  Task task;
  Enable enable;
  Task *plcs_[ECMC_MAX_PLCS + ECMC_MAX_AXES] = {};
  Enable *plcEnable_[ECMC_MAX_PLCS + ECMC_MAX_AXES] = {};
  int standalonePlcIds_[ECMC_MAX_PLCS] = {};
  int standalonePlcCount_ = 0;
  ecmcPLCDataIF *ecStatus_ = nullptr;
  ecmcPLCDataIF *plcFirstScan_[ECMC_MAX_PLCS + ECMC_MAX_AXES] = {};
  int plcStartAfterEpics_[ECMC_MAX_PLCS + ECMC_MAX_AXES] = {};
  std::map<std::string, std::vector<double>> globalVectors_;
  std::vector<VectorItem*> globalVectorAsynItems_;
  VectorPort* asynPortDriver_ = nullptr;
  double mcuFreq_ = 1000;
  std::map<std::string, ecmcPLCDataIF> globalScalars;
  int findGlobalDataIF(const char* n, ecmcPLCDataIF** p) {
    auto i = globalScalars.find(n); *p = i == globalScalars.end() ? nullptr : &i->second; return 0;
  }
  int parseGlobal(int, const char* n) { globalScalars.try_emplace(n); return 0; }
  int parseStatic(int, const char* n) { task.scalars.try_emplace(n); return 0; }
  int globalVariableCount_ = 0;
  ecmcPLCDataIF *globalDataArray_[1] = {};
  ecmcPLCMain() { plcs_[0] = &task; plcEnable_[0] = &enable; }
  void rebuildStandalonePlcList();
  int execute(bool);
  int execute(int, bool);
  int setErrorID(const char *, const char *, int, int code) { return code; }
  int loadPLCFile(int plcIndex, char *fileName);
  int appendExprLine(int plcIndex, const char *expr);
  int setEnable(int plcIndex, int enable);
  void trimInplace(std::string&);
  bool isExpandableBase(const std::string&);
  std::unordered_map<std::string, Alias> parseVarBlock(const std::string&, std::string&);
  std::string substituteWithSuffix(const std::string&, const std::unordered_map<std::string, Alias>&);
};
'''
implementation = ''.join(method(signature) for signature in (
    'void ecmcPLCMain::rebuildStandalonePlcList(', 'int ecmcPLCMain::execute(bool', 'int ecmcPLCMain::execute(int plcIndex, bool',
    'int ecmcPLCMain::loadPLCFile(', 'int ecmcPLCMain::appendExprLine(',
    'int ecmcPLCMain::setEnable(', 'void ecmcPLCMain::trimInplace(',
    'bool ecmcPLCMain::isExpandableBase(',
    'std::unordered_map<std::string,Alias>\necmcPLCMain::parseVarBlock(',
    'std::string ecmcPLCMain::substituteWithSuffix(',
))
tests = r'''
int main(int argc, char **argv) {
  assert(argc == 2);
  static_assert(ECMC_MAX_PLCS == 32);
  {
    StaticTask task;
    ecmcPLCDataIF globalLinked, globalScalar;
    task.localArray_[0] = new ecmcPLCDataIF;
    task.localArray_[1] = new ecmcPLCDataIF;
    task.localArray_[1]->linkedSource = true;
    task.localVariableCount_ = 2;
    globalLinked.linkedSource = true;
    task.localArray_[0]->traceId = 1;
    task.localArray_[1]->traceId = 2;
    globalLinked.traceId = 3;
    task.globalArray_[0] = &globalScalar;
    task.globalArray_[1] = &globalLinked;
    task.globalVariableCount_ = 2;
    for (int i = 0; i < 1000; ++i) {
      task.rebuildVariableAccessLists();
      assert(task.readVariableCount_ == 2);
      assert(task.readArray_[0] == task.localArray_[1]);
      assert(task.readArray_[1] == &globalLinked);
      assert(task.globalWriteVariableCount_ == 1);
      assert(task.globalWriteArray_[0] == &globalLinked);
    }
    scanTrace.clear();
    task.execute(false);
    assert(scanTrace.empty());
    task.execute(true);
    assert((scanTrace == std::vector<int>{2,3,9,21,12,22,13}));
    globalLinked.writable = false;
    scanTrace.clear();
    task.execute(true);
    assert((scanTrace == std::vector<int>{2,3,9,21,12,22}));
  }
  {
    VectorPort failedPort;
    failedPort.fail = true;
    StaticTask task;
    task.asynPortDriver_ = &failedPort;
    assert(task.addAndRegisterVector("static.failed", {1,2}) == ERROR_MAIN_ASYN_CREATE_PARAM_FAIL);
    assert(!task.compiled_ && task.error == ERROR_MAIN_ASYN_CREATE_PARAM_FAIL);
    assert(task.vectorAsynItems_.empty());
    assert(task.vectors_.at("static.failed").size() == 2);
    scanTrace.clear();
    task.execute(true);
    assert(scanTrace.empty());
  }
  {
    StaticTask task;
    task.exprtk_->failAllocation = true;
    assert(task.addAndRegisterVector("static.alloc", {1,2}) == ERROR_MAIN_EXCEPTION);
    assert(!task.compiled_ && task.error == ERROR_MAIN_EXCEPTION);
    assert(task.exprtk_->bound == task.vectors_.at("static.alloc").data());
    scanTrace.clear();
    task.execute(true);
    assert(scanTrace.empty());
  }
  {
    std::vector<double> storage{1,2,3};
    StaticTask task;
    task.exprtk_->reject = true;
    assert(task.registerGlobalVector("global.alloc", storage) == ERROR_PLC_ADD_VARIABLE_FAIL);
    assert(task.globalVectorBindings_.empty());
    task.exprtk_->reject = false;
    task.exprtk_->failAllocation = true;
    assert(task.registerGlobalVector("global.alloc", storage) == ERROR_MAIN_EXCEPTION);
    assert(!task.compiled_ && task.error == ERROR_MAIN_EXCEPTION);
    assert(task.exprtk_->bound == storage.data());
    scanTrace.clear();
    task.execute(true);
    assert(scanTrace.empty());
  }
  VectorPort staticPort;
  {
    StaticTask task;
    task.asynPortDriver_ = &staticPort;
    assert(task.addAndRegisterVector("static.v", {1,2,3}) == 0);
    assert(staticPort.item.writable && staticPort.item.bytes == 3*sizeof(double));
    assert(staticPort.item.data == reinterpret_cast<uint8_t*>(task.vectors_.at("static.v").data()));
    task.refresh();
    assert(staticPort.item.refreshes == 0);
    staticPort.item.linked = true;
    task.refresh();
    assert(staticPort.item.refreshes == 1);
    staticPort.item.linked = false;
    staticPort.item.callback = true;
    task.refresh();
    assert(staticPort.item.refreshes == 2);
    reinterpret_cast<double*>(staticPort.item.data)[0] = 9;
    assert(task.vectors_.at("static.v")[0] == 9);
  }
  assert(staticPort.item.invalidated && staticPort.item.data == nullptr);
  ScalarRefresh scalar;
  VectorItem scalarItem;
  assert(scalar.updateAsyn(0) == 0);
  scalar.asynDataItem_ = &scalarItem;
  scalar.updateAsyn(0);
  assert(scalarItem.refreshes == 0);
  scalar.updateAsyn(1);
  assert(scalarItem.refreshes == 1 && scalarItem.lastForce == 1);
  scalarItem.linked = true;
  scalar.updateAsyn(0);
  assert(scalarItem.refreshes == 2 && scalarItem.lastForce == 0);
  scalarItem.linked = false;
  scalarItem.callback = true;
  scalar.updateAsyn(0);
  assert(scalarItem.refreshes == 3);
  scalarItem.linked = true;
  scalar.updateAsyn(0);
  assert(scalarItem.refreshes == 4);
  scalarItem.linked = scalarItem.callback = false;
  scalar.updateAsyn(0);
  assert(scalarItem.refreshes == 4);
  ecmcPLCMain dispatch;
  dispatch.plcs_[0] = nullptr;
  dispatch.rebuildStandalonePlcList();
  dispatch.execute(true);
  assert(dispatched.empty());
  Task low, high, axis;
  low.id = 2;
  high.id = 31;
  axis.id = ECMC_MAX_PLCS;
  Enable lowEnable, highEnable;
  lowEnable.value = 1;
  highEnable.value = 1;
  dispatch.plcs_[31] = &high;
  dispatch.plcEnable_[31] = &highEnable;
  dispatch.plcs_[2] = &low;
  dispatch.plcEnable_[2] = &lowEnable;
  dispatch.plcs_[ECMC_MAX_PLCS] = &axis;
  dispatch.rebuildStandalonePlcList();
  assert(dispatch.standalonePlcCount_ == 2);
  dispatch.execute(true);
  assert((dispatched == std::vector<int>{2, 31}));
  dispatched.clear();
  highEnable.value = 0;
  dispatch.execute(true);
  assert((dispatched == std::vector<int>{2}));
  dispatch.execute(31, true);
  assert((dispatched == std::vector<int>{2}));
  dispatched.clear();
  highEnable.value = 1;
  dispatch.plcStartAfterEpics_[31] = 1;
  allowCallbackEpicsState = 0;
  dispatch.execute(true);
  assert((dispatched == std::vector<int>{2}));
  dispatch.execute(31, true);
  dispatched.clear();
  allowCallbackEpicsState = 1;
  dispatch.plcs_[2] = nullptr;
  dispatch.rebuildStandalonePlcList();
  dispatch.execute(true);
  assert((dispatched == std::vector<int>{31}));

  std::string filename = std::string(argv[1]) + "/code.plc";
  auto load = [&](ecmcPLCMain &plc, int index = 0) {
    return plc.loadPLCFile(index, &filename[0]);
  };
  ecmcPLCMain missing;
  assert(load(missing) == ERROR_PLCS_FILE_NOT_FOUND);
  assert(missing.task.code.empty() && missing.enable.updates == 0);
  for (int index : {-1, ECMC_MAX_PLCS + ECMC_MAX_AXES})
    assert(load(missing, index) == ERROR_PLCS_INDEX_OUT_OF_RANGE);
  assert(load(missing, 1) == ERROR_PLCS_PLC_NULL);
  {
    std::ofstream f(filename);
    f << "VAR\n motor : ax2; # axis alias\n value : ax3.enc.actpos;\nEND_VAR\n"
         "# ignored\nmotor.drv.enable:=1; # enable\n"
         "x:=value;\nx:=motorExtra;\nprint('motor');\n";
  }
  ecmcPLCMain plc;
  assert(load(plc) == 0);
  assert(plc.enable.value == 1 && plc.enable.updates == 1);
  assert(plc.task.code.find("ax2.drv.enable:=1;") != std::string::npos);
  assert(plc.task.code.find("x:=ax3.enc.actpos;") != std::string::npos);
  assert(plc.task.code.find("x:=motorExtra;") != std::string::npos);
  assert(plc.task.code.find("print('motor');") != std::string::npos);
  assert(plc.task.code.find("# ignored") == std::string::npos);

  // Reload appends by design; it does not silently replace existing code.
  { std::ofstream f(filename); f << "x:=1;\nx:=2;"; }
  const std::string previous = plc.task.code;
  assert(load(plc) == 0 && plc.task.code == previous + "x:=1;\nx:=2;\n");
  assert(plc.enable.updates == 2);
  ecmcPLCMain failed;
  failed.task.failAt = 2;
  assert(load(failed) == 71);
  assert(failed.enable.value == 0 && failed.enable.updates == 0);
  assert(failed.task.code == "x:=1;\n"); // Loading currently keeps the accepted prefix.

  { std::ofstream f(filename); }
  ecmcPLCMain empty;
  assert(load(empty) == 0 && empty.task.code.empty() && empty.enable.value == 1);
  {
    std::ofstream f(filename);
    f << "VAR\n N : 3;\n a : static.a;\n b : global.b;\nEND_VAR\na[N] := {1,2,3};\nb[3] := {2,2,2};\n"
         "a[0]:=b[1];\n";
  }
  VectorPort port;
  ecmcPLCMain vectors;
  vectors.asynPortDriver_ = &port;
  assert(load(vectors) == 0);
  assert((vectors.task.vectors.at("static.a") == std::vector<double>{1,2,3}));
  assert((vectors.globalVectors_.at("global.b") == std::vector<double>{2,2,2}));
  assert(vectors.task.code.find("static.a[0]:=global.b[1];") != std::string::npos);
  assert(port.item.writable && port.item.bytes == 3 * sizeof(double));
  assert(port.item.data == reinterpret_cast<uint8_t*>(vectors.globalVectors_.at("global.b").data()));
  vectors.execute(true);
  assert(port.item.refreshes == 0);
  port.item.linked = true;
  vectors.execute(true);
  assert(port.item.refreshes == 1);
  port.item.linked = false;
  port.item.callback = true;
  vectors.execute(true);
  assert(port.item.refreshes == 2);
  port.item.callback = false;
  vectors.execute(true);
  assert(port.item.refreshes == 2);
  reinterpret_cast<double*>(port.item.data)[1] = 42;
  assert(vectors.globalVectors_.at("global.b")[1] == 42);
  VectorPort failingPort;
  failingPort.fail = true;
  ecmcPLCMain registrationFailure;
  registrationFailure.asynPortDriver_ = &failingPort;
  assert(load(registrationFailure) == ERROR_MAIN_ASYN_CREATE_PARAM_FAIL);
  assert(registrationFailure.globalVectors_.empty());
  assert(registrationFailure.globalVectorAsynItems_.empty());
  assert(registrationFailure.enable.updates == 0);
  // Simulate an allocation exception after asyn has observed the storage.
  {
    std::ofstream f(filename);
    f << "VAR\n a : global.alloc[3] := 2;\nEND_VAR\n";
  }
  VectorPort allocationPort;
  allocationPort.failAllocation = true;
  ecmcPLCMain allocationFailure;
  allocationFailure.asynPortDriver_ = &allocationPort;
  allocationFailure.enable.value = 1;
  assert(load(allocationFailure) == ERROR_MAIN_EXCEPTION);
  assert(allocationFailure.enable.value == 0);
  assert(allocationFailure.task.code.empty());
  assert(allocationFailure.globalVectorAsynItems_.empty());
  assert(allocationPort.item.data == reinterpret_cast<uint8_t*>(
      allocationFailure.globalVectors_.at("global.alloc").data()));
  assert((allocationFailure.globalVectors_.at("global.alloc") ==
          std::vector<double>{2,2,2}));
  { std::ofstream f(filename); f << "global.b[4];\n"; }
  assert(load(vectors) == ERROR_PLC_ADD_VARIABLE_FAIL);
  // Invalid declarations must not enable a fresh PLC or register storage.
  for (const char* declaration : {
      "static.a[0];",
      "static.a[1000001];",
      "static.a[UNKNOWN];",
      "static.a[2] := {1};",
      "static.a[2] := {1,2,3};",
      "static.a[2] := {1,2,};",
      "static.a[2] := {nan,0};",
      "global.a[2] := {inf,0};"}) {
    { std::ofstream f(filename); f << declaration << "\n"; }
    ecmcPLCMain invalid;
    assert(load(invalid) == ERROR_PLC_ADD_VARIABLE_FAIL);
    assert(invalid.enable.updates == 0);
    assert(invalid.task.vectors.empty() && invalid.globalVectors_.empty());
  }
  { std::ofstream f(filename); f << "static.a[3];\n"; }
  ecmcPLCMain zero;
  assert(load(zero) == 0);
  assert((zero.task.vectors.at("static.a") == std::vector<double>{0,0,0}));
  {
    std::ofstream f(filename);
    f << "static.weights := {1,2,3};\n"
         "global.positions := {10,20,30,40};\n"
         "static.history[100];\n"
         "static.weights[1] := 5;\n"
         "static.scalar := 7;\n";
  }
  ecmcPLCMain direct;
  assert(load(direct) == 0);
  assert((direct.task.vectors.at("static.weights") == std::vector<double>{1,2,3}));
  assert(direct.task.vectors.at("static.history").size() == 100);
  assert((direct.globalVectors_.at("global.positions") == std::vector<double>{10,20,30,40}));
  assert(direct.task.code.find("static.weights[1] := 5;") != std::string::npos);
  assert(direct.task.code.find("static.scalar := 7;") != std::string::npos);
  assert(direct.task.code.find("{1,2,3}") == std::string::npos);
  {
    std::ofstream f(filename);
    f << "VAR\n N : 3;\n weights : static.weights;\n"
         " positions : global.positions;\n history : static.history;\n"
         " aliasWeights : static.other;\nEND_VAR\n"
         "weights := {1,2,3};\npositions[N] := {4,4,4};\n"
         "history[N];\naliasWeights := {7,8};\n"
         "weights[0] := aliasWeights[1];\n";
  }
  ecmcPLCMain blockVectors;
  assert(load(blockVectors) == 0);
  assert((blockVectors.task.vectors.at("static.weights") == std::vector<double>{1,2,3}));
  assert((blockVectors.task.vectors.at("static.history") == std::vector<double>{0,0,0}));
  assert((blockVectors.globalVectors_.at("global.positions") == std::vector<double>{4,4,4}));
  assert((blockVectors.task.vectors.at("static.other") == std::vector<double>{7,8}));
  assert(blockVectors.task.code.find("static.weights[0] := static.other[1];") != std::string::npos);
  {
    std::ofstream f(filename);
    f << "VAR\n N : 3;\n gain : static.gain := 2;\n offset : global.offset := 10;\n"
         " weights : static.weights := {1,2,3};\n buffer : global.buffer[N] := 5;\nEND_VAR\n"
         "static.result := gain * sum(weights) + offset;\n";
  }
  ecmcPLCMain initialized;
  assert(load(initialized) == 0);
  assert(initialized.task.scalars.at("static.gain").value == 2);
  assert(initialized.globalScalars.at("global.offset").value == 10);
  assert((initialized.task.vectors.at("static.weights") == std::vector<double>{1,2,3}));
  assert((initialized.globalVectors_.at("global.buffer") == std::vector<double>{5,5,5}));
  assert(initialized.task.code.find("static.result := static.gain * sum(static.weights) + global.offset;") != std::string::npos);
  initialized.setEnable(0, 0);
  initialized.setEnable(0, 1);
  assert(initialized.task.scalars.at("static.gain").value == 2);
  { std::ofstream f(filename); f << "VAR\n offset : global.offset := 11;\nEND_VAR\n"; }
  assert(load(initialized) == ERROR_PLC_ADD_VARIABLE_FAIL);
  assert(initialized.globalScalars.at("global.offset").value == 10);
  // Malformed unused aliases must fail rather than disappear during substitution.
  for (const char* declaration : {
      "bad : static.bad :=;",
      "bad : global.bad[2+2] := 1;",
      "bad : static.bad := nan;",
      "bad : global.bad := 1+2;"}) {
    { std::ofstream f(filename); f << "VAR\n" << declaration << "\nEND_VAR\n"; }
    ecmcPLCMain invalid;
    assert(load(invalid) == ERROR_PLC_ADD_VARIABLE_FAIL);
    assert(invalid.enable.updates == 0);
    assert(invalid.task.scalars.empty() && invalid.globalScalars.empty());
    assert(invalid.task.vectors.empty() && invalid.globalVectors_.empty());
  }
  {
    std::ofstream f(filename);
    f << "VAR\n gain : static.gain :=  -2.5  ;\nEND_VAR\n"
         "static.gain := 7;\n";
  }
  ecmcPLCMain whitespace;
  assert(load(whitespace) == 0);
  assert(whitespace.task.scalars.at("static.gain").value == -2.5);
  assert(whitespace.task.code.find("static.gain := 7;") != std::string::npos);
  // Validate complete declaration batches before mutating storage.
  for (const char* declarations : {
      "a : static.good := 2;\nb : global.bad[0];",
      "a : global.good[3] := 2;\nb : static.bad := nan;",
      "a : static.same := 2;\nb : static.same[3];",
      "a : global.same := 2;\nb : global.same[3];",
      "a : static.same[3];\nb : static.same[4];",
      "a : global.same[3] := 2;\nb : global.same[3] := 3;",
      "a : static.same := 2;\nb : static.same := 3;"}) {
    { std::ofstream f(filename); f << "VAR\n" << declarations << "\nEND_VAR\n"; }
    ecmcPLCMain invalid;
    assert(load(invalid) == ERROR_PLC_ADD_VARIABLE_FAIL);
    assert(invalid.enable.updates == 0 && invalid.task.code.empty());
    assert(invalid.task.scalars.empty() && invalid.globalScalars.empty());
    assert(invalid.task.vectors.empty() && invalid.globalVectors_.empty());
    assert(invalid.globalVectorAsynItems_.empty());
  }
  // Existing shared storage must remain intact when a later load fails.
  {
    std::ofstream f(filename);
    f << "VAR\n a : global.shared[3] := 4;\nEND_VAR\n";
  }
  ecmcPLCMain shared;
  assert(load(shared) == 0);
  auto* address = shared.globalVectors_.at("global.shared").data();
  address[1] = 17;
  { std::ofstream f(filename); f << "VAR\n a : global.shared[3];\nEND_VAR\n"; }
  assert(load(shared) == 0);
  assert(shared.globalVectors_.at("global.shared").data() == address);
  assert(address[1] == 17);
  for (const char* declaration : {"a : global.shared[4];",
                                  "a : global.shared[3] := 9;",
                                  "a : global.shared := 9;"}) {
    { std::ofstream f(filename); f << "VAR\n b : static.newValue := 1;\n"
                                  << declaration << "\nEND_VAR\n"; }
    assert(load(shared) == ERROR_PLC_ADD_VARIABLE_FAIL);
    assert(shared.task.scalars.empty());
    assert(shared.globalVectors_.at("global.shared").data() == address);
    assert(address[1] == 17);
    assert(shared.enable.updates == 2);
  }
  puts("PLC loading: files, indices, aliases, comments, append errors, enable and reload passed.");
}
'''
with tempfile.TemporaryDirectory() as directory:
    path = Path(directory)
    (path / 'test.cpp').write_text(constants + '\n' + stubs + checks + cls + implementation + scalar_refresh + task_execute + access_rebuild + static_registration + global_registration + static_destructor + static_refresh + tests)
    subprocess.run([os.environ.get('CXX', 'c++'), '-std=c++17', '-Wall', '-Wextra',
                    '-Werror', str(path / 'test.cpp'), '-o', str(path / 'test')], check=True)
    subprocess.run([str(path / 'test'), directory], check=True)
