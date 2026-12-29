#include "ecmcConfigInterpreter.h"
#include <vector>
int main() {
  std::vector<std::string> calls;
  ecmcConfigInterpreter interpreter([&](const std::string& cmd) {
    calls.push_back(cmd);
    return ecmcConfigResult{0, cmd == "GetAxisGroupIndexByName(g)" ? "3" : "OK"};
  });
  for (const auto& line : {
      "epicsEnvSet(AX,${${AX=-1}+1})",
      "ecmcConfigOrDie \"Cfg.CreateAxis(${AX},2)\"",
      "ecmcConfig \"GetAxisGroupIndexByName(g)\"",
      "epicsEnvSet(GRP,${ECMC_CONFIG_RETURN_VAL})",
      "ecmcConfigOrDie \"Cfg.Test(${GRP})\"",
      "epicsEnvUnset(GRP)"})
    if (interpreter.statement(line).status) return 1;
  if (calls != std::vector<std::string>{"Cfg.CreateAxis(0,2)",
      "GetAxisGroupIndexByName(g)", "Cfg.Test(3)"}) return 2;
  if (!interpreter.statement("ecmcConfigOrDie \"Cfg.Test(${GRP})\"").status ||
      !interpreter.statement("dbLoadRecords(\"x\")").status) return 3;
  if (interpreter.statement("ecmcEpicsEnvSetCalc(K,\"ceil(2.1)\",\"%d\")").status ||
      interpreter.statement("ecmcConfigOrDie \"Cfg.Test(${K})\"").status ||
      calls.back() != "Cfg.Test(3)") return 4;
  if (!interpreter.statement("ecmcEpicsEnvSetCalc(K,\"1\",\"%n\")").status ||
      !interpreter.statement("ecmcEpicsEnvSetCalc(K,\"1/0\")").status) return 5;
  if (interpreter.statement("ecmcEpicsEnvSetCalc(K,\"2.6\")").status ||
      interpreter.statement("ecmcConfigOrDie \"Cfg.Test(${K})\"").status ||
      calls.back() != "Cfg.Test(3)") return 6;
  if (interpreter.statement("ecmcEpicsEnvSetCalc(K,\"15\",\"0x%04x\")").status ||
      interpreter.statement("ecmcConfigOrDie \"Cfg.Test(${K})\"").status ||
      calls.back() != "Cfg.Test(0x000f)") return 7;
  for (const auto& line : {
      "ecmcIf(\"2>1\",YES,NO)",
      "${NO}ecmcConfigOrDie \"Cfg.Test(${UNDEFINED})\"",
      "${YES}ecmcConfigOrDie \"Cfg.Test(yes)\"",
      "ecmcEndIf(YES,NO)",
      "ecmcEpicsEnvSetCalcTernary(K,\"-1\",\"true\",\"false\")",
      "ecmcConfigOrDie \"Cfg.Test(${K})\""})
    if (interpreter.statement(line).status) return 8;
  if (calls.back() != "Cfg.Test(true)" ||
      calls[calls.size()-2] != "Cfg.Test(yes)") return 9;
  if (interpreter.statement("epicsEnvSet(SHOW,42)").status ||
      interpreter.statement("epicsEnvShow(SHOW)").response != "SHOW=42" ||
      interpreter.statement("ecmcConfigOrDie \"Cfg.Test($(SHOW))\"").status ||
      calls.back() != "Cfg.Test(42)") return 10;
  if (interpreter.statement("ecmcEpicsEnvSetCalc(K,1000/(2+3))").status ||
      interpreter.statement("epicsEnvShow(K)").response != "K=200") return 11;
  if (interpreter.statement("ecmcIf(0,YES,NO)").status ||
      interpreter.statement("$(YES)ecmcConfigOrDie \"Cfg.Test(${UNDEFINED})\"").status ||
      interpreter.statement("$(NO)ecmcConfigOrDie \"Cfg.Test(active)\"").status ||
      calls.back() != "Cfg.Test(active)" ||
      interpreter.statement("ecmcEndIf(YES,NO)").status) return 12;
  const auto warning = interpreter.statement("ecmcLogBufferWrite(\"WARNING\",\"Axis, check configuration.\")");
  if (warning.status || warning.response != "WARNING: Axis, check configuration.") return 13;
  if (!interpreter.statement("ecmcExit").status ||
      !interpreter.statement("ecmcExit : Error: Invalid axis group ID").status ||
      !interpreter.statement("ecmcLogBufferWrite(\"ERROR\")").status) return 14;
  if (interpreter.statement("ecmcIf(0)").status ||
      interpreter.statement("${IF_TRUE}ecmcExit").status ||
      interpreter.statement("ecmcEndIf()").status) return 15;
  if (interpreter.statement("ecmcConfigOrDie \"Cfg.LinkEcEntryToObject(ec0.s-1.ONE.0,\"ax1.mon.highlim\")\"").status ||
      calls.back() != "Cfg.LinkEcEntryToObject(ec0.s-1.ONE.0,ax1.mon.highlim)") return 16;
  if (!interpreter.statement("ecmcConfigOrDie \"Cfg.Test(\"x)\"").status) return 17;
  if (interpreter.statement("epicsEnvSet(\"ECMC_EC_HWTYPE\" \"EL2008\")").status ||
      interpreter.statement("epicsEnvShow(ECMC_EC_HWTYPE)").response != "ECMC_EC_HWTYPE=EL2008" ||
      interpreter.statement("epicsEnvSet(OPTIONS \"A=1,B=2\")").status ||
      interpreter.statement("epicsEnvShow(OPTIONS)").response != "OPTIONS=A=1,B=2") return 18;
  if (!interpreter.statement("epicsEnvSet(\"KEY\"\"VALUE\")").status) return 19;
  if (interpreter.statement("ecmcEpicsEnvSetCalcTernary(SKIP,0,\"\",\"#- \")").status ||
      interpreter.statement("${SKIP}${UNDEFINED}ecmcConfigOrDie \"Cfg.Test(${MISSING})\"").status ||
      interpreter.statement("ecmcEpicsEnvSetCalcTernary(GO,1,\"\",\"#-\")").status ||
      interpreter.statement("${GO}${SKIP}ecmcExit ${MISSING}").status ||
      interpreter.statement("${GO}ecmcConfigOrDie \"Cfg.Test(active)\"").status ||
      calls.back() != "Cfg.Test(active)") return 20;
  return 0;
}
