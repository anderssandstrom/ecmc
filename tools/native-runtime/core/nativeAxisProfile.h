#pragma once
#include "nativePdoIndex.h"
#include "sharedHardwareProfile.h"

namespace ecmcNativeConfig {
struct AxisBitMapping {
  std::string entry;
  unsigned bit;
};
struct StepperAxisProfile {
  std::string name, hardwareType;
  std::string control, status, setpoint;
  unsigned enableBit, enabledBit, reduceTorqueBit;
  std::string encoderPosition, encoderControl, encoderStatus;
  unsigned encoderBits;
  AxisBitMapping forward, backward;
  std::optional<double> driveDenominator, encoderDenominator;
  unsigned encoderType = 0, encoderSource = 0, encoderAbsBits = 0;
  bool reduceTorqueEnable = false;
  std::optional<AxisBitMapping> home, interlock;
  bool ds402 = false, csp = false;
};
inline StepperAxisProfile parseStepperAxisProfile(const YAML::Node &root) {
  checkKeys(root, {"version", "name", "hardwareType", "drive", "encoder", "limits"});
  if (root["version"].as<int>() != 1)
    throw std::runtime_error("Unsupported axis profile version");
  const auto drive = root["drive"], encoder = root["encoder"], limits = root["limits"];
  checkKeys(drive, {"type", "control", "status", "setpoint", "enableBit", "enabledBit", "reduceTorqueBit", "denominator"});
  checkKeys(encoder, {"position", "control", "status", "bits", "denominator"});
  checkKeys(limits, {"forward", "backward"});
  if (drive["type"].as<std::string>() != "stepper")
    throw std::runtime_error("Unsupported axis drive type");
  const auto entry = [](const YAML::Node &node) {
    auto name = node.as<std::string>();
    if (!validEntryName(name)) throw std::runtime_error("Invalid axis PDO name");
    return name;
  };
  const auto bitMapping = [&entry](const YAML::Node &node) {
    checkKeys(node, {"entry", "bit"});
    return AxisBitMapping{entry(node["entry"]), bounded(node["bit"], 15)};
  };
  StepperAxisProfile profile{
    root["name"].as<std::string>(), root["hardwareType"].as<std::string>(),
    entry(drive["control"]), entry(drive["status"]), entry(drive["setpoint"]),
    bounded(drive["enableBit"], 15), bounded(drive["enabledBit"], 15),
    bounded(drive["reduceTorqueBit"], 15),
    entry(encoder["position"]), entry(encoder["control"]), entry(encoder["status"]),
    bounded(encoder["bits"], 16), bitMapping(limits["forward"]), bitMapping(limits["backward"])};
  const auto denominator = [](const YAML::Node &node) -> std::optional<double> {
    if (!node) return std::nullopt;
    const auto value = node.as<double>();
    if (!std::isfinite(value) || value == 0)
      throw std::runtime_error("Invalid hardware scaling denominator");
    return value;
  };
  profile.driveDenominator = denominator(drive["denominator"]);
  profile.encoderDenominator = denominator(encoder["denominator"]);
  if (profile.name.empty() || profile.hardwareType != "EL7041" ||
      profile.encoderBits == 0 || profile.enableBit == profile.reduceTorqueBit ||
      (profile.forward.entry == profile.backward.entry && profile.forward.bit == profile.backward.bit))
    throw std::runtime_error("Invalid EL7041 axis profile");
  return profile;
}
struct ResolvedStepperAxis {
  std::string control, status, setpoint, position, encoderControl, encoderStatus;
  std::string enable, enabled, reduceTorque, forward, backward;
  std::string home, interlock;
};
inline ResolvedStepperAxis resolveStepperAxis(const StepperAxisProfile &profile,
    const Topology &topology, const HardwareCatalog &catalog, const std::string &device,
    const PhysicalAxis *axis = nullptr) {
  const auto devices = indexDevices(topology);
  const auto address = resolveDevice(devices, device);
  const auto master = std::find_if(topology.begin(), topology.end(),
    [&address](const Master &m) { return m.id == address.master; });
  if (master->slaves.at(address.position).profile != profile.hardwareType)
    throw std::runtime_error("Axis profile hardware mismatch: " + device);
  const auto index = indexPdos(topology, catalog);
  const auto pdo = [&](const std::string &name, const std::string &direction,
                       const std::string &type) {
    return resolvePdo(index, device, name, direction, type).path();
  };
  const auto bit = [](const std::string &path, unsigned index) {
    if (index >= 16) throw std::runtime_error("Axis bit outside PDO width");
    return path + "." + std::to_string(index);
  };
  const auto mapped = [&](const std::optional<std::string> &overridePath,
                          const std::string &name, const std::string &direction,
                          const std::string &type) {
    return overridePath ? resolvePdoPath(index, *overridePath, direction, type)
                        : pdo(name, direction, type);
  };
  const HardwareConfig defaults{};
  const auto &cfg = axis ? static_cast<const HardwareConfig &>(*axis) : defaults;
  if (cfg.csp != profile.csp || (cfg.driveType && *cfg.driveType != unsigned(profile.ds402)))
    throw std::runtime_error("Axis mode or drive type conflicts with hardware profile");
  if (profile.ds402 && (cfg.enableBit || cfg.enabledBit || cfg.reduceTorqueBit || cfg.reduceTorqueEnable))
    throw std::runtime_error("Stepper bit settings unsupported on DS402 drive");
  if (profile.ds402 && (!cfg.forwardInput || !cfg.backwardInput))
    throw std::runtime_error("Explicit forward and backward limits required for this DS402 profile");
  const auto control = mapped(cfg.driveControl, profile.control, "output", "U16");
  const auto status = mapped(cfg.driveStatus, profile.status, "input", "U16");
  const auto digital = [&](const std::optional<std::string> &overridePath,
                           const std::optional<AxisBitMapping> &mapping) {
    if (overridePath) return resolveDigitalInput(index, *overridePath);
    return mapping ? bit(pdo(mapping->entry, "input", "U16"), mapping->bit) : std::string{};
  };
  const auto position = resolveEncoderPosition(index, cfg.encoderPosition.value_or(
    "ec" + std::to_string(address.master) + ".s" +
    std::to_string(address.position) + "." + profile.encoderPosition));
  const auto bits = cfg.encoderBits.value_or(profile.encoderBits);
  if (!bits || bits > integerPdoWidth(position.entry.type))
    throw std::runtime_error("Encoder bits outside PDO width");
  return {control, status, mapped(cfg.driveSetpoint, profile.setpoint, "output", profile.ds402 ? "S32" : "S16"),
    position.path(),
    "", "",
    profile.ds402 ? control : bit(control, cfg.enableBit.value_or(profile.enableBit)),
    profile.ds402 ? status : bit(status, cfg.enabledBit.value_or(profile.enabledBit)),
    profile.ds402 ? std::string{} : bit(control, cfg.reduceTorqueBit.value_or(profile.reduceTorqueBit)),
    digital(cfg.forwardInput, profile.forward),
    digital(cfg.backwardInput, profile.backward),
    digital(cfg.homeInput, profile.home),
    digital(cfg.interlockInput, profile.interlock)};
}
// The hardware script determines the mode. The axis must agree with it.
inline StepperAxisProfile resolveSharedAxisProfile(const std::string &directory,
    const std::string &type, bool csp = false) {
  const hwProfile::Fields caps{};
  const auto mode = csp ? "CSP" : "CSV";
  const auto drive = hwProfile::resolve(directory,type,type,0,0,1,"drive",mode,"openloop",false,caps);
  const auto encoder = hwProfile::resolve(directory,type,type,0,0,1,"encoder",mode,"openloop",false,caps);
  const bool ds402 = drive.at("TYPE") == "1";
  // Qualify supported drive classes/modes, not a list of terminal part numbers.
  if (ds402 ? !csp : csp || drive.at("TYPE") != "0")
    throw std::runtime_error("Unsupported native drive profile: " + type);
  hwProfile::Fields input;
  if (!ds402) input = hwProfile::resolve(directory,type,type,0,0,1,"input",mode,"openloop",false,caps);
  const auto entry = [](const std::string &path) {
    const std::string prefix = "ec0.s0.";
    if (path.compare(0,prefix.size(),prefix) != 0)
      throw std::runtime_error("Unexpected shared profile PDO path");
    return path.substr(prefix.size());
  };
  const auto limit = [&entry](const std::string &path) {
    const auto value = entry(path);
    const auto dot = value.rfind('.');
    if (dot == std::string::npos) throw std::runtime_error("Missing limit bit");
    return AxisBitMapping{value.substr(0,dot),static_cast<unsigned>(std::stoul(value.substr(dot+1)))};
  };
  StepperAxisProfile result{};
  result.name = result.hardwareType = type;
  result.ds402 = ds402;
  result.csp = csp;
  result.control = entry(drive.at("CONTROL"));
  result.status = entry(drive.at("STATUS"));
  result.setpoint = entry(drive.at("SETPOINT"));
  result.encoderPosition = entry(encoder.at("POSITION"));
  result.encoderBits = std::stoul(encoder.at("BITS"));
  if (!ds402) {
    result.enableBit = std::stoul(drive.at("ENABLE"));
    result.enabledBit = std::stoul(drive.at("ENABLED"));
    result.reduceTorqueBit = std::stoul(drive.at("REDUCE_TORQUE"));
    result.forward = limit(input.at("FORWARD"));
    result.backward = limit(input.at("BACKWARD"));
  }
  const auto optionalUnsigned = [](const hwProfile::Fields &fields, const std::string &key) {
    const auto found = fields.find(key);
    return found == fields.end() ? 0u : static_cast<unsigned>(std::stoul(found->second));
  };
  if (input.count("HOME")) result.home = limit(input.at("HOME"));
  if (input.count("INTERLOCK")) result.interlock = limit(input.at("INTERLOCK"));
  result.encoderType = optionalUnsigned(encoder, "TYPE");
  result.encoderSource = optionalUnsigned(encoder, "SOURCE");
  result.encoderAbsBits = optionalUnsigned(encoder, "ABS_BITS");
  result.reduceTorqueEnable = optionalUnsigned(drive, "REDUCE_TORQUE_ENABLE") != 0;
  result.driveDenominator = std::stod(drive.at("DENOM"));
  result.encoderDenominator = std::stod(encoder.at("DENOM"));
  return result;
}
using AxisProfileCatalog = std::map<std::string, StepperAxisProfile>;
inline ResolvedStepperAxis resolvePhysicalAxis(const PhysicalAxis &axis,
    const Topology &topology, const HardwareCatalog &hardware,
    const AxisProfileCatalog &profiles) {
  const auto address = resolveDevice(indexDevices(topology), axis.device);
  const auto master = std::find_if(topology.begin(), topology.end(),
    [&address](const Master &m) { return m.id == address.master; });
  const auto &type = master->slaves.at(address.position).profile;
  const auto profile = profiles.find(type);
  if (profile == profiles.end())
    throw std::runtime_error("No default axis mapping for " + type);
  return resolveStepperAxis(profile->second, topology, hardware, axis.device, &axis);
}
}
