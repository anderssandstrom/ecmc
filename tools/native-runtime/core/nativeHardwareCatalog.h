#pragma once
#include "nativeYamlConfig.h"
#include <cstdint>
#include <map>

namespace ecmcNativeConfig {
struct PdoEntry {
  std::string name, alias;
  unsigned pdo, index, subindex;
  std::string type;
};
struct HardwareProfile {
  uint32_t vendor, product;
  bool portWiringCheck = false;
  std::string direction;
  unsigned syncManager = 0;
  std::vector<PdoEntry> entries;
};
using HardwareCatalog = std::map<std::string, HardwareProfile>;
inline unsigned bounded(const YAML::Node &node, unsigned max) {
  const auto value = node.as<unsigned>();
  if (value > max) throw std::runtime_error("Hardware field out of range");
  return value;
}
inline HardwareCatalog parseCatalog(const YAML::Node &root) {
  checkKeys(root, {"version", "profiles"});
  if (root["version"].as<int>() != 1) throw std::runtime_error("Unsupported catalog version");
  const auto profiles = root["profiles"];
  if (!profiles.IsMap()) throw std::runtime_error("Expected profiles mapping");
  HardwareCatalog catalog;
  for (const auto &item : profiles) {
    const auto name = item.first.as<std::string>();
    const auto node = item.second;
    checkKeys(node, {"vendor", "product", "portWiringCheck", "direction", "syncManager", "entries"});
    HardwareProfile profile{node["vendor"].as<uint32_t>(), node["product"].as<uint32_t>()};
    if (node["portWiringCheck"]) profile.portWiringCheck = node["portWiringCheck"].as<bool>();
    const auto entries = node["entries"];
    if (!entries.IsSequence()) throw std::runtime_error("Expected entries sequence");
    if (node["direction"]) profile.direction = node["direction"].as<std::string>();
    if (node["syncManager"]) profile.syncManager = bounded(node["syncManager"], 15);
    if (entries.size() && ((profile.direction != "input" && profile.direction != "output") || !node["syncManager"]))
      throw std::runtime_error("PDO direction and syncManager required");
    std::set<std::string> names;
    for (const auto &entry : entries) {
      checkKeys(entry, {"name", "alias", "pdo", "index", "subindex", "type"});
      PdoEntry p{entry["name"].as<std::string>(), entry["alias"].as<std::string>(),
        bounded(entry["pdo"], 65535), bounded(entry["index"], 65535),
        bounded(entry["subindex"], 255), entry["type"].as<std::string>()};
      if (p.name.empty() || p.alias.empty() || !names.insert(p.name).second || !names.insert(p.alias).second)
        throw std::runtime_error("Invalid or duplicate PDO name/alias");
      if (p.type != "B1") throw std::runtime_error("Unsupported native PDO type");
      profile.entries.push_back(std::move(p));
    }
    if (name.empty() || !catalog.emplace(name, std::move(profile)).second)
      throw std::runtime_error("Invalid or duplicate profile name");
  }
  return catalog;
}
inline HardwareCatalog loadCatalog(const std::string &path) {
  const auto docs = YAML::LoadAllFromFile(path);
  if (docs.size() != 1) throw std::runtime_error("Expected one catalog document");
  return parseCatalog(docs.front());
}
inline void validateProfiles(const Topology &topology, const HardwareCatalog &catalog) {
  indexDevices(topology);
  for (const auto &master : topology)
    for (const auto &slave : master.slaves)
      if (!catalog.count(slave.profile)) throw std::runtime_error("Unknown hardware profile: " + slave.profile);
}
}
