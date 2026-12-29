#pragma once
#include "ecmcConfigExecution.h"
#include "nativeBusTopology.h"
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
struct Signal {
  std::string name, device, entry, direction, type;
};
struct System {
  std::vector<VirtualAxis> axes;
  Topology topology;
  std::vector<Signal> signals;
};
inline std::string validate(const System &system) {
  try { indexDevices(system.topology); }
  catch (const std::runtime_error &error) { return error.what(); }
  std::set<std::string> signalNames;
  for (const auto &signal : system.signals) {
    if (signal.name.empty() || signal.device.empty() || signal.entry.empty() ||
        !signalNames.insert(signal.name).second)
      return "Invalid or duplicate signal name/reference";
    if ((signal.direction != "input" && signal.direction != "output") || signal.type != "B1")
      return "Unsupported signal direction or type";
  }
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
  if (!system.signals.empty()) return "Signal bindings require catalog resolution";
  if (!system.topology.empty()) return "Physical EtherCAT configuration not implemented";
  for (const auto &axis : system.axes)
    if (axes[axis.id]) return "Axis already exists: " + std::to_string(axis.id);
  for (const auto &axis : system.axes) {
    const auto id = std::to_string(axis.id);
    const std::vector<std::string> commands{
      "Cfg.CreateAxis(" + id + ",2)",
      "Cfg.SetAxisLimitSwitchBwdPLCOverride(" + id + ",1)",
      "Cfg.SetAxisLimitSwitchFwdPLCOverride(" + id + ",1)",
      "Cfg.SetAxisHomeSwitchPLCOverride(" + id + ",1)",
      "Cfg.SetAxisEncSourceType(" + id + ",1)",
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
