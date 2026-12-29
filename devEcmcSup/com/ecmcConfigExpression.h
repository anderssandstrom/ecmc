#ifndef ECMC_CONFIG_EXPRESSION_H
#define ECMC_CONFIG_EXPRESSION_H
#include "exprtkWrap.h"
#include <cmath>
#include <limits>
#include <string>
#include <cstdio>

// Extracted from the original IOC evalExprTK implementation.
// Trusted startup expressions only; no file IO or PLC functions.
inline bool ecmcEvaluateConfigExpression(const std::string& expression,
                                         double& value, std::string& error) {
  error.clear();
  if (expression.empty() || expression.size() > 4096 ||
      expression.find('\0') != std::string::npos) {
    error = "invalid configuration expression";
    return false;
  }
  double result = 0;
  exprtkWrap evaluator;
  std::string program = expression.find("RESULT") != std::string::npos
      ? expression : "RESULT:=" + expression;
  if (program.back() != ';') program += ';';
  if (evaluator.addVariable("RESULT", result) || evaluator.compile(program)) {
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

// Legacy numeric printf formatting, with exactly one conversion and
// matching argument type. Reject unsafe/ambiguous formats before snprintf.
inline bool ecmcFormatConfigResult(double value, const std::string& format,
                                   std::string& output, std::string& error) {
  const std::string fmt = format.empty() ? "%d" : format;
  error = "invalid calculation format or result";
  if (!std::isfinite(value) || fmt.size() >= 4095 ||
      fmt.find('\0') != std::string::npos) return false;
  char conversion = 0;
  bool longFlag = false;
  for (size_t pos = 0; pos < fmt.size(); ++pos) {
    if (fmt[pos] != '%') continue;
    if (++pos == fmt.size()) return false;
    if (fmt[pos] == '%') continue;
    if (conversion) return false;
    while (pos < fmt.size() && std::string("-+ #0").find(fmt[pos]) != std::string::npos) ++pos;
    unsigned width = 0;
    while (pos < fmt.size() && fmt[pos] >= '0' && fmt[pos] <= '9') {
      width = width * 10 + fmt[pos++] - '0';
      if (width > 4094) return false;
    }
    if (pos < fmt.size() && fmt[pos] == '.') {
      ++pos;
      unsigned precision = 0;
      while (pos < fmt.size() && fmt[pos] >= '0' && fmt[pos] <= '9') {
        precision = precision * 10 + fmt[pos++] - '0';
        if (precision > 4094) return false;
      }
    }
    if (pos < fmt.size() && fmt[pos] == 'l') { longFlag = true; ++pos; }
    if (pos == fmt.size()) return false;
    conversion = fmt[pos];
  }
  if (!conversion) return false;
  char buffer[4096];
  int count = -1;
  if (std::string("aAeEfFgG").find(conversion) != std::string::npos) {
    count = std::snprintf(buffer, sizeof(buffer), fmt.c_str(), value);
  } else if (!longFlag && std::string("diouxX").find(conversion) != std::string::npos) {
    const double rounded = std::round(value);
    if (rounded < std::numeric_limits<int>::min() ||
        rounded > std::numeric_limits<int>::max()) return false;
    const int integer = static_cast<int>(rounded);
    if (conversion == 'd' || conversion == 'i')
      count = std::snprintf(buffer, sizeof(buffer), fmt.c_str(), integer);
    else
      count = std::snprintf(buffer, sizeof(buffer), fmt.c_str(), static_cast<unsigned int>(integer));
  }
  if (count < 0 || count >= static_cast<int>(sizeof(buffer) - 1)) return false;
  output.assign(buffer, count);
  error.clear();
  return true;
}
#endif
