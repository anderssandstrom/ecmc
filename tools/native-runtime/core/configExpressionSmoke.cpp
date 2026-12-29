#include "ecmcConfigExpression.h"
#include <iostream>
int main() {
  double value = 0;
  std::string error;
  for (const auto& expression : {"2+3*4", "ceil(13.2)", "14"}) {
    if (!ecmcEvaluateConfigExpression(expression, value, error) || value != 14) {
      std::cerr << expression << ": " << error << " result=" << value << '\n';
      return 1;
    }
  }
  if (!ecmcEvaluateConfigExpression("2<3", value, error) || value != 1)
    return 2;
  for (const auto& expression : {"unknown_symbol+1", "1/0", "1;2", ""})
    if (ecmcEvaluateConfigExpression(expression, value, error)) return 3;
  return 0;
}
