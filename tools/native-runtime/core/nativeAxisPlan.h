#pragma once
#include "nativeAxisProfile.h"

namespace ecmcNativeConfig {
// Partial offline fragment only. Not executable as a complete physical axis:
// home, interlocks, monitoring and motion limits require separate configuration.
inline std::vector<std::string> planPhysicalAxisParameters(const PhysicalAxis &axis,
    const Topology &topology, const HardwareCatalog &hardware,
    const AxisProfileCatalog &profiles) {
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
  const auto id = std::to_string(axis.id);
  std::vector<std::string> commands;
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
  set("SetAxisDrvScaleDenom", axis.driveDenominator);
  set("SetAxisEncScaleNum", axis.encoderNumerator);
  set("SetAxisEncScaleDenom", axis.encoderDenominator);
  set("SetAxisEncBits", profile.encoderBits);
  set("SetAxisCntrlKp", axis.kp);
  set("SetAxisCntrlKi", axis.ki);
  set("SetAxisCntrlKd", axis.kd);
  set("SetAxisVel", axis.velocity);
  set("SetAxisAcc", axis.acceleration);
  set("SetAxisDec", axis.deceleration);
  return commands;
}
}
