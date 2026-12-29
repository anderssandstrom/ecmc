#pragma once
#include "ecmcConfigExecution.h"
#include "nativeBusTopology.h"
#include "ecmcGlobalsExtern.h"
#include <cmath>
#include <optional>
#include <set>
#include <string>
#include <vector>
#include <sstream>
#include <locale>
#include <iomanip>

// Startup-only model, independent of serialization and communication backend.
// Physical axes are modeled separately; execution remains guarded.
namespace ecmcNativeConfig {
struct VirtualAxis {
  int id;
  double velocity;
  double acceleration;
  double deceleration;
};
struct PhysicalAxis {
  int id;
  std::string name, device;
  double velocity, acceleration, deceleration;
  double driveNumerator;
  std::optional<double> driveDenominator;
  double encoderNumerator;
  std::optional<double> encoderDenominator;
  double kp, ki, kd;
};
struct Signal {
  std::string name, device, entry, direction, type;
};
struct System {
  std::vector<VirtualAxis> axes;
  Topology topology;
  std::vector<Signal> signals;
  std::vector<PhysicalAxis> physicalAxes;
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
  std::set<std::string> names;
  for (const auto &axis : system.physicalAxes) {
    if (axis.id < 1 || axis.id >= ECMC_MAX_AXES || !ids.insert(axis.id).second)
      return "Invalid or duplicate axis ID";
    if (axis.name.empty() || axis.device.empty() ||
        !names.insert(axis.name).second)
      return "Invalid or duplicate physical axis identity";
    for (double value : {axis.velocity, axis.acceleration, axis.deceleration})
      if (!std::isfinite(value) || value <= 0)
        return "Trajectory parameters must be finite and positive";
    for (const auto &denominator : {axis.driveDenominator, axis.encoderDenominator})
      if (denominator && (!std::isfinite(*denominator) || *denominator == 0))
        return "Axis denominator must be finite and nonzero";
    for (double value : {axis.driveNumerator, axis.encoderNumerator})
      if (!std::isfinite(value) || value == 0)
        return "Axis scaling must be finite and nonzero";
    for (double value : {axis.kp, axis.ki, axis.kd})
      if (!std::isfinite(value)) return "Controller gains must be finite";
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
  if (!system.physicalAxes.empty()) return "Physical axis execution not implemented";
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
