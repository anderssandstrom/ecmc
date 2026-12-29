#ifndef ECMC_CONFIG_INTERPRETER_H
#define ECMC_CONFIG_INTERPRETER_H
#include "ecmcConfigMacros.h"
#include "ecmcConfigExecution.h"
#include <functional>
#include <algorithm>
#include <limits>
#include <utility>
#include <vector>

class ecmcConfigInterpreter {
  ecmcConfigMacros macros_;
  std::string ifName_ = "IF_TRUE", elseName_ = "IF_FALSE";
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
  static bool arguments(const std::string& line, const std::string& prefix,
                        std::vector<std::string>& args) {
    if (line.back() != ')') return false;
    const auto body = line.substr(prefix.size(), line.size() - prefix.size() - 1);
    if (trim(body).empty()) return true;
    char quote = 0;
    size_t start = 0;
    unsigned depth = 0;
    for (size_t pos = 0; pos <= body.size(); ++pos) {
      const char c = pos == body.size() ? ',' : body[pos];
      if (quote) { if (c == quote) quote = 0; continue; }
      if (c == '"' || c == '\'') { quote = c; continue; }
      if (c == '(') ++depth;
      if (c == ')') { if (!depth) return false; --depth; }
      if (c == ',' && !depth) {
        auto arg = trim(body.substr(start, pos - start));
        if (!arg.empty() && (arg.front() == '"' || arg.front() == '\'')) {
          if (!argument(arg)) return false;
        }
        args.push_back(arg);
        start = pos + 1;
      }
    }
    return !quote && !depth && start == body.size() + 1;
  }
public:
  explicit ecmcConfigInterpreter(
      std::function<ecmcConfigResult(const std::string&)> execute =
          ecmcExecuteConfigCommand) : execute_(std::move(execute)) {}
  ecmcConfigMacros& macros() { return macros_; }

  ecmcConfigResult statement(const std::string& source) {
    std::string line = trim(source), error;
    if (line.empty() || line.front() == '#') return {0, ""};
    // Expand leading conditional flags before the rest of the statement.
    // Inactive branches can contain macros which do not exist.
    while (line.compare(0, 2, "${") == 0 || line.compare(0, 2, "$(") == 0) {
      const auto end = line.find(line[1] == '{' ? '}' : ')');
      if (end == std::string::npos) break;
      const auto key = line.substr(2, end - 2);
      std::string flag;
      // Ternary-generated flags are also used by addSlave.cmd, often
      // chained before SCRIPTEXEC or record-loading commands.
      if (!macros_.get(key, flag)) break;
      if (trim(flag).rfind("#", 0) == 0) return {0, ""};
      if (!flag.empty()) break;
      line = trim(line.substr(end + 1));
    }
    if (!macros_.expand(line, line, error)) return {1, error};
    line = trim(line);
    if (line.empty() || line.front() == '#') return {0, ""};
    for (const std::string prefix : {"ecmcIf(", "ecmcEndIf(", "ecmcEpicsEnvSetCalcTernary("}) {
      if (line.compare(0, prefix.size(), prefix) != 0) continue;
      std::vector<std::string> args;
      if (!arguments(line, prefix, args)) return {1, "invalid conditional arguments"};
      if (prefix == "ecmcEndIf(") {
        if (args.size() > 2) return {1, "invalid ecmcEndIf"};
        macros_.unset(args.empty() ? ifName_ : args[0]);
        macros_.unset(args.size() < 2 ? elseName_ : args[1]);
        return {0, ""};
      }
      double value;
      if (prefix == "ecmcIf(") {
        if (args.empty() || args.size() > 3) return {1, "invalid ecmcIf"};
        if (!ecmcEvaluateConfigExpression(args[0], value, error)) return {1, error};
        const auto yes = args.size() > 1 ? args[1] : "IF_TRUE";
        const auto no = args.size() > 2 ? args[2] : "IF_FALSE";
        if (yes == no || !ecmcConfigMacros::validName(yes) || !ecmcConfigMacros::validName(no))
          return {1, "invalid conditional macro names"};
        macros_.set(yes, value ? "" : "#-");
        macros_.set(no, value ? "#-" : "");
        ifName_ = yes; elseName_ = no;
      } else {
        if (args.size() != 4) return {1, "invalid ternary calculation"};
        if (!ecmcEvaluateConfigExpression(args[1], value, error)) return {1, error};
        if (!macros_.set(args[0], value ? args[2] : args[3]))
          return {1, "invalid ternary variable"};
      }
      return {0, ""};
    }
    if (line.compare(0, 12, "epicsEnvSet(") == 0) {
      if (line.back() != ')') return {1, "invalid epicsEnvSet"};
      auto args = trim(line.substr(12, line.size() - 13));
      // Legacy hardware snippets also use whitespace between arguments.
      // Find the end of the name before looking for a separator, so commas
      // and spaces inside the value remain untouched.
      size_t end = 0;
      if (!args.empty() && (args.front() == '"' || args.front() == '\'')) {
        end = args.find(args.front(), 1);
        if (end == std::string::npos) return {1, "unterminated variable name"};
        ++end;
      } else {
        end = args.find_first_of(", \t");
      }
      if (end == std::string::npos || end == args.size())
        return {1, "missing variable value"};
      if (args[end] != ',' && args[end] != ' ' && args[end] != '\t')
        return {1, "missing argument separator"};
      auto key = args.substr(0, end);
      auto value = trim(args.substr(end));
      if (!value.empty() && value.front() == ',') value = trim(value.substr(1));
      else if (value.empty()) return {1, "missing variable value"};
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
    // Configuration diagnostics are emitted by the host, not the RT thread.
    const std::string logPrefix = "ecmcLogBufferWrite(";
    if (line.compare(0, logPrefix.size(), logPrefix) == 0) {
      std::vector<std::string> args;
      if (!arguments(line, logPrefix, args) || args.size() != 2 ||
          args[0].empty()) return {1, "invalid configuration log statement"};
      return {0, args[0] + ": " + args[1]};
    }
    if (line == "ecmcExit" || line.compare(0, 9, "ecmcExit ") == 0 ||
        line == "ecmcExit()")
      return {1, "configuration aborted: " + line};
    const std::string showPrefix = "epicsEnvShow(";
    if (line.compare(0, showPrefix.size(), showPrefix) == 0) {
      std::vector<std::string> args;
      if (!arguments(line, showPrefix, args) || args.size() != 1 ||
          !ecmcConfigMacros::validName(args[0])) return {1, "invalid epicsEnvShow"};
      std::string value;
      if (!macros_.get(args[0], value)) return {0, args[0] + " is undefined"};
      return {0, args[0] + "=" + value};
    }
    const std::string calcPrefix = "ecmcEpicsEnvSetCalc(";
    if (line.compare(0, calcPrefix.size(), calcPrefix) == 0) {
      std::vector<std::string> args;
      if (!arguments(line, calcPrefix, args) || args.size() < 2 || args.size() > 3 ||
          !ecmcConfigMacros::validName(args[0]) || args[1].empty())
        return {1, "invalid calculation arguments"};
      const auto& key = args[0];
      const auto& expression = args[1];
      const auto format = args.size() == 3 ? args[2] : "";
      double value;
      if (!ecmcEvaluateConfigExpression(expression, value, error)) return {1, error};
      std::string formatted;
      if (!ecmcFormatConfigResult(value, format, formatted, error)) return {1, error};
      if (!macros_.set(key, formatted)) return {1, "invalid calculation variable"};
      return {0, ""};
    }
    for (const std::string prefix : {"ecmcConfigOrDie ", "ecmcConfig "}) {
      if (line.compare(0, prefix.size(), prefix) != 0) continue;
      auto cmd = trim(line.substr(prefix.size()));
      if (cmd.size() < 2 || cmd.front() != '"' || cmd.back() != '"')
        return {1, "expected quoted ECMC command"};
      // IOC shell concatenates adjacent quoted/unquoted segments and
      // removes their double-quote delimiters before calling ecmcConfig.
      // Generated link commands rely on this legacy syntax.
      if (std::count(cmd.begin(), cmd.end(), '"') % 2)
        return {1, "unbalanced ECMC command quotes"};
      cmd.erase(std::remove(cmd.begin(), cmd.end(), '"'), cmd.end());
      auto result = execute_(cmd);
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
