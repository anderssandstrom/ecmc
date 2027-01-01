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
    for (const auto &slave : master.slaves) {
      const auto &profile = catalog.at(slave.profile);
      if (profile.offlineOnly)
        throw std::runtime_error("Hardware profile is offline-only: " + slave.profile);
      if (slave.reset || !motorBindings(slave).empty() ||
          !sdoChannels(profile).empty() || profile.startup)
        throw std::runtime_error("Mandatory SDO settings not implemented for " + slave.name);
      for (const auto &entry : profile.entries)
        if (!supportedExecutablePdoType(entry.type))
          throw std::runtime_error("PDO type is not qualified for native hardware execution: " + entry.type);
    }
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
  if (hasStartup && 1000000000u % rate)
    throw std::runtime_error("Startup timing requires an integral nanosecond period");
  std::vector<std::string> plan;
  if (hasStartup || master.sampleRateHz)
    plan.push_back("Cfg.SetSampleRate(" + std::to_string(rate) + ")");
  plan.push_back("Cfg.EcSetMaster(0)");
  unsigned delaySeconds = 0;
  unsigned position = 0;
  for (const auto &slave : topology.front().slaves) {
    const auto &profile = catalog.at(slave.profile);
    const auto channels = sdoChannels(profile);
    const auto bindings = motorBindings(slave);
    const auto pos = std::to_string(position++);
    const auto identity = pos + "," + hexField(profile.vendor) + "," + hexField(profile.product);
    plan.push_back("Cfg.EcSlaveVerify(0," + identity + ")");
    if (profile.startup && profile.startup->resetRequired && !slave.reset)
      throw std::runtime_error("Explicit reset opt-in required: " + slave.name);
    if (slave.reset) {
      // A slave reset affects every channel. Permit a motor-policy reset only
      // when every required channel is bound and explicitly allows reset.
      const bool motorReset = !channels.empty() && std::all_of(channels.begin(), channels.end(),
        [&](unsigned channel) {
          const auto *policy = motorPolicy(profile, channel);
          return bindings.count(channel) && policy && policy->allowReset;
        });
      if (!(profile.startup && profile.startup->resetRequired) && !motorReset)
        throw std::runtime_error("Reset requires a supported motor profile: " + slave.name);
      plan.push_back("Cfg.EcWriteSdo(" + pos + ",0x1011,0x1,1684107116,4)");
    }
    // Track effective queued values for an additional offline check. Missing
    // values are still checked by the existing core's hardware readback at activation.
    std::map<SdoAddress, std::pair<unsigned, uint32_t>> queuedValues;
    const auto appendSdo = [&](const StartupSdo &sdo, bool immediate) {
      const auto value = sdo.value.value_or(period);
      if (!immediate) queuedValues[{sdo.index, sdo.subindex}] = {sdo.bytes, value};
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
    for (const auto channel : channels)
      plan.push_back("Cfg.EcSetSlaveNeedSDOSettings(" + pos + "," + std::to_string(channel) + ",1)");
    if (profile.startup) {
      const auto &startup = *profile.startup;
      const auto timingNs = [&](const TimingNs &value, bool nonnegative = false) {
        return std::to_string(resolveTimingNs(value, period, nonnegative));
      };
      if (startup.dcAssignActivate)
        plan.push_back("Cfg.EcSlaveConfigDC(" + pos + "," + hexField(*startup.dcAssignActivate) + "," +
          timingNs(startup.sync0Cycle, true) + "," + timingNs(startup.sync0Shift) + "," +
          timingNs(startup.sync1Cycle, true) + "," + timingNs(startup.sync1Shift) + ")");
      for (const auto &endpoint : startup.timing) {
        const auto arguments = pos + "," + std::to_string(endpoint.first) + ",";
        const auto &timing = endpoint.second;
        if (timing.source)
          plan.push_back("Cfg.EcSetSlaveTimingSource(" + arguments + std::to_string(*timing.source) + ")");
        if (timing.overrideTiming) {
          const auto &value = *timing.overrideTiming;
          plan.push_back("Cfg.EcSetSlaveTimingOverride(" + arguments + std::to_string(value.cycleOffset) +
                         "," + timingNs(value.eventOffsetNs) + "," + std::to_string(value.uncertaintyNs) + ")");
        }
        if (timing.updateDivisor)
          plan.push_back("Cfg.EcSetSlaveTimingUpdateDivisor(" + arguments + std::to_string(*timing.updateDivisor) + ")");
      }
      if (startup.watchdog)
        plan.push_back("Cfg.EcSlaveConfigWatchDog(" + pos + "," +
          std::to_string(startup.watchdog->first) + "," + std::to_string(startup.watchdog->second) + ")");
      for (const auto &sdo : startup.queuedSdo) appendSdo(sdo, false);
      delaySeconds = std::max(delaySeconds, startup.delaySeconds);
    }
    std::set<std::pair<unsigned, unsigned>> motorAddresses;
    for (const auto &binding : bindings) {
      const auto channel = binding.first;
      const auto &motor = motors.at(binding.second);
      const auto *policy = motorPolicy(profile, channel);
      if (std::find(channels.begin(), channels.end(), channel) == channels.end() || !policy)
        throw std::runtime_error("Missing terminal motor configuration policy: " + slave.name);
      validateMotorSettings(motor, *policy);
      for (const auto &sdo : motor.sdo) {
        const auto address = std::make_pair(sdo.index, sdo.subindex);
        if (!motorAddresses.insert(address).second)
          throw std::runtime_error("Multiple motor bindings write the same SDO address");
        for (const auto other : channels) {
          if (other == channel) continue;
          const auto *otherPolicy = motorPolicy(profile, other);
          if (otherPolicy && std::any_of(otherPolicy->requiredSdo.begin(), otherPolicy->requiredSdo.end(),
                [&](const MotorSdoRule &rule) { return address == std::make_pair(rule.index, rule.subindex); }))
            throw std::runtime_error("Motor binding writes another channel's mandatory SDO");
        }
        appendSdo(StartupSdo{sdo.index, sdo.subindex, sdo.bytes, sdo.value}, false);
      }
      plan.push_back("Cfg.EcSetSlaveSDOSettingsDone(" + pos + "," + std::to_string(channel) + ",1)");
    }
    if (profile.startup)
      for (const auto &check : profile.startup->u32SumChecks) {
        uint64_t knownSum = 0;
        for (const auto &address : {check.first, check.second}) {
          const auto found = queuedValues.find(address);
          if (found == queuedValues.end()) continue;
          if (found->second.first != 4 || found->second.second > check.maxEach)
            throw std::runtime_error("Queued SDO violates U32 startup sum check");
          knownSum += found->second.second;
        }
        if (knownSum > check.maxSum) throw std::runtime_error("Queued SDO sum exceeds startup limit");
        plan.push_back("Cfg.EcAddStartupSdoU32SumCheck(" + pos + "," +
          hexField(check.first.first) + "," + hexField(check.first.second) + "," +
          hexField(check.second.first) + "," + hexField(check.second.second) + "," +
          std::to_string(check.maxEach) + "," + std::to_string(check.maxSum) + ")");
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
