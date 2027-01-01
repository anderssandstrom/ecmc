#pragma once
#include "nativeMotorProfile.h"
#include <cctype>

namespace ecmcNativeConfig {
inline std::string hexField(uint32_t value) {
  std::ostringstream stream;
  stream.imbue(std::locale::classic());
  stream << "0x" << std::hex << value;
  return stream.str();
}
inline bool validEntryName(const std::string &name) {
  if (name.empty()) return false;
  for (unsigned char c : name)
    if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
          (c >= '0' && c <= '9') || c == '_')) return false;
  return true;
}
inline void requireExecutableBus(const Topology &topology, const HardwareCatalog &catalog) {
  validateProfiles(topology, catalog);
  for (const auto &master : topology) {
    if (master.sampleRateHz) throw std::runtime_error("Explicit sample rate is offline-only");
    for (const auto &slave : master.slaves)
      if (slave.reset || !slave.motorProfile.empty() ||
          catalog.at(slave.profile).requiresSdoSettings || catalog.at(slave.profile).startup)
        throw std::runtime_error("Mandatory SDO settings not implemented for " + slave.name);
  }
}
// Initial execution target is master zero, matching the existing hardware scripts.
// Planning is side-effect free; no command is executed here.
inline std::vector<std::string> planBus(const Topology &topology, const HardwareCatalog &catalog, const MotorCatalog &motors = {}) {
  validateProfiles(topology, catalog);
  validateMotorBindings(topology, motors);
  if (topology.empty()) return {};
  if (topology.size() != 1 || topology.front().id != 0)
    throw std::runtime_error("Native bus planning currently supports master zero only");
  if (topology.front().slaves.empty()) throw std::runtime_error("Empty EtherCAT master");
  const auto &master = topology.front();
  const bool hasStartup = std::any_of(master.slaves.begin(), master.slaves.end(),
    [&](const Slave &slave) { return catalog.at(slave.profile).startup.has_value(); });
  const auto rate = master.sampleRateHz.value_or(1000);
  if (!rate || rate > 1000000000u) throw std::runtime_error("Invalid EtherCAT sample rate");
  const auto period = 1000000000u / rate;
  if (hasStartup && (1000000000u % rate || period % 2))
    throw std::runtime_error("Startup DC requires an integral nanosecond period and half-period");
  std::vector<std::string> plan;
  if (hasStartup || master.sampleRateHz)
    plan.push_back("Cfg.SetSampleRate(" + std::to_string(rate) + ")");
  plan.push_back("Cfg.EcSetMaster(0)");
  unsigned delaySeconds = 0;
  unsigned position = 0;
  for (const auto &slave : topology.front().slaves) {
    const auto &profile = catalog.at(slave.profile);
    const auto pos = std::to_string(position++);
    const auto identity = pos + "," + hexField(profile.vendor) + "," + hexField(profile.product);
    plan.push_back("Cfg.EcSlaveVerify(0," + identity + ")");
    if (slave.profile == "EL7211-9014_CSP_ALL" && !profile.startup)
      throw std::runtime_error("Missing EL7211-9014 startup catalog");
    if (profile.startup && profile.startup->resetRequired && !slave.reset)
      throw std::runtime_error("Explicit reset opt-in required: " + slave.name);
    if (slave.reset) {
      if (!(profile.startup && profile.startup->resetRequired) &&
          (slave.profile != "EL7041" || slave.motorProfile.empty()))
        throw std::runtime_error("Reset requires a supported motor profile: " + slave.name);
      plan.push_back("Cfg.EcWriteSdo(" + pos + ",0x1011,0x1,1684107116,4)");
    }
    const auto appendSdo = [&](const StartupSdo &sdo, bool immediate) {
      const auto value = sdo.value.value_or(period);
      const auto formatted = value > static_cast<uint32_t>(std::numeric_limits<int>::max())
        ? hexField(value) : std::to_string(value);
      plan.push_back(std::string(immediate ? "Cfg.EcWriteSdo(" : "Cfg.EcAddSdo(") + pos + "," +
        hexField(sdo.index) + "," + hexField(sdo.subindex) + "," + formatted + "," +
        std::to_string(sdo.bytes) + ")");
    };
    if (profile.startup)
      for (const auto &sdo : profile.startup->immediateSdo) appendSdo(sdo, true);
    if (profile.entries.empty()) plan.push_back("Cfg.EcAddSlave(0," + identity + ")");
    if (profile.portWiringCheck)
      plan.push_back("Cfg.EcSetSlavePortWiringCheckEnable(" + pos + ",1)");
    for (const auto &entry : profile.entries) {
      if (!validEntryName(entry.name) || (!entry.alias.empty() && !validEntryName(entry.alias)) || !supportedPdoType(entry.type) ||
          (entry.direction != "input" && entry.direction != "output"))
        throw std::runtime_error("Unsupported or invalid PDO mapping");
      plan.push_back("Cfg.EcAddEntryDT(" + identity + "," +
        (entry.direction == "output" ? "1" : "2") + "," +
        std::to_string(entry.syncManager) + "," + hexField(entry.pdo) + "," +
        hexField(entry.index) + "," + hexField(entry.subindex) + "," +
        entry.type + "," + entry.name + (entry.updateInRealtime ? ")" : ",0)"));
      if (!entry.alias.empty())
        plan.push_back("Cfg.EcAddEntryAlias(" + pos + "," + entry.name + "," + entry.alias + ")");
      for (const auto &alias : entry.extraAliases) {
        if (!validEntryName(alias)) throw std::runtime_error("Invalid PDO alias");
        plan.push_back("Cfg.EcAddEntryAlias(" + pos + "," + entry.name + "," + alias + ")");
      }
    }
    if (profile.requiresSdoSettings)
      plan.push_back("Cfg.EcSetSlaveNeedSDOSettings(" + pos + ",1,1)");
    if (profile.startup) {
      const auto &startup = *profile.startup;
      if (startup.dcAssignActivate)
        plan.push_back("Cfg.EcSlaveConfigDC(" + pos + "," + hexField(*startup.dcAssignActivate) + "," +
          std::to_string(period) + "," + std::to_string(period / 2) + ",0,0)");
      if (startup.watchdog)
        plan.push_back("Cfg.EcSlaveConfigWatchDog(" + pos + "," +
          std::to_string(startup.watchdog->first) + "," + std::to_string(startup.watchdog->second) + ")");
      for (const auto &sdo : startup.queuedSdo) appendSdo(sdo, false);
      delaySeconds = std::max(delaySeconds, startup.delaySeconds);
    }
    if (!slave.motorProfile.empty()) {
      const auto &motor = motors.at(slave.motorProfile);
      if (slave.profile == "EL7041") {
        for (unsigned sub : {1u, 2u, 3u, 4u, 6u}) {
          const auto found = std::find_if(motor.sdo.begin(), motor.sdo.end(),
            [sub](const MotorSdo &s) { return s.index == 0x8010 && s.subindex == sub; });
          if (found == motor.sdo.end())
            throw std::runtime_error("Missing mandatory EL7041 motor SDO");
        }
      } else {
        throw std::runtime_error("Motor SDO planning not supported for " + slave.profile);
      }
      const auto setting = [&motor](unsigned sub) {
        return std::find_if(motor.sdo.begin(), motor.sdo.end(),
          [sub](const MotorSdo &s) { return s.index == 0x8010 && s.subindex == sub; })->value;
      };
      const auto runCurrent = setting(1), reducedCurrent = setting(2);
      if (!runCurrent || reducedCurrent > runCurrent || !setting(3) ||
          !setting(4) || !setting(6))
        throw std::runtime_error("Invalid EL7041 motor electrical parameters");
      for (const auto &sdo : motor.sdo)
        plan.push_back("Cfg.EcAddSdo(" + pos + "," + hexField(sdo.index) + "," +
          hexField(sdo.subindex) + "," + std::to_string(sdo.value) + ",2)");
      plan.push_back("Cfg.EcSetSlaveSDOSettingsDone(" + pos + ",1,1)");
    }
  }
  if (delaySeconds) {
    const uint64_t cycles = uint64_t(delaySeconds) * rate;
    if (cycles > static_cast<uint64_t>(std::numeric_limits<int>::max()))
      throw std::runtime_error("EtherCAT startup delay overflows cycle count");
    plan.push_back("Cfg.EcSetDelayECOkAtStartup(" + std::to_string(cycles) + ")");
  }
  plan.push_back("Cfg.EcApplyConfig(1)");
  return plan;
}
}
