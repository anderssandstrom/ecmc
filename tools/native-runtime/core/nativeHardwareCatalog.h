#pragma once
#include "nativeYamlConfig.h"
#include <cstdint>
#include <map>
#include <filesystem>
#include <algorithm>
#include <utility>

namespace ecmcNativeConfig {
struct PdoEntry {
  std::string name, alias;
  unsigned pdo, index, subindex;
  std::string type;
  std::string direction;
  unsigned syncManager = 0;
  std::vector<std::string> extraAliases;
  bool updateInRealtime = true;
};
struct StartupSdo {
  unsigned index, subindex, bytes;
  // Empty value requests the configured cycle period in nanoseconds.
  std::optional<uint32_t> value;
};
// A typed time value, not an arbitrary expression or hardware-specific formula.
enum class TimingBase { Constant, Cycle, HalfCycle };
struct TimingNs {
  TimingBase base = TimingBase::Constant;
  int32_t offsetNs = 0;
};
struct EndpointTimingOverride {
  int32_t cycleOffset;
  TimingNs eventOffsetNs;
  unsigned uncertaintyNs;
};
struct EndpointTiming {
  std::optional<unsigned> source;
  std::optional<EndpointTimingOverride> overrideTiming;
  std::optional<unsigned> updateDivisor;
};
using SdoAddress = std::pair<unsigned, unsigned>;
struct StartupU32SumCheck {
  SdoAddress first, second;
  unsigned maxEach, maxSum;
};
struct StartupConfig {
  bool resetRequired = false;
  std::optional<unsigned> dcAssignActivate;
  std::optional<std::pair<unsigned, unsigned>> watchdog;
  unsigned delaySeconds = 0;
  std::vector<StartupSdo> immediateSdo, queuedSdo;
  // Version-1 default preserves existing cycle / half-cycle DC plans.
  // sync1Cycle follows the shared EcSlaveConfigDC argument (EtherLab SYNC1 offset).
  TimingNs sync0Cycle{TimingBase::Cycle, 0}, sync0Shift{TimingBase::HalfCycle, 0};
  TimingNs sync1Cycle{}, sync1Shift{};
  std::map<unsigned, EndpointTiming> timing;
  std::vector<StartupU32SumCheck> u32SumChecks;
};
struct MotorSdoRule {
  unsigned index, subindex, bytes;
  uint32_t minimum = 0;
  std::optional<std::pair<unsigned, unsigned>> maxFrom;
};
struct MotorSettings {
  bool allowReset = false;
  std::vector<MotorSdoRule> requiredSdo;
};
struct HardwareProfile {
  uint32_t vendor, product;
  bool portWiringCheck = false;
  bool requiresSdoSettings = false;
  std::string direction;
  unsigned syncManager = 0;
  std::vector<PdoEntry> entries;
  std::optional<StartupConfig> startup;
  std::optional<MotorSettings> motorSettings;
  bool offlineOnly = false;
  std::vector<unsigned> requiredSdoChannels;
  std::map<unsigned, MotorSettings> motorSettingsByChannel;
};
inline std::vector<unsigned> sdoChannels(const HardwareProfile &profile) {
  if (profile.requiresSdoSettings) return {1}; // Legacy single-channel schema.
  return profile.requiredSdoChannels;
}
inline const MotorSettings *motorPolicy(const HardwareProfile &profile, unsigned channel) {
  if (channel == 1 && profile.motorSettings) return &*profile.motorSettings;
  const auto found = profile.motorSettingsByChannel.find(channel);
  return found == profile.motorSettingsByChannel.end() ? nullptr : &found->second;
}
// Preserve the existing execution allowlist until the new PDO types have
// been qualified on hardware. Catalog parsing and offline planning can use
// all types recognized by the shared core datatype parser.
inline bool supportedExecutablePdoType(const std::string &type) {
  return type == "B1" || type == "U16" || type == "S16" ||
    type == "U32" || type == "S32" || type == "U64" || type == "S64";
}
inline bool supportedPdoType(const std::string &type) {
  return supportedExecutablePdoType(type) ||
    type == "B2" || type == "B3" || type == "B4" ||
    type == "U8" || type == "S8" || type == "F32" || type == "F64" ||
    type == "S8_TO_U8" || type == "S16_TO_U16" ||
    type == "S32_TO_U32" || type == "S64_TO_U64";
}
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
    checkKeys(node, {"vendor", "product", "portWiringCheck", "offlineOnly", "direction", "syncManager", "entries"});
    HardwareProfile profile{node["vendor"].as<uint32_t>(), node["product"].as<uint32_t>()};
    if (node["portWiringCheck"]) profile.portWiringCheck = node["portWiringCheck"].as<bool>();
    if (node["offlineOnly"]) profile.offlineOnly = node["offlineOnly"].as<bool>();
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
      if (!supportedPdoType(p.type)) throw std::runtime_error("Unsupported native PDO type");
      p.direction = profile.direction;
      p.syncManager = profile.syncManager;
      profile.entries.push_back(std::move(p));
    }
    if (name.empty() || !catalog.emplace(name, std::move(profile)).second)
      throw std::runtime_error("Invalid or duplicate profile name");
  }
  return catalog;
}
inline unsigned unsignedSdoBytes(const std::string &type) {
  const unsigned bytes = type == "U8" ? 1 : type == "U16" ? 2 : type == "U32" ? 4 : 0;
  if (!bytes) throw std::runtime_error("Unsupported unsigned SDO type");
  return bytes;
}
inline uint32_t unsignedSdoMax(unsigned bytes) {
  if (bytes == 1) return 255u;
  if (bytes == 2) return 65535u;
  if (bytes == 4) return std::numeric_limits<uint32_t>::max();
  throw std::runtime_error("Unsupported SDO width");
}
inline MotorSettings parseMotorSettings(const YAML::Node &node) {
  checkKeys(node, {"allowReset", "requiredSdo"});
  MotorSettings result;
  if (node["allowReset"]) result.allowReset = node["allowReset"].as<bool>();
  const auto entries = node["requiredSdo"];
  if (!entries.IsSequence() || !entries.size()) throw std::runtime_error("Missing required motor SDO rules");
  std::set<std::pair<unsigned, unsigned>> addresses;
  for (const auto &entry : entries) {
    checkKeys(entry, {"index", "subindex", "type", "min", "maxFrom"});
    MotorSdoRule rule{bounded(entry["index"], 65535), bounded(entry["subindex"], 255),
                      unsignedSdoBytes(entry["type"].as<std::string>())};
    if (!rule.index || rule.index == 0x1011 || !addresses.emplace(rule.index, rule.subindex).second)
      throw std::runtime_error("Invalid or duplicate motor SDO rule");
    if (entry["min"]) rule.minimum = bounded(entry["min"], unsignedSdoMax(rule.bytes));
    if (entry["maxFrom"]) {
      const auto ref = entry["maxFrom"];
      checkKeys(ref, {"index", "subindex"});
      rule.maxFrom = std::make_pair(bounded(ref["index"], 65535), bounded(ref["subindex"], 255));
    }
    result.requiredSdo.push_back(rule);
  }
  for (const auto &rule : result.requiredSdo) {
    if (rule.maxFrom && (!addresses.count(*rule.maxFrom) ||
        *rule.maxFrom == std::make_pair(rule.index, rule.subindex)))
      throw std::runtime_error("Invalid motor SDO comparison reference");
  }
  return result;
}
inline int32_t signedTimingField(const YAML::Node &node) {
  const auto value = node.as<int64_t>();
  if (value < std::numeric_limits<int32_t>::min() || value > std::numeric_limits<int32_t>::max())
    throw std::runtime_error("Timing field outside signed command range");
  return static_cast<int32_t>(value);
}
inline TimingBase timingBase(const std::string &name) {
  if (name == "cycleNs") return TimingBase::Cycle;
  if (name == "halfCycleNs") return TimingBase::HalfCycle;
  throw std::runtime_error("Unsupported timing base: " + name);
}
inline TimingNs parseTimingNs(const YAML::Node &node) {
  if (node.IsMap()) {
    checkKeys(node, {"base", "offsetNs"});
    return {timingBase(node["base"].as<std::string>()),
            node["offsetNs"] ? signedTimingField(node["offsetNs"]) : 0};
  }
  const auto scalar = node.as<std::string>();
  if (scalar == "cycleNs" || scalar == "halfCycleNs") return {timingBase(scalar), 0};
  return {TimingBase::Constant, signedTimingField(node)};
}
inline int32_t resolveTimingNs(const TimingNs &timing, unsigned period, bool nonnegative = false) {
  int64_t value = timing.offsetNs;
  if (timing.base == TimingBase::Cycle) value += period;
  if (timing.base == TimingBase::HalfCycle) {
    if (period % 2) throw std::runtime_error("DC half-cycle must be an integral number of nanoseconds");
    value += period / 2;
  }
  if ((nonnegative && value < 0) || value < std::numeric_limits<int32_t>::min() ||
      value > std::numeric_limits<int32_t>::max())
    throw std::runtime_error("Resolved timing outside command range");
  return static_cast<int32_t>(value);
}
inline StartupConfig parseStartup(const YAML::Node &node) {
  checkKeys(node, {"resetRequired", "immediateSdo", "queuedSdo", "dc", "watchdog", "delaySeconds", "timing", "u32SumChecks"});
  StartupConfig result;
  if (node["resetRequired"]) result.resetRequired = node["resetRequired"].as<bool>();
  if (node["delaySeconds"]) result.delaySeconds = bounded(node["delaySeconds"], 3600);
  if (node["dc"]) {
    const auto dc = node["dc"];
    checkKeys(dc, {"assignActivate", "sync0CycleNs", "sync0ShiftNs", "sync1CycleNs", "sync1ShiftNs"});
    result.dcAssignActivate = bounded(dc["assignActivate"], 65535);
    if (!*result.dcAssignActivate) throw std::runtime_error("Invalid DC activation");
    if (dc["sync0CycleNs"]) result.sync0Cycle = parseTimingNs(dc["sync0CycleNs"]);
    if (dc["sync0ShiftNs"]) result.sync0Shift = parseTimingNs(dc["sync0ShiftNs"]);
    if (dc["sync1CycleNs"]) result.sync1Cycle = parseTimingNs(dc["sync1CycleNs"]);
    if (dc["sync1ShiftNs"]) result.sync1Shift = parseTimingNs(dc["sync1ShiftNs"]);
  }
  if (node["timing"]) {
    if (!node["timing"].IsMap() || !node["timing"].size())
      throw std::runtime_error("Expected endpoint timing mapping");
    constexpr unsigned maxCommandInt = std::numeric_limits<int32_t>::max();
    for (const auto &entry : node["timing"]) {
      const auto direction = entry.first.as<std::string>();
      const unsigned id = direction == "output" ? 1 : direction == "input" ? 2 : 0;
      const auto endpoint = entry.second;
      checkKeys(endpoint, {"source", "override", "updateDivisor"});
      EndpointTiming timing;
      if (endpoint["source"]) {
        const auto source = endpoint["source"].as<std::string>();
        if (source == "cycleOnly") timing.source = 0;
        else if (source == "sync0") timing.source = 1;
        else if (source == "sync1") timing.source = 2;
        else throw std::runtime_error("Unsupported endpoint timing source");
        if (*timing.source && !result.dcAssignActivate)
          throw std::runtime_error("SYNC timing source requires DC configuration");
      }
      if (endpoint["override"]) {
        const auto overrideNode = endpoint["override"];
        checkKeys(overrideNode, {"cycleOffset", "eventOffsetNs", "uncertaintyNs"});
        timing.overrideTiming = EndpointTimingOverride{
          signedTimingField(overrideNode["cycleOffset"]),
          parseTimingNs(overrideNode["eventOffsetNs"]),
          bounded(overrideNode["uncertaintyNs"], maxCommandInt)};
      }
      if (endpoint["updateDivisor"]) {
        timing.updateDivisor = bounded(endpoint["updateDivisor"], maxCommandInt);
        if (!*timing.updateDivisor) throw std::runtime_error("Invalid timing update divisor");
      }
      if (!id || (!timing.source && !timing.overrideTiming && !timing.updateDivisor) ||
          !result.timing.emplace(id, timing).second)
        throw std::runtime_error("Invalid or duplicate endpoint timing");
    }
  }
  if (node["u32SumChecks"]) {
    const auto checks = node["u32SumChecks"];
    if (!checks.IsSequence() || !checks.size()) throw std::runtime_error("Expected U32 sum checks");
    constexpr unsigned maxCommandInt = std::numeric_limits<int32_t>::max();
    std::set<std::pair<SdoAddress, SdoAddress>> seen;
    const auto address = [](const YAML::Node &item) -> SdoAddress {
      checkKeys(item, {"index", "subindex"});
      const auto index = bounded(item["index"], 65535);
      if (!index || index == 0x1011) throw std::runtime_error("Invalid U32 sum-check address");
      return {index, bounded(item["subindex"], 255)};
    };
    for (const auto &entry : checks) {
      checkKeys(entry, {"first", "second", "maxEach", "maxSum"});
      StartupU32SumCheck rule{address(entry["first"]), address(entry["second"]),
                              bounded(entry["maxEach"], maxCommandInt),
                              bounded(entry["maxSum"], maxCommandInt)};
      if (rule.first == rule.second || !rule.maxEach || rule.maxSum < rule.maxEach ||
          !seen.emplace(std::min(rule.first, rule.second), std::max(rule.first, rule.second)).second)
        throw std::runtime_error("Invalid or duplicate U32 sum check");
      result.u32SumChecks.push_back(rule);
    }
  }
  if (node["watchdog"]) {
    const auto w = node["watchdog"];
    checkKeys(w, {"divider", "intervals"});
    const auto divider = bounded(w["divider"], 65535), intervals = bounded(w["intervals"], 65535);
    if (!intervals) throw std::runtime_error("Invalid watchdog intervals");
    result.watchdog = std::make_pair(divider, intervals);
  }
  const auto readSdos = [](const YAML::Node &list, bool allowCycle) {
    std::vector<StartupSdo> entries;
    if (!list) return entries;
    if (!list.IsSequence()) throw std::runtime_error("Expected startup SDO sequence");
    std::set<std::pair<unsigned, unsigned>> addresses;
    for (const auto &entry : list) {
      checkKeys(entry, {"index", "subindex", "type", "value"});
      const unsigned bytes = unsignedSdoBytes(entry["type"].as<std::string>());
      StartupSdo sdo{bounded(entry["index"], 65535), bounded(entry["subindex"], 255), bytes, std::nullopt};
      // Reset must be explicitly permitted by topology, not hidden in a data SDO.
      if (!sdo.index || sdo.index == 0x1011 || !addresses.emplace(sdo.index, sdo.subindex).second)
        throw std::runtime_error("Invalid or duplicate startup SDO address");
      if (entry["value"].as<std::string>() == "cycleNs") {
        if (!allowCycle || bytes != 4) throw std::runtime_error("Invalid cycle time SDO");
      } else {
        sdo.value = bounded(entry["value"], unsignedSdoMax(bytes));
      }
      entries.push_back(sdo);
    }
    return entries;
  };
  result.immediateSdo = readSdos(node["immediateSdo"], false);
  result.queuedSdo = readSdos(node["queuedSdo"], true);
  return result;
}
inline HardwareCatalog parseIndividualHardware(const YAML::Node &root) {
  checkKeys(root, {"version", "type", "vendor", "product", "portWiringCheck", "requiresSdoSettings", "requiredSdoChannels", "offlineOnly", "startup", "motorSettings", "motorSettingsByChannel", "syncManagers"});
  if (root["version"].as<int>() != 1) throw std::runtime_error("Unsupported catalog version");
  const auto name = root["type"].as<std::string>();
  if (name.empty()) throw std::runtime_error("Empty hardware type");
  HardwareProfile profile{root["vendor"].as<uint32_t>(), root["product"].as<uint32_t>()};
  if (root["portWiringCheck"]) profile.portWiringCheck = root["portWiringCheck"].as<bool>();
  if (root["requiresSdoSettings"]) profile.requiresSdoSettings = root["requiresSdoSettings"].as<bool>();
  if (root["requiredSdoChannels"]) {
    const auto channels = root["requiredSdoChannels"];
    if (root["requiresSdoSettings"] || !channels.IsSequence() || !channels.size())
      throw std::runtime_error("Specify nonempty requiredSdoChannels or requiresSdoSettings, not both");
    std::set<unsigned> seen;
    for (const auto &entry : channels) {
      const auto channel = bounded(entry, maxSdoChannels);
      if (!channel || !seen.insert(channel).second)
        throw std::runtime_error("Invalid or duplicate required SDO channel");
      profile.requiredSdoChannels.push_back(channel);
    }
    std::sort(profile.requiredSdoChannels.begin(), profile.requiredSdoChannels.end());
  }
  if (root["offlineOnly"]) profile.offlineOnly = root["offlineOnly"].as<bool>();
  if (root["startup"]) profile.startup = parseStartup(root["startup"]);
  if (root["motorSettings"]) {
    if (!profile.requiresSdoSettings || root["motorSettingsByChannel"])
      throw std::runtime_error("Legacy motor settings require the single-channel SDO guard");
    profile.motorSettings = parseMotorSettings(root["motorSettings"]);
  }
  if (root["motorSettingsByChannel"]) {
    const auto policies = root["motorSettingsByChannel"];
    if (!policies.IsMap() || !policies.size())
      throw std::runtime_error("Expected nonempty motorSettingsByChannel mapping");
    const auto channels = sdoChannels(profile);
    std::set<std::pair<unsigned, unsigned>> addresses;
    for (const auto &item : policies) {
      const auto channel = bounded(item.first, maxSdoChannels);
      if (std::find(channels.begin(), channels.end(), channel) == channels.end())
        throw std::runtime_error("Motor policy channel requires SDO completion guard");
      auto policy = parseMotorSettings(item.second);
      for (const auto &rule : policy.requiredSdo)
        if (!addresses.emplace(rule.index, rule.subindex).second)
          throw std::runtime_error("Motor policy SDO address shared by multiple channels");
      if (!profile.motorSettingsByChannel.emplace(channel, std::move(policy)).second)
        throw std::runtime_error("Duplicate motor policy channel");
    }
  }
  const auto groups = root["syncManagers"];
  if (!groups.IsSequence()) throw std::runtime_error("Expected syncManagers sequence");
  std::set<unsigned> managers;
  std::set<std::string> names;
  for (const auto &group : groups) {
    checkKeys(group, {"id", "direction", "entries"});
    const auto sm = bounded(group["id"], 15);
    const auto direction = group["direction"].as<std::string>();
    if (!managers.insert(sm).second || (direction != "input" && direction != "output"))
      throw std::runtime_error("Invalid or duplicate sync manager");
    if (!group["entries"].IsSequence()) throw std::runtime_error("Expected entries sequence");
    for (const auto &entry : group["entries"]) {
      checkKeys(entry, {"name", "aliases", "pdo", "index", "subindex", "type", "updateInRealtime"});
      PdoEntry p{entry["name"].as<std::string>(), {}, bounded(entry["pdo"], 65535),
        bounded(entry["index"], 65535), bounded(entry["subindex"], 255),
        entry["type"].as<std::string>(), direction, sm};
      if (p.name.empty() || !names.insert(p.name).second)
        throw std::runtime_error("Invalid or duplicate PDO name");
      if (!supportedPdoType(p.type)) throw std::runtime_error("Unsupported native PDO type");
      if (entry["updateInRealtime"]) p.updateInRealtime = entry["updateInRealtime"].as<bool>();
      const auto aliases = entry["aliases"];
      if (aliases) {
        if (!aliases.IsSequence()) throw std::runtime_error("Expected aliases sequence");
        for (const auto &alias : aliases) {
          const auto value = alias.as<std::string>();
          if (value.empty() || !names.insert(value).second)
            throw std::runtime_error("Invalid or duplicate PDO alias");
          if (p.alias.empty()) p.alias = value;
          else p.extraAliases.push_back(value);
        }
      }
      profile.entries.push_back(std::move(p));
    }
  }
  return {{name, std::move(profile)}};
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
