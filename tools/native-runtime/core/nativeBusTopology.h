#pragma once
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>
#include <stdexcept>

namespace ecmcNativeConfig {
struct Slave {
  std::string name;
  std::string profile;
  std::string motorProfile;
  bool reset = false;
};
struct Master {
  int id;
  std::vector<Slave> slaves;
  std::optional<unsigned> sampleRateHz;
};
struct SlaveAddress {
  int master;
  int position;
};
using Topology = std::vector<Master>;
using DeviceIndex = std::map<std::string, SlaveAddress>;

// Pure startup validation and address resolution. No EtherCAT side effects.
inline DeviceIndex indexDevices(const Topology &topology) {
  DeviceIndex index;
  std::set<int> masters;
  for (const auto &master : topology) {
    if (master.id < 0 || !masters.insert(master.id).second)
      throw std::runtime_error("Invalid or duplicate master ID");
    if (master.slaves.size() > 65536)
      throw std::runtime_error("Too many slaves");
    for (size_t position = 0; position < master.slaves.size(); ++position) {
      const auto &slave = master.slaves[position];
      if (slave.profile.empty())
        throw std::runtime_error("Device hardware type is required");
      const SlaveAddress address{master.id, static_cast<int>(position)};
      if (master.id == 0) index.emplace(std::to_string(position), address);
      if (!slave.name.empty() && slave.name.find_first_not_of("0123456789") == std::string::npos)
        throw std::runtime_error("Numeric device names are reserved");
      if (!slave.name.empty() && !index.emplace(slave.name, address).second)
        throw std::runtime_error("Duplicate device name: " + slave.name);
    }
  }
  return index;
}
inline SlaveAddress resolveDevice(const DeviceIndex &index, const std::string &name) {
  const auto found = index.find(name);
  if (found == index.end()) throw std::runtime_error("Unknown device: " + name);
  return found->second;
}
}
