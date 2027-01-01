#pragma once
#include "nativeBusPlan.h"

namespace ecmcNativeConfig {
struct ResolvedPdo {
  SlaveAddress address;
  PdoEntry entry;
  std::string direction;
  std::string path() const {
    return "ec" + std::to_string(address.master) + ".s" +
      std::to_string(address.position) + "." + entry.name;
  }
};
using PdoIndex = std::map<std::pair<std::string, std::string>, ResolvedPdo>;
inline PdoIndex indexPdos(const Topology &topology, const HardwareCatalog &catalog) {
  validateProfiles(topology, catalog);
  PdoIndex result;
  for (const auto &master : topology) {
    for (size_t pos = 0; pos < master.slaves.size(); ++pos) {
      const auto &slave = master.slaves[pos];
      const auto &profile = catalog.at(slave.profile);
      for (const auto &entry : profile.entries) {
        if (!validEntryName(entry.name) || (!entry.alias.empty() && !validEntryName(entry.alias)))
          throw std::runtime_error("Invalid PDO identifier");
        const ResolvedPdo resolved{{master.id, static_cast<int>(pos)}, entry, entry.direction};
        std::vector<std::string> keys{entry.name};
        if (!entry.alias.empty()) keys.push_back(entry.alias);
        for (const auto &alias : entry.extraAliases) {
          if (!validEntryName(alias)) throw std::runtime_error("Invalid PDO alias");
          keys.push_back(alias);
        }
        std::vector<std::string> devices;
        if (master.id == 0) devices.push_back(std::to_string(pos));
        if (!slave.name.empty()) devices.push_back(slave.name);
        for (const auto &device : devices)
          for (const auto &key : keys)
            if (!result.emplace(std::make_pair(device, key), resolved).second)
              throw std::runtime_error("Duplicate PDO reference: " + device + "." + key);
      }
    }
  }
  return result;
}
inline ResolvedPdo resolvePdo(const PdoIndex &index, const std::string &device,
                             const std::string &entry, const std::string &direction,
                             const std::string &type) {
  const auto found = index.find({device, entry});
  if (found == index.end()) throw std::runtime_error("Unknown PDO: " + device + "." + entry);
  if (found->second.direction != direction || found->second.entry.type != type)
    throw std::runtime_error("PDO direction or type mismatch: " + device + "." + entry);
  return found->second;
}
// Resolve canonical EtherCAT paths, including aliases, without passing raw YAML
// strings to the command interpreter.
inline std::string resolvePdoPath(const PdoIndex &index, const std::string &path,
    const std::string &direction, const std::string &type) {
  for (const auto &item : index) {
    const auto &pdo = item.second;
    const auto prefix = "ec" + std::to_string(pdo.address.master) + ".s" +
      std::to_string(pdo.address.position) + "." + item.first.second;
    if (path == prefix && pdo.direction == direction && pdo.entry.type == type)
      return pdo.path();
  }
  throw std::runtime_error("Invalid PDO mapping: " + path);
}
inline unsigned integerPdoWidth(const std::string &type) {
  if (type == "U8" || type == "S8") return 8;
  if (type == "U16" || type == "S16") return 16;
  if (type == "U32" || type == "S32") return 32;
  if (type == "U64" || type == "S64") return 64;
  return 0;
}
inline ResolvedPdo resolveEncoderPosition(const PdoIndex &index, const std::string &path) {
  for (const auto &item : index) {
    const auto &pdo = item.second;
    const auto alias = "ec" + std::to_string(pdo.address.master) + ".s" +
      std::to_string(pdo.address.position) + "." + item.first.second;
    if (path == alias && pdo.direction == "input" && integerPdoWidth(pdo.entry.type))
      return pdo;
  }
  throw std::runtime_error("Invalid encoder position PDO: " + path);
}
inline std::string resolveDigitalInput(const PdoIndex &index, const std::string &path) {
  for (const auto &item : index) {
    const auto &pdo = item.second;
    if (pdo.direction != "input") continue;
    const auto prefix = "ec" + std::to_string(pdo.address.master) + ".s" +
      std::to_string(pdo.address.position) + "." + item.first.second;
    if (path == prefix && pdo.entry.type == "B1") return pdo.path();
    if (path.compare(0, prefix.size()+1, prefix + ".") != 0) continue;
    const auto suffix = path.substr(prefix.size()+1);
    if (suffix.empty() || suffix.size() > 2 ||
        suffix.find_first_not_of("0123456789") != std::string::npos) continue;
    const auto bit = std::stoi(suffix);
    const auto &type = pdo.entry.type;
    const int width = type == "B1" ? 1 :
      (type == "U8" || type == "S8") ? 8 :
      (type == "U16" || type == "S16") ? 16 :
      (type == "U32" || type == "S32") ? 32 :
      (type == "U64" || type == "S64") ? 64 : 0;
    if (bit < width) return pdo.path() + "." + std::to_string(bit);
  }
  throw std::runtime_error("Invalid digital input mapping: " + path);
}
inline std::map<std::string, ResolvedPdo> resolveSignals(const System &system,
                                                        const HardwareCatalog &catalog) {
  const auto error = validate(system);
  if (!error.empty()) throw std::runtime_error(error);
  const auto index = indexPdos(system.topology, catalog);
  std::map<std::string, ResolvedPdo> result;
  for (const auto &signal : system.signals)
    result.emplace(signal.name, resolvePdo(index, signal.device, signal.entry,
                                          signal.direction, signal.type));
  return result;
}
}
