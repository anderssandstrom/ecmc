#pragma once
#include "nativeAxisProfile.h"
#include "nativeMotorProfile.h"

namespace ecmcNativeConfig {
// Separate link and parameter phases preserve the original command ordering.
inline void appendEncoderLinks(std::vector<std::string> &commands,
    const EncoderConfig &encoder, const std::string &id, const std::string &position,
    const Topology &topology, const HardwareCatalog &hardware) {
  const auto link = [&](const std::string &path, const std::string &object) {
    commands.push_back("Cfg.LinkEcEntryToObject(" + path + ",ax" + id + "." + object + ")");
  };
  link(position, "enc.actpos");
  if (encoder.encoderReset || encoder.encoderWarning || encoder.encoderReady || !encoder.encoderErrors.empty()) {
    const auto index = indexPdos(topology, hardware);
    if (encoder.encoderReset) {
      const auto &path = *encoder.encoderReset;
      const auto dot = path.rfind('.');
      if (dot == std::string::npos) throw std::runtime_error("Invalid encoder reset bit");
      const auto suffix = path.substr(dot+1);
      if (suffix.empty() || suffix.size() > 2 || suffix.find_first_not_of("0123456789") != std::string::npos || std::stoi(suffix) >= 16)
        throw std::runtime_error("Invalid encoder reset bit");
      link(resolvePdoPath(index, path.substr(0,dot), "output", "U16") + "." + suffix, "enc.reset");
    }
    if (encoder.encoderWarning) link(resolveDigitalInput(index, *encoder.encoderWarning), "enc.warning");
    if (encoder.encoderReady) link(resolveDigitalInput(index, *encoder.encoderReady), "enc.ready");
    if (encoder.encoderErrors.size() > 3) throw std::runtime_error("Too many encoder error mappings");
    for (size_t i = 0; i < encoder.encoderErrors.size(); ++i)
      link(resolveDigitalInput(index, encoder.encoderErrors[i]), "enc.alarm" + std::to_string(i));
  }
  if (encoder.encoderLatch) {
    const auto &latch = *encoder.encoderLatch;
    const auto index = indexPdos(topology, hardware);
    const auto integerInput = [&](const std::string &path) {
      for (const auto &type : {"U16", "S16", "U32", "S32", "U64", "S64"}) {
        try { return resolvePdoPath(index, path, "input", type); }
        catch (const std::runtime_error &) {}
      }
      throw std::runtime_error("Invalid encoder latch input: " + path);
    };
    const auto dot = latch.control.rfind('.');
    if (dot == std::string::npos) throw std::runtime_error("Invalid latch control bit");
    const auto suffix = latch.control.substr(dot+1);
    if (suffix.empty() || suffix.size() > 2 || suffix.find_first_not_of("0123456789") != std::string::npos || std::stoi(suffix) >= 16)
      throw std::runtime_error("Invalid latch control bit");
    if (latch.armCmd > 65535 || latch.armBits > 65535)
      throw std::runtime_error("Invalid latch arm configuration");
    link(integerInput(latch.position), "enc.latchpos");
    if (latch.timestamp) link(integerInput(*latch.timestamp), "enc.latchtimestamp");
    link(resolvePdoPath(index, latch.control.substr(0,dot), "output", "U16") + "." + suffix, "enc.latchcontrol");
    link(resolveDigitalInput(index, latch.status), "enc.latchstatus");
    commands.push_back("Cfg.SetAxisEncHomeLatchArmControlWord(" + id + "," +
      std::to_string(latch.armCmd) + "," + std::to_string(latch.armBits) + ")");
  }
}
inline void appendEncoderSettings(std::vector<std::string> &commands,
    const EncoderConfig &encoder, const std::string &id, double encoderDenominator,
    unsigned defaultBits, unsigned defaultType, unsigned defaultAbsBits, unsigned source,
    bool configureSource = true) {
  const auto set = [&](const std::string &command, double value) {
    commands.push_back("Cfg." + command + "(" + id + "," + number(value) + ")");
  };
  set("SetAxisEncScaleNum", encoder.encoderNumerator);
  set("SetAxisEncScaleDenom", encoderDenominator);

  const auto encType = encoder.encoderType.value_or(defaultType);
  const auto encBits = encoder.encoderBits.value_or(defaultBits);
  const auto absBits = encoder.encoderAbsBits.value_or(defaultAbsBits);
  if (encBits > 64 || absBits > ECMC_ENC_MAX_ABS_BITS)
    throw std::runtime_error("Encoder register or absolute width exceeds core limit");
  set("SetAxisEncBits", encBits);
  if (encType > 1 || absBits > encBits || (encType == 1 && absBits == 0))
    throw std::runtime_error("Invalid encoder type or absolute bit count");
  if (encoder.encoderOffset && !std::isfinite(*encoder.encoderOffset))
    throw std::runtime_error("Invalid encoder offset");
  set("SetAxisEncType", encType);
  if (configureSource) set("SetAxisEncSourceType", source);
  set("SetAxisEncAbsBits", absBits);
  if (encType == 1) set("SetAxisEncEnableRefAtHome", 0);
  set("SetAxisEncOffset", encoder.encoderOffset.value_or(0));
  const auto filter = [&](const std::optional<EncoderFilterConfig> &config,
                          const std::string &kind, int fallback) {
    if (!config) return;
    auto size = config->size.value_or(fallback);
    if (config->size.ms) size = std::max(1, size);
    if (size < 1) throw std::runtime_error("Invalid encoder filter size");
    set("SetAxisEnc" + kind + "FilterSize", size);
    set("SetAxisEnc" + kind + "FilterEnable", config->enable);
  };
  filter(encoder.encoderVelocityFilter, "Vel", 100);
  filter(encoder.encoderPositionFilter, "Pos", 10);
  if (encoder.encoderDelay) {
    const auto &delay = *encoder.encoderDelay;
    if (delay.cycles.has_value() == delay.ms.has_value())
      throw std::runtime_error("Specify exactly one encoder delay time or timeMs");
    if (delay.ms && (!std::isfinite(mcuFrequency) || mcuFrequency <= 0))
      throw std::runtime_error("Invalid sample rate for encoder delay");
    const double cycles = delay.cycles ? *delay.cycles : *delay.ms * mcuFrequency / 1000.0;
    if (!std::isfinite(cycles) || cycles < 0)
      throw std::runtime_error("Invalid encoder delay cycles");
    commands.push_back("Cfg.SetAxisEncDelayCyclesAndEnable(" + id + "," +
      number(cycles) + "," + (delay.enable ? "1" : "0") + ")");
  }
  if (encoder.encoderAllowOverUnderFlow)
    set("SetAxisEncAllowOverUnderFlow", *encoder.encoderAllowOverUnderFlow);
}
// Partial offline fragment only. Not executable as a complete physical axis:
// home, interlocks, monitoring and motion limits require separate configuration.
inline std::vector<std::string> planPhysicalAxisParameters(const PhysicalAxis &axis,
    const Topology &topology, const HardwareCatalog &hardware,
    const AxisProfileCatalog &profiles, const MotorCatalog &motors = {}) {
  System system;
  system.topology = topology;
  system.axes.emplace_back(axis);
  const auto error = validate(system);
  if (!error.empty()) throw std::runtime_error(error);
  auto resolved = resolvePhysicalAxis(axis, topology, hardware, profiles);
  const auto address = resolveDevice(indexDevices(topology), axis.device);
  const auto master = std::find_if(topology.begin(), topology.end(),
    [&address](const Master &m) { return m.id == address.master; });
  const auto &profile = profiles.at(master->slaves.at(address.position).profile);
  const auto &slave = master->slaves.at(address.position);
  const MotorProfile *motor = nullptr;
  const auto bindings = motorBindings(slave);
  // Physical-axis planning currently selects drive channel 1.
  const auto binding = bindings.find(1);
  if (binding != bindings.end() && !motors.empty()) {
    const auto found = motors.find(binding->second);
    if (found == motors.end()) throw std::runtime_error("Unknown motor profile: " + binding->second);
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
  std::vector<std::string> commands{planAxisCreation(axis, true, profile.ds402 ? 1 : 0)};
  const auto link = [&](const std::string &path, const std::string &object) {
    commands.push_back("Cfg.LinkEcEntryToObject(" + path + ",ax" + id + "." + object + ")");
  };
  const auto set = [&](const std::string &command, double value) {
    commands.push_back("Cfg." + command + "(" + id + "," + number(value) + ")");
  };
  link(resolved.enable, "drv.control");
  link(resolved.enabled, "drv.status");
  link(resolved.setpoint, profile.csp ? "drv.position" : "drv.velocity");
  if (!profile.ds402) link(resolved.reduceTorque, "drv.reducetorque");
  appendEncoderLinks(commands, axis, id, resolved.position, topology, hardware);
  link(resolved.forward, "mon.highlim");
  link(resolved.backward, "mon.lowlim");
  set("SetAxisLimitSwitchFwdPLCOverride", 0);
  set("SetAxisLimitSwitchBwdPLCOverride", 0);
  if (axis.forwardPolarity) set("SetAxisMonLimitFwdPolarity", *axis.forwardPolarity);
  if (axis.backwardPolarity) set("SetAxisMonLimitBwdPolarity", *axis.backwardPolarity);
  if (axis.latchLimit) set("SetAxisMonLatchLimit", *axis.latchLimit);
  if (!resolved.home.empty()) {
    link(resolved.home, "mon.homesensor");
    set("SetAxisHomeSwitchEnable", 1);
    if (axis.homePolarity) set("SetAxisMonHomeSwitchPolarity", *axis.homePolarity);
  } else if (axis.homePolarity) throw std::runtime_error("Home polarity requires home input mapping");
  if (!resolved.interlock.empty()) {
    link(resolved.interlock, "mon.extinterlock");
    if (axis.interlockPolarity) set("SetAxisMonExtHWInterlockPolarity", *axis.interlockPolarity);
  } else if (axis.interlockPolarity) throw std::runtime_error("Interlock polarity requires interlock input mapping");
  set("SetAxisDrvScaleNum", axis.driveNumerator);
  set("SetAxisDrvScaleDenom", driveDenominator);
  appendEncoderSettings(commands, axis, id, encoderDenominator, profile.encoderBits,
      profile.encoderType, profile.encoderAbsBits, profile.encoderSource);
  if (!profile.ds402) set("SetAxisDrvReduceTorqueEnable", axis.reduceTorqueEnable.value_or(profile.reduceTorqueEnable) ? 1 : 0);
  set("SetAxisCntrlKp", axis.kp);
  set("SetAxisCntrlKi", axis.ki);
  set("SetAxisCntrlKd", axis.kd);
  const auto trajectory = planTrajectory(axis);
  commands.insert(commands.end(), trajectory.begin(), trajectory.end());
  const auto limits = planSoftLimits(axis);
  commands.insert(commands.end(), limits.begin(), limits.end());
  const auto monitoring = planMonitoring(axis);
  commands.insert(commands.end(), monitoring.begin(), monitoring.end());
  const auto homing = planHoming(axis);
  commands.insert(commands.end(), homing.begin(), homing.end());
  if (axis.additionalEncoders.size() >= ECMC_MAX_ENCODERS)
    throw std::runtime_error("Too many encoders");
  // initEncoders copies positions once in index order. A reference cycle
  // has no independent source, even if every individual index is valid.
  const auto count = axis.additionalEncoders.size() + 1;
  for (size_t start = 1; start <= count; ++start) {
    size_t index = start;
    for (size_t hops = 0; ; ++hops) {
      if (hops >= count) throw std::runtime_error("Cyclic encoder startup reference");
      const auto &encoder = index == 1 ? static_cast<const EncoderConfig &>(axis)
                                       : axis.additionalEncoders.at(index - 2);
      const int ref = encoder.encoderRefAtStartup.value_or(-1);
      if (ref == -1) break;
      if (ref < 1 || static_cast<size_t>(ref) > count)
        throw std::runtime_error("Invalid encoder startup reference");
      index = static_cast<size_t>(ref);
    }
  }
  const auto encoderOptions = [&](const EncoderConfig &encoder, unsigned encoderIndex) {
    if (encoder.encoderRefAtStartup)
      set("SetAxisEncRefToOtherEncAtStartup", *encoder.encoderRefAtStartup);
    if (encoder.encoderRefAtHome) {
      if (*encoder.encoderRefAtHome < -1 || *encoder.encoderRefAtHome > 1)
        throw std::runtime_error("Invalid encoder homing reference enable");
      set("SetAxisEncEnableRefAtHome", *encoder.encoderRefAtHome);
    }
    if (encoder.encoderMaxDiff) {
      if (!std::isfinite(*encoder.encoderMaxDiff) || *encoder.encoderMaxDiff < 0)
        throw std::runtime_error("Invalid maximum encoder difference");
      set("SetAxisEncMaxDiffToPrimEnc", *encoder.encoderMaxDiff);
    }
    if (encoder.encoderPrimary.value_or(false)) set("SelectAxisEncPrimary", encoderIndex);
    if (encoder.encoderCspDrive.value_or(false)) set("SelectAxisEncCSPDrv", encoderIndex);
  };
  encoderOptions(axis, 1);
  if (!axis.additionalEncoders.empty()) {
    const auto index = indexPdos(topology, hardware);
    unsigned encoderIndex = 1;
    for (const auto &encoder : axis.additionalEncoders) {
      if (!encoder.encoderPosition || !encoder.encoderDenominator ||
          !encoder.encoderBits || !encoder.encoderType ||
          !std::isfinite(*encoder.encoderDenominator) || *encoder.encoderDenominator == 0 ||
          !std::isfinite(encoder.encoderNumerator) || encoder.encoderNumerator == 0)
        throw std::runtime_error("Additional encoder requires position, scaling, bits and type");
      const auto position = resolveEncoderPosition(index, *encoder.encoderPosition);
      if (!*encoder.encoderBits || *encoder.encoderBits > integerPdoWidth(position.entry.type))
        throw std::runtime_error("Additional encoder bits outside PDO width");
      commands.push_back("Cfg.AddAxisEnc(" + id + ")");
      set("SelectAxisEncConfig", ++encoderIndex);
      appendEncoderLinks(commands, encoder, id, position.path(), topology, hardware);
      appendEncoderSettings(commands, encoder, id, *encoder.encoderDenominator,
        *encoder.encoderBits, *encoder.encoderType, 0, 0, false);
      encoderOptions(encoder, encoderIndex);
      if (encoder.encoderHoming) {
        AxisConfig homingAxis = axis;
        homingAxis.homing = encoder.encoderHoming;
        const auto homing = planHoming(homingAxis);
        commands.insert(commands.end(), homing.begin(), homing.end());
      }
    }
    set("SelectAxisEncConfig", 1);
  }
  return commands;
}
}
