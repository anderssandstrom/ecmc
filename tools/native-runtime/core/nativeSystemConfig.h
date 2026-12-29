#pragma once
#include "ecmcConfigExecution.h"
#include "ecmcGlobalsExtern.h"
#include <cmath>
#include <set>
#include <string>
#include <vector>
#include <sstream>
#include <locale>
#include <iomanip>

// Startup-only model, independent of serialization and communication backend.
// First increment deliberately supports virtual axes only.
namespace ecmcNativeConfig {
struct VirtualAxis {
  int id;
  double velocity;
  double acceleration;
  double deceleration;
};
struct System {
  std::vector<VirtualAxis> axes;
};
inline std::string validate(const System &system) {
  std::set<int> ids;
  for (const auto &axis : system.axes) {
    if (axis.id < 1 || axis.id >= ECMC_MAX_AXES || !ids.insert(axis.id).second)
      return "Invalid or duplicate axis ID";
    for (double value : {axis.velocity, axis.acceleration, axis.deceleration})
      if (!std::isfinite(value) || value <= 0)
        return "Trajectory parameters must be finite and positive";
  }
  return {};
}
inline std::string number(double value) {
  std::ostringstream stream;
  stream.imbue(std::locale::classic());
  stream << std::setprecision(17) << value;
  return stream.str();
}
inline std::string configure(const System &system) {
  auto error = validate(system);
  if (!error.empty()) return error;
  for (const auto &axis : system.axes)
    if (axes[axis.id]) return "Axis already exists: " + std::to_string(axis.id);
  for (const auto &axis : system.axes) {
    const auto id = std::to_string(axis.id);
    const std::vector<std::string> commands{
      "Cfg.CreateAxis(" + id + ",2)",
      "Cfg.SetAxisVel(" + id + "," + number(axis.velocity) + ")",
      "Cfg.SetAxisAcc(" + id + "," + number(axis.acceleration) + ")",
      "Cfg.SetAxisDec(" + id + "," + number(axis.deceleration) + ")"
    };
    for (const auto &command : commands) {
      const auto result = ecmcExecuteConfigCommand(command);
      if (result.status) return command + ": " + result.response;
    }
  }
  return {};
}
}
