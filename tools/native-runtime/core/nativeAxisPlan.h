#pragma once
#include "nativeAxisProfile.h"
#include "nativeMotorProfile.h"

namespace ecmcNativeConfig {
// Partial offline fragment only. Not executable as a complete physical axis:
// home, interlocks, monitoring and motion limits require separate configuration.
inline std::vector<std::string> planPhysicalAxisParameters(const PhysicalAxis &axis,
    const Topology &topology, const HardwareCatalog &hardware,
    const AxisProfileCatalog &profiles, const MotorCatalog &motors = {}) {
  System system;
  system.topology = topology;
  system.physicalAxes.push_back(axis);
  const auto error = validate(system);
  if (!error.empty()) throw std::runtime_error(error);
  const auto resolved = resolvePhysicalAxis(axis, topology, hardware, profiles);
  const auto address = resolveDevice(indexDevices(topology), axis.device);
  const auto master = std::find_if(topology.begin(), topology.end(),
    [&address](const Master &m) { return m.id == address.master; });
  const auto &profile = profiles.at(master->slaves.at(address.position).profile);
  const auto &slave = master->slaves.at(address.position);
  const MotorProfile *motor = nullptr;
  if (!slave.motorProfile.empty() && !motors.empty()) {
    const auto found = motors.find(slave.motorProfile);
    if (found == motors.end()) throw std::runtime_error("Unknown motor profile: " + slave.motorProfile);
    validateMotorCompatibility(found->second, slave);
    motor = &found->second;
  }
  const auto denominator = [](std::optional<double> explicitValue,
      std::optional<double> motorValue, std::optional<double> hardwareValue) {
    const auto value = explicitValue ? explicitValue : (motorValue ? motorValue : hardwareValue);
    if (!value || !std::isfinite(*value) || *value == 0)
      throw std::runtime_error("Missing or invalid scaling denominator");
    return *value;
  };
  const auto driveDenominator = denominator(axis.driveDenominator,
    motor ? motor->driveDenominator : std::nullopt, profile.driveDenominator);
  const auto encoderDenominator = denominator(axis.encoderDenominator,
    motor ? motor->encoderDenominator : std::nullopt, profile.encoderDenominator);
  const auto id = std::to_string(axis.id);
  // Physical joint, stepper drive, trapezoidal trajectory (existing ECMC enum values).
  std::vector<std::string> commands{"Cfg.CreateAxis(" + id + ",1,0,0)"};
  const auto link = [&](const std::string &path, const std::string &object) {
    commands.push_back("Cfg.LinkEcEntryToObject(" + path + ",ax" + id + "." + object + ")");
  };
  const auto set = [&](const std::string &command, double value) {
    commands.push_back("Cfg." + command + "(" + id + "," + number(value) + ")");
  };
  link(resolved.enable, "drv.control");
  link(resolved.enabled, "drv.status");
  link(resolved.setpoint, "drv.velocity");
  link(resolved.reduceTorque, "drv.reducetorque");
  link(resolved.position, "enc.actpos");
  link(resolved.forward, "mon.highlim");
  link(resolved.backward, "mon.lowlim");
  set("SetAxisLimitSwitchFwdPLCOverride", 0);
  set("SetAxisLimitSwitchBwdPLCOverride", 0);
  set("SetAxisDrvScaleNum", axis.driveNumerator);
  set("SetAxisDrvScaleDenom", driveDenominator);
  set("SetAxisEncScaleNum", axis.encoderNumerator);
  set("SetAxisEncScaleDenom", encoderDenominator);
  set("SetAxisEncBits", profile.encoderBits);
  set("SetAxisEncType", profile.encoderType);
  set("SetAxisEncSourceType", profile.encoderSource);
  set("SetAxisEncAbsBits", profile.encoderAbsBits);
  set("SetAxisDrvReduceTorqueEnable", profile.reduceTorqueEnable ? 1 : 0);
  set("SetAxisCntrlKp", axis.kp);
  set("SetAxisCntrlKi", axis.ki);
  set("SetAxisCntrlKd", axis.kd);
  set("SetAxisVel", axis.velocity);
  set("SetAxisAcc", axis.acceleration);
  set("SetAxisDec", axis.deceleration);
  const auto emergencyDeceleration = axis.deceleration * 10.0;
  if (!std::isfinite(emergencyDeceleration))
    throw std::runtime_error("Invalid default emergency deceleration");
  set("SetAxisJerk", axis.acceleration);
  set("SetAxisEmergDeceleration", emergencyDeceleration);
  set("SetAxisJogVel", axis.velocity);
  return commands;
}
}
