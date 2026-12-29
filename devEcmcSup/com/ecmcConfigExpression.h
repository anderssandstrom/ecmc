#ifndef ECMC_CONFIG_EXPRESSION_H
#define ECMC_CONFIG_EXPRESSION_H
#include "exprtkWrap.h"
#include <cmath>
#include <limits>
#include <string>

// Trusted startup expressions only. No PLC functions, file IO or RT state.
inline bool ecmcEvaluateConfigExpression(const std::string& expression,
                                         double& value, std::string& error) {
  error.clear();
  if (expression.empty() || expression.size() > 4096 ||
      expression.find_first_of(";{}\r\n") != std::string::npos ||
      expression.find('\0') != std::string::npos) {
    error = "invalid configuration expression";
    return false;
  }
  double result = std::numeric_limits<double>::quiet_NaN();
  exprtkWrap evaluator;
  if (evaluator.addVariable("ecmc_config_result", result) ||
      evaluator.addConstants() ||
      evaluator.compile("ecmc_config_result := (" + expression + ");")) {
    error = evaluator.getParserError();
    return false;
  }
  evaluator.refresh();
  if (!std::isfinite(result)) {
    error = "non-finite configuration expression";
    return false;
  }
  value = result;
  return true;
}
#endif
