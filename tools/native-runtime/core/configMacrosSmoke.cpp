#include "ecmcConfigMacros.h"
#include <iostream>
int main() {
  ecmcConfigMacros macros;
  std::string out, error;
  if (!macros.set("AX", "4") || !macros.set("VEL_4", "0.5")) return 1;
  for (const auto& test : std::map<std::string,std::string>{
      {"${AX}", "4"}, {"$(AX)", "4"}, {"$(VEL_${AX})", "0.5"}, {"$(MISSING=7)", "7"}, {"${VEL_${AX}}", "0.5"},
      {"${MISSING=0}", "0"}, {"${${AX}+1}", "5"},
      {"${${ECMC_AXIS_NO=-1}+1}", "0"}}) {
    if (!macros.expand(test.first, out, error) || out != test.second) {
      std::cerr << test.first << ": " << error << " result=" << out << '\n';
      return 2;
    }
  }
  macros.set("LOOP", "${LOOP}");
  macros.unset("AX");
  for (const auto& bad : {"${LOOP}", "${AX}", "${", "${1/0}", "$(AX)"})
    if (macros.expand(bad, out, error)) return 3;
  return 0;
}
