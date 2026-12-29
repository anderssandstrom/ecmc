#pragma once
#include "nativePdoIndex.h"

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
};
inline StepperAxisProfile parseStepperAxisProfile(const YAML::Node &root) {
  checkKeys(root, {"version", "name", "hardwareType", "drive", "encoder", "limits"});
  if (root["version"].as<int>() != 1)
    throw std::runtime_error("Unsupported axis profile version");
  const auto drive = root["drive"], encoder = root["encoder"], limits = root["limits"];
  checkKeys(drive, {"type", "control", "status", "setpoint", "enableBit", "enabledBit", "reduceTorqueBit"});
  checkKeys(encoder, {"position", "control", "status", "bits"});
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
  if (profile.name.empty() || profile.hardwareType != "EL7041" ||
      profile.encoderBits == 0 || profile.enableBit == profile.reduceTorqueBit ||
      (profile.forward.entry == profile.backward.entry && profile.forward.bit == profile.backward.bit))
    throw std::runtime_error("Invalid EL7041 axis profile");
  return profile;
}
}
