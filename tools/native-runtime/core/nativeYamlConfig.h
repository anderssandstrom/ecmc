#pragma once
#include "nativeSystemConfig.h"
#include <yaml-cpp/yaml.h>
#include <algorithm>
#include <initializer_list>
#include <stdexcept>

namespace ecmcNativeConfig {
inline void checkKeys(const YAML::Node &node,
                      std::initializer_list<std::string> allowed) {
  if (!node.IsMap()) throw std::runtime_error("Expected mapping");
  std::set<std::string> seen;
  for (const auto &entry : node) {
    const auto key = entry.first.as<std::string>();
    if (!seen.insert(key).second) throw std::runtime_error("Duplicate key: " + key);
    if (std::find(allowed.begin(), allowed.end(), key) == allowed.end())
      throw std::runtime_error("Unknown key: " + key);
  }
}
inline System loadYaml(const std::string &path) {
  const auto documents = YAML::LoadAllFromFile(path);
  if (documents.size() != 1) throw std::runtime_error("Expected one YAML document");
  const auto root = documents.front();
  checkKeys(root, {"version", "axes"});
  if (root["version"].as<int>() != 1) throw std::runtime_error("Unsupported configuration version");
  const auto list = root["axes"];
  if (!list.IsSequence()) throw std::runtime_error("Expected axes sequence");
  System system;
  for (const auto &axis : list) {
    checkKeys(axis, {"id", "type", "trajectory"});
    if (axis["type"].as<std::string>() != "virtual")
      throw std::runtime_error("Only virtual axes supported");
    const auto trajectory = axis["trajectory"];
    checkKeys(trajectory, {"velocity", "acceleration", "deceleration"});
    system.axes.push_back({axis["id"].as<int>(), trajectory["velocity"].as<double>(),
      trajectory["acceleration"].as<double>(), trajectory["deceleration"].as<double>()});
  }
  const auto error = validate(system);
  if (!error.empty()) throw std::runtime_error(error);
  return system;
}
}
