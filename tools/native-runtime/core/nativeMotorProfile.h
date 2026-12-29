#pragma once
#include "nativeHardwareCatalog.h"
#include <optional>
#include <cmath>

namespace ecmcNativeConfig {
struct MotorSdo {
  unsigned index, subindex, value;
};
struct MotorProfile {
  std::string name, hardwareType;
  std::vector<MotorSdo> sdo;
  std::optional<double> driveDenominator, encoderDenominator;
};
inline MotorProfile parseMotorProfile(const YAML::Node &root) {
  checkKeys(root, {"version", "name", "hardwareType", "sdo", "driveDenominator", "encoderDenominator"});
  if (root["version"].as<int>() != 1)
    throw std::runtime_error("Unsupported motor profile version");
  MotorProfile profile{root["name"].as<std::string>(), root["hardwareType"].as<std::string>(), {}};
  if (profile.name.empty() || profile.hardwareType.empty())
    throw std::runtime_error("Missing motor profile identity");
  const auto denominator = [](const YAML::Node &node) -> std::optional<double> {
    if (!node) return std::nullopt;
    const auto value = node.as<double>();
    if (!std::isfinite(value) || value == 0)
      throw std::runtime_error("Invalid motor scaling denominator");
    return value;
  };
  profile.driveDenominator = denominator(root["driveDenominator"]);
  profile.encoderDenominator = denominator(root["encoderDenominator"]);
  const auto entries = root["sdo"];
  if (!entries.IsSequence() || !entries.size())
    throw std::runtime_error("Expected nonempty motor SDO sequence");
  std::set<std::pair<unsigned, unsigned>> addresses;
  for (const auto &entry : entries) {
    checkKeys(entry, {"index", "subindex", "type", "value"});
    if (entry["type"].as<std::string>() != "U16")
      throw std::runtime_error("Unsupported motor SDO type");
    MotorSdo sdo{bounded(entry["index"], 65535), bounded(entry["subindex"], 255),
                 bounded(entry["value"], 65535)};
    if (!sdo.index || !addresses.emplace(sdo.index, sdo.subindex).second)
      throw std::runtime_error("Invalid or duplicate motor SDO address");
    profile.sdo.push_back(sdo);
  }
  return profile;
}
inline MotorProfile loadMotorProfile(const std::string &path) {
  const auto docs = YAML::LoadAllFromFile(path);
  if (docs.size() != 1) throw std::runtime_error("Expected one motor profile document");
  return parseMotorProfile(docs.front());
}
inline void validateMotorCompatibility(const MotorProfile &profile, const Slave &slave) {
  if (profile.hardwareType != slave.profile)
    throw std::runtime_error("Motor profile hardware mismatch: " + slave.name);
}
using MotorCatalog = std::map<std::string, MotorProfile>;
inline MotorCatalog loadMotorCatalog(const std::string &path) {
  namespace fs = std::filesystem;
  std::vector<fs::path> files;
  if (fs::is_directory(path)) {
    for (const auto &entry : fs::directory_iterator(path))
      if (entry.is_regular_file() &&
          (entry.path().extension() == ".yaml" || entry.path().extension() == ".yml"))
        files.push_back(entry.path());
  } else {
    files.emplace_back(path);
  }
  std::sort(files.begin(), files.end());
  if (files.empty()) throw std::runtime_error("Empty motor catalog");
  MotorCatalog result;
  for (const auto &file : files) {
    auto profile = loadMotorProfile(file.string());
    const auto name = profile.name;
    if (!result.emplace(name, std::move(profile)).second)
      throw std::runtime_error("Duplicate motor profile: " + name);
  }
  return result;
}
inline void validateMotorBindings(const Topology &topology, const MotorCatalog &motors) {
  indexDevices(topology);
  for (const auto &master : topology)
    for (const auto &slave : master.slaves) {
      if (slave.motorProfile.empty()) continue;
      const auto found = motors.find(slave.motorProfile);
      if (found == motors.end())
        throw std::runtime_error("Unknown motor profile: " + slave.motorProfile);
      if (found->second.name != slave.motorProfile)
        throw std::runtime_error("Motor profile identity mismatch");
      validateMotorCompatibility(found->second, slave);
    }
}
}
