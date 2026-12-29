#ifndef ECMC_CONFIG_MACROS_H
#define ECMC_CONFIG_MACROS_H
#include "ecmcConfigExpression.h"
#include <iomanip>
#include <locale>
#include <map>
#include <sstream>
#include <string>

class ecmcConfigMacros {
  std::map<std::string, std::string> values_;
  static bool name(const std::string& s) {
    if (s.empty()) return false;
    const auto alpha = [](char c) {
      return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
    };
    if (!alpha(s.front())) return false;
    for (char c : s) if (!alpha(c) && !(c >= '0' && c <= '9')) return false;
    return true;
  }
public:
  static bool validName(const std::string& key) { return name(key); }
  bool set(const std::string& key, const std::string& value) {
    if (!name(key) || value.size() > 65536 ||
        value.find_first_of("\r\n") != std::string::npos ||
        value.find('\0') != std::string::npos) return false;
    values_[key] = value;
    return true;
  }
  void unset(const std::string& key) { values_.erase(key); }

  bool expand(const std::string& input, std::string& output,
              std::string& error) const {
    error.clear();
    std::string result = input;
    for (unsigned count = 0; count < 256; ++count) {
      if (result.size() > 65536 || result.find_first_of("\r\n") != std::string::npos ||
          result.find('\0') != std::string::npos) {
        error = "invalid or oversized macro expansion";
        return false;
      }
      const auto begin = result.rfind("${");
      if (begin == std::string::npos) {
        if (result.find("$(") != std::string::npos) {
          error = "unsupported macro syntax";
          return false;
        }
        output = result;
        return true;
      }
      const auto end = result.find('}', begin + 2);
      if (end == std::string::npos) {
        error = "unterminated macro";
        return false;
      }
      const auto body = result.substr(begin + 2, end - begin - 2);
      const auto eq = body.find('=');
      const auto key = body.substr(0, eq);
      std::string replacement;
      if (name(key)) {
        const auto it = values_.find(key);
        if (it != values_.end()) replacement = it->second;
        else if (eq != std::string::npos) replacement = body.substr(eq + 1);
        else { error = "unresolved macro: " + key; return false; }
      } else {
        double value;
        if (!ecmcEvaluateConfigExpression(body, value, error)) return false;
        std::ostringstream stream;
        stream.imbue(std::locale::classic());
        stream << std::setprecision(17) << value;
        replacement = stream.str();
      }
      result.replace(begin, end - begin + 1, replacement);
    }
    error = "macro expansion limit exceeded";
    return false;
  }
};
#endif
