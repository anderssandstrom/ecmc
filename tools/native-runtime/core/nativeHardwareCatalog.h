#pragma once
#include "nativeYamlConfig.h"
#include <cstdint>
#include <map>
#include <filesystem>
#include <algorithm>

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
// Transitional adapter for individual descriptions. Reject features that the
// existing flat planner cannot yet represent rather than silently dropping them.
inline HardwareCatalog parseIndividualHardware(const YAML::Node &root) {
  checkKeys(root, {"version", "type", "vendor", "product", "portWiringCheck", "syncManagers"});
  if (root["version"].as<int>() != 1) throw std::runtime_error("Unsupported catalog version");
  const auto groups = root["syncManagers"];
  if (!groups.IsSequence() || groups.size() > 1)
    throw std::runtime_error("Expected at most one supported sync manager");
  YAML::Node flat, profile, entries(YAML::NodeType::Sequence);
  flat["version"] = 1;
  profile["vendor"] = root["vendor"];
  profile["product"] = root["product"];
  if (root["portWiringCheck"]) profile["portWiringCheck"] = root["portWiringCheck"];
  for (const auto &group : groups) {
    checkKeys(group, {"id", "direction", "entries"});
    profile["syncManager"] = group["id"];
    profile["direction"] = group["direction"];
    if (!group["entries"].IsSequence()) throw std::runtime_error("Expected entries sequence");
    for (const auto &entry : group["entries"]) {
      checkKeys(entry, {"name", "aliases", "pdo", "index", "subindex", "type"});
      const auto aliases = entry["aliases"];
      if (!aliases.IsSequence() || aliases.size() != 1)
        throw std::runtime_error("Expected exactly one supported PDO alias");
      YAML::Node p;
      for (const auto *key : {"name", "pdo", "index", "subindex", "type"}) p[key] = entry[key];
      p["alias"] = aliases[0];
      entries.push_back(p);
    }
  }
  profile["entries"] = entries;
  flat["profiles"][root["type"].as<std::string>()] = profile;
  return parseCatalog(flat);
}
inline HardwareCatalog loadCatalogFile(const std::string &path) {
  const auto docs = YAML::LoadAllFromFile(path);
  if (docs.size() != 1) throw std::runtime_error("Expected one catalog document");
  return docs.front()["type"] ? parseIndividualHardware(docs.front()) : parseCatalog(docs.front());
}
inline HardwareCatalog loadCatalog(const std::string &path) {
  namespace fs = std::filesystem;
  if (!fs::is_directory(path)) return loadCatalogFile(path);
  std::vector<fs::path> files;
  for (const auto &entry : fs::directory_iterator(path)) {
    if (entry.is_regular_file() &&
        (entry.path().extension() == ".yaml" || entry.path().extension() == ".yml"))
      files.push_back(entry.path());
  }
  std::sort(files.begin(), files.end());
  if (files.empty()) throw std::runtime_error("Empty hardware catalog directory");
  HardwareCatalog result;
  for (const auto &file : files) {
    for (const auto &item : loadCatalogFile(file.string())) {
      if (!result.emplace(item.first, item.second).second)
        throw std::runtime_error("Duplicate hardware profile: " + item.first);
    }
  }
  return result;
}
inline void validateProfiles(const Topology &topology, const HardwareCatalog &catalog) {
  indexDevices(topology);
  for (const auto &master : topology)
    for (const auto &slave : master.slaves)
      if (!catalog.count(slave.profile)) throw std::runtime_error("Unknown hardware profile: " + slave.profile);
}
}
