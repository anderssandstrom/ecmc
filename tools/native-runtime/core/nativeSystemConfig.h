#pragma once
#include "ecmcConfigExecution.h"
#include "nativeBusTopology.h"
#include "ecmcGlobalsExtern.h"
#include "ecmcDefinitions.h"
#include <cmath>
#include <limits>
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
struct SoftLimits {
  bool enable = false, forwardEnable = false, backwardEnable = false;
  std::optional<double> forward, backward;
};
struct MonitorDelay {
  std::optional<int> cycles;
  std::optional<double> ms;
  MonitorDelay() = default;
  MonitorDelay(int value) : cycles(value) {}
  MonitorDelay &operator=(int value) { cycles = value; ms.reset(); return *this; }
  explicit operator bool() const { return cycles.has_value() || ms.has_value(); }
  void reset() { cycles.reset(); ms.reset(); }
  int value_or(int fallback) const {
    if (cycles && ms) throw std::runtime_error("Specify only one of time and timeMs");
    if (cycles) return *cycles;
    if (!ms) return fallback;
    const double n = std::ceil(*ms * mcuFrequency / 1000.0);
    if (!std::isfinite(*ms) || *ms < 0 || !std::isfinite(mcuFrequency) ||
        mcuFrequency <= 0 || !std::isfinite(n) || n > std::numeric_limits<int>::max())
      throw std::runtime_error("Invalid monitoring milliseconds or sample rate");
    return static_cast<int>(n);
  }
  int operator*() const { return value_or(0); }
};
struct PositionMonitor {
  bool enable = false;
  std::optional<double> tolerance;
  MonitorDelay time;
};
struct VelocityMonitor {
  bool enable = false;
  std::optional<double> max;
  MonitorDelay trajectoryTime, driveTime;
};
struct StallMonitor {
  bool enable = false;
  MonitorDelay timeout;
  std::optional<double> factor;
};
struct MonitoringConfig {
  std::optional<PositionMonitor> lag, target;
  std::optional<VelocityMonitor> velocity, velocityDifference;
  std::optional<StallMonitor> stall;
  std::optional<PositionMonitor> slaveControlDeadband;
};
struct HomingConfig {
  std::optional<int> type, latchCount;
  std::optional<double> position, velocityTo, velocityFrom, acceleration, deceleration, timeout, postMovePosition;
  std::optional<bool> postMoveEnable;
};
struct AxisConfig {
  int id;
  double velocity;
  double acceleration;
  double deceleration;
  std::string name;
  std::optional<double> jerk, jogVelocity, emergencyDeceleration;
  int trajectoryType = 0;
  std::optional<SoftLimits> softlimits;
  std::optional<MonitoringConfig> monitoring;
  std::optional<HomingConfig> homing;
};
using VirtualAxis = AxisConfig;
struct EncoderFilterConfig {
  bool enable = true;
  MonitorDelay size;
};
struct EncoderDelayConfig {
  bool enable = true;
  std::optional<double> cycles, ms;
};
struct EncoderLatchConfig {
  std::string position, control, status;
  std::optional<std::string> timestamp;
  unsigned armCmd = 0, armBits = 0;
};
// Shared startup-only encoder settings.
struct EncoderConfig {
  double encoderNumerator = 1;
  std::optional<double> encoderDenominator;
  std::optional<std::string> encoderPosition;
  std::optional<unsigned> encoderBits;
  std::optional<double> encoderOffset;
  std::optional<bool> encoderAllowOverUnderFlow;
  std::optional<unsigned> encoderType, encoderAbsBits;
  std::optional<std::string> encoderReset, encoderWarning, encoderReady;
  std::vector<std::string> encoderErrors;
  std::optional<EncoderFilterConfig> encoderVelocityFilter, encoderPositionFilter;
  std::optional<EncoderDelayConfig> encoderDelay;
  std::optional<EncoderLatchConfig> encoderLatch;
  std::optional<HomingConfig> encoderHoming;
  std::optional<bool> encoderPrimary, encoderCspDrive;
  std::optional<int> encoderRefAtStartup, encoderRefAtHome;
  std::optional<double> encoderMaxDiff;
};
struct HardwareConfig : EncoderConfig {
  std::vector<EncoderConfig> additionalEncoders;
  bool csp = false;
  std::optional<unsigned> driveType;
  std::string device;
  double driveNumerator = 1;
  std::optional<double> driveDenominator;
  double kp = 0, ki = 0, kd = 0;
  std::optional<int> forwardPolarity, backwardPolarity, homePolarity, interlockPolarity;
  std::optional<bool> latchLimit;
  std::optional<std::string> forwardInput, backwardInput, homeInput, interlockInput;
  std::optional<std::string> driveControl, driveStatus, driveSetpoint;
  std::optional<unsigned> enableBit, enabledBit, reduceTorqueBit;
  std::optional<bool> reduceTorqueEnable;
  HardwareConfig() = default;
  HardwareConfig(std::string device, double driveNumerator,
      std::optional<double> driveDenominator, double encoderNumerator,
      std::optional<double> encoderDenominator, double kp, double ki, double kd)
    : EncoderConfig{encoderNumerator, encoderDenominator}, device(device),
      driveNumerator(driveNumerator), driveDenominator(driveDenominator),
      kp(kp), ki(ki), kd(kd) {}
};
struct PhysicalAxis : AxisConfig, HardwareConfig {
  // Compatibility value for offline planning.
  PhysicalAxis(int id, std::string name, std::string device,
      double velocity, double acceleration, double deceleration,
      double driveNumerator, std::optional<double> driveDenominator,
      double encoderNumerator, std::optional<double> encoderDenominator,
      double kp, double ki, double kd)
    : AxisConfig{id, velocity, acceleration, deceleration, name},
      HardwareConfig{device, driveNumerator, driveDenominator, encoderNumerator, encoderDenominator, kp, ki, kd} {}
};
struct Signal {
  std::string name, device, entry, direction, type;
};
struct System {
  struct AxisEntry {
    AxisConfig common;
    std::optional<HardwareConfig> hardware;
    AxisEntry(const VirtualAxis &axis) : common(axis) {}
    AxisEntry(const PhysicalAxis &axis) : common(axis), hardware(static_cast<const HardwareConfig &>(axis)) {}
    PhysicalAxis physical() const {
      const auto &h = hardware.value();
      PhysicalAxis result{common.id, common.name, h.device, common.velocity, common.acceleration, common.deceleration, h.driveNumerator, h.driveDenominator, h.encoderNumerator, h.encoderDenominator, h.kp, h.ki, h.kd};
      static_cast<AxisConfig &>(result) = common;
      static_cast<HardwareConfig &>(result) = h;
      return result;
    }
  };
  std::vector<AxisEntry> axes;
  Topology topology;
  std::vector<Signal> signals;
  bool hasPhysicalAxes() const {
    for (const auto &entry : axes) if (entry.hardware) return true;
    return false;
  }
};
inline std::string validateHoming(const AxisConfig &axis) {
  if (!axis.homing) return {};
  const auto &h = *axis.homing;
  for (const auto &v : {h.position, h.postMovePosition})
    if (v && !std::isfinite(*v)) return "Invalid homing position";
  for (const auto &v : {h.velocityTo, h.velocityFrom, h.acceleration, h.deceleration, h.timeout})
    if (v && (!std::isfinite(*v) || *v <= 0)) return "Invalid homing motion parameter";
  if (h.postMoveEnable.value_or(false) && !h.postMovePosition)
    return "Homing postMovePosition required";
  if (h.velocityFrom && !h.velocityTo) return "Homing velocity.to required";
  return {};
}
inline std::string validateMonitoring(const AxisConfig &axis) {
  try {
  if (!axis.monitoring) return {};
  for (const auto &m : {axis.monitoring->lag, axis.monitoring->target}) {
    if (!m) continue;
    if ((m->enable && !m->tolerance) ||
        (m->tolerance && (!std::isfinite(*m->tolerance) || *m->tolerance <= 0)) ||
        (m->time && *m->time < 0))
      return "Invalid position monitoring tolerance or time";
  }
  for (const auto &m : {axis.monitoring->velocity, axis.monitoring->velocityDifference}) {
    if (!m) continue;
    if ((m->enable && (!m->max || !m->trajectoryTime)) ||
        (m->max && (!std::isfinite(*m->max) || *m->max <= 0)) ||
        (m->trajectoryTime && *m->trajectoryTime < 0) ||
        (m->driveTime && *m->driveTime < 0))
      return "Invalid velocity monitoring threshold or delay";
  }
  if (const auto &s = axis.monitoring->stall) {
    if ((s->timeout && *s->timeout < 0) ||
        (s->factor && (!std::isfinite(*s->factor) || *s->factor <= 0)))
      return "Invalid stall monitoring timeout or factor";
  }
  if (const auto &d = axis.monitoring->slaveControlDeadband) {
    if (!d->tolerance || !std::isfinite(*d->tolerance) || *d->tolerance <= 0 ||
        !d->time || *d->time < 0)
      return "Invalid slave control deadband tolerance or time";
  }
  if (axis.monitoring->target && axis.monitoring->target->enable &&
      !axis.monitoring->target->time)
    return "Enabled target monitoring requires time or timeMs";
  return {};
  } catch (const std::runtime_error &e) { return e.what(); }
}
inline std::string validateSoftLimits(const AxisConfig &axis) {
  if (!axis.softlimits) return {};
  const auto &s = *axis.softlimits;
  if ((s.forward && !std::isfinite(*s.forward)) ||
      (s.backward && !std::isfinite(*s.backward)) ||
      (s.enable && s.forwardEnable && !s.forward) ||
      (s.enable && s.backwardEnable && !s.backward))
    return "Invalid or missing soft limit position";
  if (s.enable && s.forwardEnable && s.backwardEnable && *s.backward >= *s.forward)
    return "Backward soft limit must be below forward soft limit";
  return {};
}
inline std::string validateTrajectory(const AxisConfig &axis) {
  if (axis.trajectoryType != 0 && axis.trajectoryType != 1)
    return "Unsupported trajectory type";
  for (double value : {axis.velocity, axis.acceleration, axis.deceleration})
    if (!std::isfinite(value) || value <= 0)
      return "Trajectory parameters must be finite and positive";
  for (double value : {axis.jerk.value_or(axis.acceleration),
      axis.jogVelocity.value_or(axis.velocity),
      axis.emergencyDeceleration.value_or(axis.deceleration * 10.0)})
    if (!std::isfinite(value) || value <= 0)
      return "Optional trajectory parameters must be finite and positive";
  return {};
}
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
  std::set<std::string> names;
  const auto validateCommon = [&](const AxisConfig &axis) -> std::string {
    if (axis.id < 1 || axis.id >= ECMC_MAX_AXES || !ids.insert(axis.id).second)
      return "Invalid or duplicate axis ID";
    if (!axis.name.empty() && !names.insert(axis.name).second)
      return "Duplicate axis name";
    const auto trajectoryError = validateTrajectory(axis);
    if (!trajectoryError.empty()) return trajectoryError;
    const auto limitError = validateSoftLimits(axis);
    if (!limitError.empty()) return limitError;
    const auto monitoringError = validateMonitoring(axis);
    return monitoringError.empty() ? validateHoming(axis) : monitoringError;
  };
  for (const auto &entry : system.axes) {
    const auto error = validateCommon(entry.common);
    if (!error.empty()) return error;
    if (!entry.hardware) continue;
    const auto &axis = *entry.hardware;
    if (entry.common.name.empty() || axis.device.empty())
      return "Invalid or duplicate physical axis identity";
    for (const auto &denominator : {axis.driveDenominator, axis.encoderDenominator})
      if (denominator && (!std::isfinite(*denominator) || *denominator == 0))
        return "Axis denominator must be finite and nonzero";
    for (double value : {axis.driveNumerator, axis.encoderNumerator})
      if (!std::isfinite(value) || value == 0)
        return "Axis scaling must be finite and nonzero";
    for (const auto &p : {axis.forwardPolarity, axis.backwardPolarity, axis.homePolarity, axis.interlockPolarity})
      if (p && *p != 0 && *p != 1) return "Invalid input polarity";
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
inline std::vector<std::string> planTrajectory(const AxisConfig &axis) {
  const auto error = validateTrajectory(axis);
  if (!error.empty()) throw std::runtime_error(error);
  const auto id = std::to_string(axis.id);
  std::vector<std::string> commands;
  const auto set = [&](const std::string &name, double value) {
    commands.push_back("Cfg." + name + "(" + id + "," + number(value) + ")");
  };
  set("SetAxisVel", axis.velocity);
  set("SetAxisAcc", axis.acceleration);
  set("SetAxisDec", axis.deceleration);
  set("SetAxisJerk", axis.jerk.value_or(axis.acceleration));
  set("SetAxisEmergDeceleration", axis.emergencyDeceleration.value_or(axis.deceleration * 10.0));
  set("SetAxisJogVel", axis.jogVelocity.value_or(axis.velocity));
  return commands;
}
inline std::vector<std::string> planSoftLimits(const AxisConfig &axis) {
  const auto error = validateSoftLimits(axis);
  if (!error.empty()) throw std::runtime_error(error);
  if (!axis.softlimits) return {};
  const auto &s = *axis.softlimits;
  const auto id = std::to_string(axis.id);
  std::vector<std::string> commands;
  const auto set = [&](const std::string &name, double value) {
    commands.push_back("Cfg." + name + "(" + id + "," + number(value) + ")");
  };
  if (s.forward) set("SetAxisSoftLimitPosFwd", *s.forward);
  if (s.backward) set("SetAxisSoftLimitPosBwd", *s.backward);
  set("SetAxisEnableSoftLimitFwd", s.enable && s.forwardEnable);
  set("SetAxisEnableSoftLimitBwd", s.enable && s.backwardEnable);
  return commands;
}
inline std::vector<std::string> planMonitoring(const AxisConfig &axis) {
  const auto error = validateMonitoring(axis);
  if (!error.empty()) throw std::runtime_error(error);
  if (!axis.monitoring) return {};
  std::vector<std::string> commands;
  const auto id = std::to_string(axis.id);
  const auto set = [&](const std::string &name, double value) {
    commands.push_back("Cfg." + name + "(" + id + "," + number(value) + ")");
  };
  const auto add = [&](const std::optional<PositionMonitor> &m,
      const char *enable, const char *tol, const char *time) {
    if (!m) return;
    if (m->tolerance) set(tol, *m->tolerance);
    if (m->time || m->enable) set(time, m->time.value_or(100));
    set(enable, m->enable);
  };
  add(axis.monitoring->lag, "SetAxisMonEnableLagMon", "SetAxisMonPosLagTol", "SetAxisMonPosLagTime");
  add(axis.monitoring->target, "SetAxisMonEnableAtTargetMon", "SetAxisMonAtTargetTol", "SetAxisMonAtTargetTime");
  const auto addVelocity = [&](const std::optional<VelocityMonitor> &m,
      const char *enable, const char *max, const char *trajectory, const char *drive) {
    if (!m) return;
    if (m->max) set(max, *m->max);
    if (m->trajectoryTime) set(trajectory, *m->trajectoryTime);
    if (m->driveTime) set(drive, *m->driveTime);
    set(enable, m->enable);
  };
  addVelocity(axis.monitoring->velocity, "SetAxisMonEnableMaxVel", "SetAxisMonMaxVel",
      "SetAxisMonMaxVelTrajILDelay", "SetAxisMonMaxVelDriveILDelay");
  addVelocity(axis.monitoring->velocityDifference, "SetAxisMonEnableVelocityDiff", "SetAxisMonVelDiffTol",
      "SetAxisMonVelDiffTrajILDelay", "SetAxisMonVelDiffDriveILDelay");
  if (const auto &s = axis.monitoring->stall) {
    if (s->timeout) set("SetAxisMonStallMinTimeOut", *s->timeout);
    if (s->factor) set("SetAxisMonStallTimeFactor", *s->factor);
    set("SetAxisMonEnableStallMon", s->enable);
  }
  if (const auto &d = axis.monitoring->slaveControlDeadband) {
    set("SetAxisMonSlvCtrlDbTol", *d->tolerance);
    set("SetAxisMonSlvCtrlDbTime", *d->time);
  }
  return commands;
}
inline std::vector<std::string> planHoming(const AxisConfig &axis) {
  const auto error = validateHoming(axis);
  if (!error.empty()) throw std::runtime_error(error);
  if (!axis.homing) return {};
  const auto &h = *axis.homing;
  std::vector<std::string> commands;
  const auto id = std::to_string(axis.id);
  const auto set = [&](const char *name, double value) {
    commands.push_back("Cfg." + std::string(name) + "(" + id + "," + number(value) + ")");
  };
  if (h.position) set("SetAxisHomePosition", *h.position);
  if (h.velocityTo) {
    set("SetAxisHomeVelTowardsCam", *h.velocityTo);
    set("SetAxisHomeVelOffCam", h.velocityFrom.value_or(*h.velocityTo));
  }
  if (h.acceleration) set("SetAxisHomeAcc", *h.acceleration);
  if (h.deceleration) set("SetAxisHomeDec", *h.deceleration);
  if (h.timeout) set("SetAxisSeqTimeout", *h.timeout);
  if (h.latchCount || h.type == 11 || h.type == 12)
    set("SetAxisHomeLatchCountOffset", h.latchCount.value_or(1));
  if (h.postMovePosition) set("SetAxisHomePostMoveTargetPosition", *h.postMovePosition);
  if (h.postMoveEnable) set("SetAxisHomePostMoveEnable", *h.postMoveEnable);
  if (h.type) set("SetAxisHomeSeqId", *h.type);
  return commands;
}
inline std::string planAxisCreation(const AxisConfig &axis, bool physical, unsigned driveType = 0) {
  return "Cfg.CreateAxis(" + std::to_string(axis.id) +
    (physical ? ",1," : ",2,") + std::to_string(driveType) + "," +
    std::to_string(axis.trajectoryType) + ")";
}
inline std::string configure(const System &system) {
  auto error = validate(system);
  if (!error.empty()) return error;
  if (system.hasPhysicalAxes()) return "Physical axis execution not implemented";
  if (!system.signals.empty()) return "Signal bindings require catalog resolution";
  if (!system.topology.empty()) return "Physical EtherCAT configuration not implemented";
  for (const auto &entry : system.axes)
    if (axes[entry.common.id]) return "Axis already exists: " + std::to_string(entry.common.id);
  for (const auto &entry : system.axes) {
    const auto &axis = entry.common;
    const auto id = std::to_string(axis.id);
    std::vector<std::string> commands{
      planAxisCreation(axis, false),
      "Cfg.SetAxisLimitSwitchBwdPLCOverride(" + id + ",1)",
      "Cfg.SetAxisLimitSwitchFwdPLCOverride(" + id + ",1)",
      "Cfg.SetAxisHomeSwitchPLCOverride(" + id + ",1)",
      "Cfg.SetAxisEncSourceType(" + id + ",1)"
    };
    const auto trajectory = planTrajectory(axis);
    commands.insert(commands.end(), trajectory.begin(), trajectory.end());
    const auto limits = planSoftLimits(axis);
    commands.insert(commands.end(), limits.begin(), limits.end());
    const auto monitoring = planMonitoring(axis);
    commands.insert(commands.end(), monitoring.begin(), monitoring.end());
    const auto homing = planHoming(axis);
    commands.insert(commands.end(), homing.begin(), homing.end());
    for (const auto &command : commands) {
      const auto result = ecmcExecuteConfigCommand(command);
      if (result.status) return command + ": " + result.response;
    }
  }
  return {};
}
}
