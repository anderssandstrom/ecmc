#ifndef ECMC_CONFIG_INTERPRETER_H
#define ECMC_CONFIG_INTERPRETER_H
#include "ecmcConfigMacros.h"
#include "ecmcConfigExecution.h"
#include <functional>
#include <limits>
#include <utility>

class ecmcConfigInterpreter {
  ecmcConfigMacros macros_;
  std::function<ecmcConfigResult(const std::string&)> execute_;
  static std::string trim(const std::string& s) {
    const auto first = s.find_first_not_of(" \t\r");
    return first == std::string::npos ? "" :
        s.substr(first, s.find_last_not_of(" \t\r") - first + 1);
  }
  static bool argument(std::string& s) {
    s = trim(s);
    if (!s.empty() && (s.front() == '"' || s.front() == '\'')) {
      if (s.size() < 2 || s.back() != s.front()) return false;
      const char quote = s.front();
      s = s.substr(1, s.size() - 2);
      return s.find(quote) == std::string::npos;
    }
    return s.find_first_of(",()\"'") == std::string::npos;
  }
public:
  explicit ecmcConfigInterpreter(
      std::function<ecmcConfigResult(const std::string&)> execute =
          ecmcExecuteConfigCommand) : execute_(std::move(execute)) {}
  ecmcConfigMacros& macros() { return macros_; }

  ecmcConfigResult statement(const std::string& source) {
    std::string line = trim(source), error;
    if (line.empty() || line.front() == '#') return {0, ""};
    if (!macros_.expand(line, line, error)) return {1, error};
    if (line.compare(0, 12, "epicsEnvSet(") == 0) {
      if (line.back() != ')') return {1, "invalid epicsEnvSet"};
      auto args = line.substr(12, line.size() - 13);
      const auto comma = args.find(',');
      if (comma == std::string::npos) return {1, "missing variable value"};
      auto key = args.substr(0, comma), value = args.substr(comma + 1);
      if (!argument(key) || !argument(value) || !macros_.set(key, value))
        return {1, "invalid variable assignment"};
      return {0, ""};
    }
    if (line.compare(0, 14, "epicsEnvUnset(") == 0) {
      if (line.back() != ')') return {1, "invalid epicsEnvUnset"};
      auto key = line.substr(14, line.size() - 15);
      if (!argument(key) || key.empty()) return {1, "invalid variable name"};
      macros_.unset(key);
      return {0, ""};
    }
    const std::string calcPrefix = "ecmcEpicsEnvSetCalc(";
    if (line.compare(0, calcPrefix.size(), calcPrefix) == 0) {
      if (line.back() != ')') return {1, "invalid calculation statement"};
      auto args = line.substr(calcPrefix.size(), line.size() - calcPrefix.size() - 1);
      const auto comma = args.find(',');
      if (comma == std::string::npos) return {1, "missing calculation expression"};
      auto key = args.substr(0, comma);
      auto tail = trim(args.substr(comma + 1));
      if (!argument(key) || tail.empty() || (tail.front() != '"' && tail.front() != '\''))
        return {1, "expected quoted calculation expression"};
      const auto end = tail.find(tail.front(), 1);
      if (end == std::string::npos) return {1, "unterminated calculation"};
      auto expression = tail.substr(1, end - 1);
      auto format = trim(tail.substr(end + 1));
      if (!format.empty()) {
        if (format.front() != ',') return {1, "invalid calculation format"};
        format = format.substr(1);
        if (!argument(format)) return {1, "invalid calculation format"};
      }
      double value;
      if (!ecmcEvaluateConfigExpression(expression, value, error)) return {1, error};
      std::ostringstream stream;
      stream.imbue(std::locale::classic());
      if (format == "%d") {
        if (value < std::numeric_limits<int>::min() || value > std::numeric_limits<int>::max())
          return {1, "integer calculation out of range"};
        stream << static_cast<int>(value);
      } else if (format.empty() || format == "%g") {
        stream << std::setprecision(format.empty() ? 17 : 6) << value;
      } else if (format == "%f") {
        stream << std::fixed << std::setprecision(6) << value;
      } else {
        return {1, "unsupported calculation format: " + format};
      }
      if (!macros_.set(key, stream.str())) return {1, "invalid calculation variable"};
      return {0, ""};
    }
    for (const std::string prefix : {"ecmcConfigOrDie ", "ecmcConfig "}) {
      if (line.compare(0, prefix.size(), prefix) != 0) continue;
      auto cmd = trim(line.substr(prefix.size()));
      if (cmd.size() < 2 || cmd.front() != '"' || cmd.back() != '"')
        return {1, "expected quoted ECMC command"};
      auto result = execute_(cmd.substr(1, cmd.size() - 2));
      macros_.unset("ECMC_CONFIG_RETURN_VAL");
      if (!result.status && result.response != "OK")
        if (!macros_.set("ECMC_CONFIG_RETURN_VAL", result.response))
          return {1, "invalid command response"};
      return result;
    }
    return {1, "unsupported configuration statement: " + line};
  }
};
#endif
