#pragma once
#include "nativeSystemConfig.h"
#include "sharedHardwareProfile.h"
#include <yaml-cpp/yaml.h>
#include <algorithm>
#include <filesystem>
#include <map>
#include <initializer_list>
#include <stdexcept>
#include <utility>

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
// Normalize the supported subset of the existing axis YAML schema.
// Reject unsupported motion settings rather than silently discarding them.
inline std::string expandAxisMacros(const std::string &value,
    const std::map<std::string, std::string> &macros) {
  std::string result;
  size_t start = 0;
  while (start < value.size()) {
    const auto open = value.find('$', start);
    if (open == std::string::npos) { result += value.substr(start); break; }
    result += value.substr(start, open-start);
    if (open+1 == value.size() || (value[open+1] != '(' && value[open+1] != '{')) {
      result += '$';
      start = open+1;
      continue;
    }
    const char delimiter = value[open+1] == '(' ? ')' : '}';
    const auto close = value.find(delimiter, open+2);
    if (close == std::string::npos) throw std::runtime_error("Unterminated axis macro");
    const auto expression = value.substr(open+2, close-open-2);
    const auto equals = expression.find('=');
    const auto key = expression.substr(0, equals);
    if (key.empty()) throw std::runtime_error("Empty axis macro");
    const auto found = macros.find(key);
    if (found == macros.end() && equals == std::string::npos)
      throw std::runtime_error("Undefined axis macro: " + key);
    const auto replacement = found != macros.end() ? found->second : expression.substr(equals+1);
    if (replacement.find("$(") != std::string::npos || replacement.find("${") != std::string::npos)
      throw std::runtime_error("Nested axis macro values not supported: " + key);
    result += replacement;
    start = close+1;
  }
  return result;
}
inline void addAxisVariables(const YAML::Node &variables,
    std::map<std::string, std::string> &macros) {
  if (!variables.IsMap()) throw std::runtime_error("Expected axis var mapping");
  std::set<std::string> seen;
  for (const auto &entry : variables) {
    const auto key = entry.first.as<std::string>();
    if (!seen.insert(key).second || !entry.second.IsScalar())
      throw std::runtime_error("Invalid axis variable: " + key);
    // Explicit system macros take precedence over document defaults.
    macros.emplace(key, entry.second.as<std::string>());
  }
}
inline YAML::Node expandAxisYaml(const YAML::Node &node,
    const std::map<std::string, std::string> &macros, unsigned depth = 0) {
  if (depth > 64) throw std::runtime_error("Axis YAML nesting too deep");
  if (node.IsScalar()) return YAML::Node(expandAxisMacros(node.Scalar(), macros));
  if (node.IsSequence()) {
    YAML::Node result(YAML::NodeType::Sequence);
    for (const auto &item : node) result.push_back(expandAxisYaml(item, macros, depth+1));
    return result;
  }
  if (node.IsMap()) {
    YAML::Node result(YAML::NodeType::Map);
    std::set<std::string> seen;
    for (const auto &item : node) {
      const auto key = item.first.as<std::string>();
      if (!seen.insert(key).second) throw std::runtime_error("Duplicate key: " + key);
      // EPICS-only metadata is not interpreted by native configuration.
      result[key] = depth == 0 && key == "epics" ? YAML::Clone(item.second) :
        expandAxisYaml(item.second, macros, depth+1);
    }
    return result;
  }
  return YAML::Clone(node);
}
// Keep system selectors outside the legacy encoder mapping. All motion keys
// still go through parseEncoder, including unknown-key and nested validation.
inline YAML::Node normalizeEncoderEntry(const YAML::Node &entry) {
  if (!entry.IsMap()) throw std::runtime_error("Expected encoder entry mapping");
  if (entry["file"] || entry["encoder"]) return entry;
  YAML::Node result(YAML::NodeType::Map);
  YAML::Node settings(YAML::NodeType::Map);
  std::set<std::string> seen;
  for (const auto &field : entry) {
    const auto key = field.first.as<std::string>();
    if (!seen.insert(key).second) throw std::runtime_error("Duplicate encoder key: " + key);
    if (key == "device" || key == "channel" || key == "var")
      result[key] = field.second;
    else
      settings[key] = field.second;
  }
  if (!settings.size()) throw std::runtime_error("Missing inline encoder settings");
  result["encoder"] = settings;
  return result;
}
inline YAML::Node loadAxisFile(const YAML::Node &reference, const std::string &systemPath,
    const Topology &topology) {
  if (reference["file"])
    checkKeys(reference, {"file", "device", "macros", "encoders"});
  else
    checkKeys(reference, {"device", "macros", "axis", "epics", "drive", "encoder",
      "controller", "trajectory", "input", "softlimits", "monitoring", "encoders", "var"});
  std::map<std::string, std::string> macros;
  if (reference["macros"]) {
    if (!reference["macros"].IsMap()) throw std::runtime_error("Expected axis macros mapping");
    for (const auto &item : reference["macros"])
      if (!macros.emplace(item.first.as<std::string>(), item.second.as<std::string>()).second)
        throw std::runtime_error("Duplicate axis macro");
  }
  if (reference["device"]) {
    const auto address = resolveDevice(indexDevices(topology), reference["device"].as<std::string>());
    macros.emplace("DRV_SLAVE", std::to_string(address.position));
  }
  YAML::Node document;
  if (reference["file"]) {
    const auto path = std::filesystem::path(systemPath).parent_path() /
      reference["file"].as<std::string>();
    const auto documents = YAML::LoadAllFromFile(path.string());
    if (documents.size() != 1) throw std::runtime_error("Expected one axis YAML document");
    document = documents.front();
  } else {
    document = YAML::Clone(reference);
    document.remove("device");
    document.remove("macros");
    document.remove("encoders");
  }
  if (document["var"]) {
    addAxisVariables(document["var"], macros);
    document.remove("var");
  }
  const auto source = expandAxisYaml(document, macros);
  checkKeys(source, {"axis", "epics", "drive", "encoder", "controller", "trajectory", "input", "softlimits", "monitoring"});
  const auto meta = source["axis"];
  checkKeys(meta, {"id", "type", "mode"});
  const auto kind = meta["type"].as<std::string>();
  if (kind != "joint" && kind != "virtual")
    throw std::runtime_error("Unsupported legacy axis type: " + kind);
  YAML::Node axis(YAML::NodeType::Map);
  axis["id"] = meta["id"];
  if (meta["mode"]) axis["mode"] = meta["mode"];
  axis["type"] = kind == "joint" ? "physical" : "virtual";
  if (reference["device"]) axis["device"] = reference["device"];
  if (source["epics"] && source["epics"]["name"])
    axis["name"] = source["epics"]["name"];
  const auto trajectory = source["trajectory"];
  checkKeys(trajectory, {"axis", "jog", "type"});
  const auto motion = trajectory["axis"];
  checkKeys(motion, {"velocity", "acceleration", "deceleration", "jerk", "emergencyDeceleration"});
  axis["trajectory"] = YAML::Clone(motion);
  if (trajectory["type"]) axis["trajectory"]["type"] = trajectory["type"];
  if (trajectory["jog"]) {
    checkKeys(trajectory["jog"], {"velocity"});
    axis["trajectory"]["jogVelocity"] = trajectory["jog"]["velocity"];
  }
  for (const auto *key : {"drive", "encoder", "controller", "input", "softlimits", "monitoring"})
    if (source[key]) axis[key] = YAML::Clone(source[key]);
  if (reference["encoders"]) {
    if (kind != "joint" || !reference["encoders"].IsSequence())
      throw std::runtime_error("Additional encoders require a physical axis and a sequence");
    YAML::Node encoders(YAML::NodeType::Sequence);
    for (const auto &entry : reference["encoders"]) {
      const auto item = normalizeEncoderEntry(entry);
      YAML::Node document;
      if (item["file"]) {
        checkKeys(item, {"file", "device", "channel"});
        const auto file = std::filesystem::path(systemPath).parent_path() /
          item["file"].as<std::string>();
        const auto documents = YAML::LoadAllFromFile(file.string());
        if (documents.size() != 1) throw std::runtime_error("Expected one encoder YAML document");
        document = documents.front();
      } else {
        checkKeys(item, {"encoder", "var", "device", "channel"});
        document = YAML::Clone(item);
        document.remove("device");
        document.remove("channel");
      }
      checkKeys(document, {"encoder", "var"});
      auto encoderMacros = macros;
      if (document["var"]) {
        addAxisVariables(document["var"], encoderMacros);
        document.remove("var");
      }
      if (item["device"]) {
        const auto address = resolveDevice(indexDevices(topology), item["device"].as<std::string>());
        encoderMacros.emplace("ENC_SLAVE", std::to_string(address.position));
      }
      auto normalized = expandAxisYaml(document, encoderMacros);
      for (const auto *key : {"device", "channel"})
        if (item[key]) normalized[key] = YAML::Clone(item[key]);
      encoders.push_back(normalized);
    }
    axis["encoders"] = encoders;
  }
  return axis;
}
inline HomingConfig parseEncoderHoming(const YAML::Node &h) {
  checkKeys(h, {"type", "position", "velocity", "acceleration", "deceleration", "timeout", "latchCount", "postMoveEnable", "postMovePosition", "refToEncIDAtStartup", "refAtHome", "tolToPrim"});
  HomingConfig model;
  if (h["type"]) model.type = h["type"].as<int>();
  if (h["latchCount"]) model.latchCount = h["latchCount"].as<int>();
  if (h["position"]) model.position = h["position"].as<double>();
  if (h["acceleration"]) model.acceleration = h["acceleration"].as<double>();
  if (h["deceleration"]) model.deceleration = h["deceleration"].as<double>();
  if (h["timeout"]) model.timeout = h["timeout"].as<double>();
  if (h["postMoveEnable"]) model.postMoveEnable = h["postMoveEnable"].as<bool>();
  if (h["postMovePosition"]) model.postMovePosition = h["postMovePosition"].as<double>();
  if (h["velocity"]) {
    const auto v = h["velocity"];
    checkKeys(v, {"to", "from"});
    if (v["to"]) model.velocityTo = v["to"].as<double>();
    if (v["from"]) model.velocityFrom = v["from"].as<double>();
  }
  return model;
}
inline EncoderConfig parseEncoder(const YAML::Node &encoder) {
  checkKeys(encoder, {"numerator", "denominator", "homing", "position", "bits", "control", "status", "absOffset", "type", "absBits", "allowOverUnderFlow", "unit", "desc", "reset", "warning", "ready", "error", "filter", "delayComp", "latch", "primary", "useAsCSPDrvEnc"});
  EncoderConfig result;
  result.encoderNumerator = encoder["numerator"].as<double>();
  if (encoder["denominator"]) result.encoderDenominator = encoder["denominator"].as<double>();
  const auto flag = [](const YAML::Node &node) {
    const auto value = node.as<std::string>();
    if (value == "1" || value == "true" || value == "yes" || value == "on") return true;
    if (value == "0" || value == "false" || value == "no" || value == "off") return false;
    throw std::runtime_error("Invalid encoder flag: " + value);
  };
  if (encoder["primary"]) result.encoderPrimary = flag(encoder["primary"]);
  if (encoder["useAsCSPDrvEnc"]) result.encoderCspDrive = flag(encoder["useAsCSPDrvEnc"]);
  if (encoder["homing"]) {
    const auto h = encoder["homing"];
    result.encoderHoming = parseEncoderHoming(h);
    if (h["refToEncIDAtStartup"]) result.encoderRefAtStartup = h["refToEncIDAtStartup"].as<int>();
    if (h["refAtHome"]) result.encoderRefAtHome = h["refAtHome"].as<int>();
    if (h["tolToPrim"]) result.encoderMaxDiff = h["tolToPrim"].as<double>();
  }
  if (encoder["position"]) result.encoderPosition = encoder["position"].as<std::string>();
  const auto readBit = [](const YAML::Node &n, const char *key, std::optional<unsigned> &value) {
    if (n[key]) value = n[key].as<unsigned>();
  };
  if (encoder["delayComp"]) {
    const auto node = encoder["delayComp"];
    checkKeys(node, {"enable", "time", "timeMs"});
    EncoderDelayConfig delay;
    if (node["enable"]) delay.enable = node["enable"].as<bool>();
    if (node["time"]) delay.cycles = node["time"].as<double>();
    if (node["timeMs"]) delay.ms = node["timeMs"].as<double>();
    if (delay.cycles.has_value() == delay.ms.has_value())
      throw std::runtime_error("Specify exactly one encoder delay time or timeMs");
    const auto value = delay.cycles ? *delay.cycles : *delay.ms;
    if (!std::isfinite(value) || value < 0)
      throw std::runtime_error("Invalid encoder delay");
    result.encoderDelay = delay;
  }
  if (encoder["filter"]) {
    const auto filter = encoder["filter"];
    checkKeys(filter, {"velocity", "position", "trajectory"});
    const auto parseFilter = [](const YAML::Node &node, int fallback) {
      checkKeys(node, {"enable", "size", "timeMs"});
      EncoderFilterConfig result;
      if (node["enable"]) result.enable = node["enable"].as<bool>();
      if (node["size"]) result.size.cycles = node["size"].as<int>();
      if (node["timeMs"]) result.size.ms = node["timeMs"].as<double>();
      if (result.size.cycles && result.size.ms)
        throw std::runtime_error("Specify only one encoder filter size or timeMs");
      if (!result.size) result.size.cycles = fallback;
      if (result.size.cycles && *result.size.cycles < 1)
        throw std::runtime_error("Encoder filter size must be positive");
      return result;
    };
    if (filter["velocity"]) result.encoderVelocityFilter = parseFilter(filter["velocity"], 100);
    if (filter["trajectory"]) result.encoderPositionFilter = parseFilter(filter["trajectory"], 10);
    if (filter["position"]) result.encoderPositionFilter = parseFilter(filter["position"], 10);
  }
  readBit(encoder, "bits", result.encoderBits);
  readBit(encoder, "type", result.encoderType);
  readBit(encoder, "absBits", result.encoderAbsBits);
  if (encoder["absOffset"]) result.encoderOffset = encoder["absOffset"].as<double>();
  if (encoder["allowOverUnderFlow"]) result.encoderAllowOverUnderFlow = encoder["allowOverUnderFlow"].as<bool>();
  const auto encoderBitPath = [&](const char *word, const YAML::Node &bit) {
    if (!encoder[word]) throw std::runtime_error(std::string("Encoder bit requires ") + word);
    const auto n = bit.as<unsigned>();
    if (n >= 16) throw std::runtime_error("Encoder bit outside PDO width");
    return encoder[word].as<std::string>() + "." + std::to_string(n);
  };
  if (encoder["latch"]) {
    const auto node = encoder["latch"];
    checkKeys(node, {"position", "timestamp", "control", "status", "armCmd", "armBits"});
    EncoderLatchConfig latch;
    latch.position = node["position"].as<std::string>();
    latch.control = encoderBitPath("control", node["control"]);
    latch.status = encoderBitPath("status", node["status"]);
    if (node["timestamp"]) latch.timestamp = node["timestamp"].as<std::string>();
    latch.armCmd = node["armCmd"].as<unsigned>();
    latch.armBits = node["armBits"].as<unsigned>();
    if (latch.armCmd > 65535 || latch.armBits > 65535)
      throw std::runtime_error("Encoder latch arm configuration exceeds 16-bit word");
    result.encoderLatch = latch;
  }
  if (encoder["reset"]) result.encoderReset = encoderBitPath("control", encoder["reset"]);
  if (encoder["warning"]) result.encoderWarning = encoderBitPath("status", encoder["warning"]);
  if (encoder["ready"]) result.encoderReady = encoderBitPath("status", encoder["ready"]);
  if (encoder["error"]) {
    const auto errors = encoder["error"];
    if (!errors.IsSequence() || errors.size() > 3)
      throw std::runtime_error("Expected at most three encoder error mappings");
    for (const auto &bit : errors) {
      const auto value = bit.as<std::string>();
      if (!value.empty() && value.find_first_not_of("0123456789") == std::string::npos)
        result.encoderErrors.push_back(encoderBitPath("status", bit));
      else result.encoderErrors.push_back(value);
    }
  }
  return result;
}
// Bind the system-level selector without changing the legacy encoder document.
inline EncoderConfig parseAdditionalEncoder(const YAML::Node &entry,
    const Topology &topology, const std::string &directory) {
  const auto item = normalizeEncoderEntry(entry);
  checkKeys(item, {"encoder", "device", "channel"});
  if (!item["device"]) {
    if (item["channel"]) throw std::runtime_error("Encoder channel requires device");
    return parseEncoder(item["encoder"]);
  }
  const auto device = item["device"].as<std::string>();
  const auto address = resolveDevice(indexDevices(topology), device);
  const auto master = std::find_if(topology.begin(), topology.end(),
    [&](const Master &m) { return m.id == address.master; });
  const auto &type = master->slaves.at(address.position).profile;
  const int channel = item["channel"] ? item["channel"].as<int>() : 1;
  const auto fields = hwProfile::resolve(directory, type, type, address.master,
    address.position, channel, "encoder", "CSV", "openloop", false, {});
  auto encoder = YAML::Clone(item["encoder"]);
  if (!encoder.IsMap()) throw std::runtime_error("Expected encoder mapping");
  const auto apply = [&](const char *key, const char *field) {
    if (!encoder[key] && fields.count(field)) encoder[key] = fields.at(field);
  };
  apply("position", "POSITION");
  apply("denominator", "DENOM");
  apply("bits", "BITS");
  apply("type", "TYPE");
  apply("absBits", "ABS_BITS");
  apply("status", "STATUS");
  apply("control", "CONTROL");
  apply("ready", "READY");
  apply("warning", "WARNING");
  apply("reset", "RESET");
  if (!encoder["error"]) {
    for (const auto *key : {"ERROR0", "ERROR1", "ERROR2"})
      if (fields.count(key)) encoder["error"].push_back(fields.at(key));
  }
  const auto prefix = "ec" + std::to_string(address.master) + ".s" +
    std::to_string(address.position) + ".";
  if (!encoder["position"] || encoder["position"].as<std::string>().find(prefix) != 0)
    throw std::runtime_error("Encoder position does not match device: " + device);
  return parseEncoder(encoder);
}
inline System loadYaml(const std::string &path, const std::string &profileDirectory = {}) {
  const auto documents = YAML::LoadAllFromFile(path);
  if (documents.size() != 1) throw std::runtime_error("Expected one YAML document");
  const auto root = documents.front();
  checkKeys(root, {"version", "axes", "ethercat", "signals"});
  if (root["version"].as<int>() != 1) throw std::runtime_error("Unsupported configuration version");
  const auto list = root["axes"];
  if (!list.IsSequence()) throw std::runtime_error("Expected axes sequence");
  System system;
  if (root["ethercat"]) {
    const auto bus = root["ethercat"];
    checkKeys(bus, {"masters"});
    const auto masters = bus["masters"];
    if (!masters.IsSequence()) throw std::runtime_error("Expected masters sequence");
    for (const auto &master : masters) {
      checkKeys(master, {"id", "slaves", "sampleRateHz"});
      Master model{master["id"].as<int>(), {}};
      if (master["sampleRateHz"]) {
        const auto rate = master["sampleRateHz"].as<unsigned>();
        if (!rate || rate > 1000000000u) throw std::runtime_error("Invalid EtherCAT sample rate");
        model.sampleRateHz = rate;
      }
      const auto slaves = master["slaves"];
      if (!slaves.IsSequence()) throw std::runtime_error("Expected slaves sequence");
      for (const auto &slave : slaves) {
        checkKeys(slave, {"id", "name", "type", "motorProfile", "motorProfiles", "reset", "count"});
        if (slave["id"] && slave["id"].as<int>() != static_cast<int>(model.slaves.size()))
          throw std::runtime_error("Slave ID must match physical list position");
        const auto count = slave["count"] ? slave["count"].as<int>() : 1;
        if (count < 1 || count > 65536 || model.slaves.size() + count > 65536 ||
            (count > 1 && slave["name"]))
          throw std::runtime_error("Invalid slave count or repeated named terminal");
        Slave terminal{slave["name"] ? slave["name"].as<std::string>() : std::string{}, slave["type"].as<std::string>(),
          slave["motorProfile"] ? slave["motorProfile"].as<std::string>() : std::string{},
          slave["reset"] ? slave["reset"].as<bool>() : false};
        if (slave["motorProfile"] && terminal.motorProfile.empty())
          throw std::runtime_error("Empty motor profile reference");
        if (slave["motorProfiles"]) {
          const auto bindings = slave["motorProfiles"];
          if (slave["motorProfile"] || !bindings.IsMap() || !bindings.size())
            throw std::runtime_error("Expected nonempty motorProfiles mapping without motorProfile");
          for (const auto &binding : bindings) {
            const auto channel = binding.first.as<unsigned>();
            const auto name = binding.second.as<std::string>();
            if (!channel || channel > maxSdoChannels || name.empty() ||
                !terminal.motorProfiles.emplace(channel, name).second)
              throw std::runtime_error("Invalid or duplicate motor channel binding");
          }
        }
        for (int i = 0; i < count; ++i) model.slaves.push_back(terminal);
      }
      system.topology.push_back(std::move(model));
    }
  }
  if (root["signals"]) {
    const auto signals = root["signals"];
    if (!signals.IsSequence()) throw std::runtime_error("Expected signals sequence");
    for (const auto &signal : signals) {
      checkKeys(signal, {"name", "device", "entry", "direction", "type"});
      system.signals.push_back({signal["name"].as<std::string>(),
        signal["device"].as<std::string>(), signal["entry"].as<std::string>(),
        signal["direction"].as<std::string>(), signal["type"].as<std::string>()});
    }
  }
  for (const auto &item : list) {
    const auto axis = (item["file"] || item["axis"]) ? loadAxisFile(item, path, system.topology) : YAML::Clone(item);
    const auto type = axis["type"].as<std::string>();
    if (type != "virtual" && type != "physical")
      throw std::runtime_error("Only virtual axes or physical axes supported for unknown axis type");
    const auto trajectory = axis["trajectory"];
    checkKeys(trajectory, {"velocity", "acceleration", "deceleration", "jerk", "jogVelocity", "emergencyDeceleration", "type"});
    VirtualAxis common{axis["id"].as<int>(), trajectory["velocity"].as<double>(),
      trajectory["acceleration"].as<double>(), trajectory["deceleration"].as<double>(),
      axis["name"] ? axis["name"].as<std::string>() : std::string{}};
    const auto optional = [&](const char *key) -> std::optional<double> {
      if (trajectory[key]) return trajectory[key].as<double>();
      return std::nullopt;
    };
    if (trajectory["type"]) {
      const auto kind = trajectory["type"].as<std::string>();
      if (kind == "trapezoidal" || kind == "0") common.trajectoryType = 0;
      else if (kind == "sCurve" || kind == "1") common.trajectoryType = 1;
      else throw std::runtime_error("Unsupported trajectory type");
    }
    common.jerk = optional("jerk");
    common.jogVelocity = optional("jogVelocity");
    common.emergencyDeceleration = optional("emergencyDeceleration");
    if (axis["softlimits"]) {
      const auto limits = axis["softlimits"];
      checkKeys(limits, {"enable", "forwardEnable", "backwardEnable", "forward", "backward"});
      SoftLimits s;
      if (limits["enable"]) s.enable = limits["enable"].as<bool>();
      if (limits["forwardEnable"]) s.forwardEnable = limits["forwardEnable"].as<bool>();
      if (limits["backwardEnable"]) s.backwardEnable = limits["backwardEnable"].as<bool>();
      if (limits["forward"]) s.forward = limits["forward"].as<double>();
      if (limits["backward"]) s.backward = limits["backward"].as<double>();
      common.softlimits = s;
    }
    if (axis["monitoring"]) {
      const auto node = axis["monitoring"];
      checkKeys(node, {"lag", "target", "velocity", "velocityDifference", "stall"});
      const auto parse = [&](const char *key) -> std::optional<PositionMonitor> {
        if (!node[key]) return std::nullopt;
        const auto m = node[key];
        if (std::string(key) == "target") checkKeys(m, {"enable", "tolerance", "time", "timeMs", "slaveControlDeadband"});
        else checkKeys(m, {"enable", "tolerance", "time", "timeMs"});
        PositionMonitor result;
        if (m["enable"]) result.enable = m["enable"].as<bool>();
        if (m["tolerance"]) result.tolerance = m["tolerance"].as<double>();
        if (m["time"]) result.time = m["time"].as<int>();
        if (m["timeMs"]) result.time.ms = m["timeMs"].as<double>();
        return result;
      };
      const auto parseVelocity = [&](const char *key) -> std::optional<VelocityMonitor> {
        if (!node[key]) return std::nullopt;
        const auto m = node[key];
        checkKeys(m, {"enable", "max", "time", "timeMs"});
        VelocityMonitor result;
        if (m["enable"]) result.enable = m["enable"].as<bool>();
        if (m["max"]) result.max = m["max"].as<double>();
        if (m["time"]) {
          const auto time = m["time"];
          checkKeys(time, {"trajectory", "drive"});
          if (time["trajectory"]) result.trajectoryTime = time["trajectory"].as<int>();
          if (time["drive"]) result.driveTime = time["drive"].as<int>();
        }
        if (m["timeMs"]) {
          const auto time = m["timeMs"];
          checkKeys(time, {"trajectory", "drive"});
          if (time["trajectory"]) result.trajectoryTime.ms = time["trajectory"].as<double>();
          if (time["drive"]) result.driveTime.ms = time["drive"].as<double>();
        }
        return result;
      };
      common.monitoring = MonitoringConfig{parse("lag"), parse("target"),
        parseVelocity("velocity"), parseVelocity("velocityDifference")};
      if (node["stall"]) {
        const auto m = node["stall"];
        checkKeys(m, {"enable", "time"});
        StallMonitor s;
        if (m["enable"]) s.enable = m["enable"].as<bool>();
        if (m["time"]) {
          const auto time = m["time"];
          checkKeys(time, {"timeout", "timeoutMs", "factor"});
          if (time["timeout"]) s.timeout = time["timeout"].as<int>();
          if (time["timeoutMs"]) s.timeout.ms = time["timeoutMs"].as<double>();
          if (time["factor"]) s.factor = time["factor"].as<double>();
        }
        common.monitoring->stall = s;
      }
      if (node["target"] && node["target"]["slaveControlDeadband"]) {
        const auto d = node["target"]["slaveControlDeadband"];
        checkKeys(d, {"tolerance", "time", "timeMs"});
        PositionMonitor deadband;
        deadband.enable = true;
        deadband.tolerance = d["tolerance"].as<double>();
        if (d["time"]) deadband.time = d["time"].as<int>();
        if (d["timeMs"]) deadband.time.ms = d["timeMs"].as<double>();
        common.monitoring->slaveControlDeadband = deadband;
      }
    }
    if (axis["encoder"] && axis["encoder"]["homing"])
      common.homing = parseEncoderHoming(axis["encoder"]["homing"]);
    if (type == "physical") {
      checkKeys(axis, {"id", "type", "mode", "name", "device", "trajectory", "softlimits", "monitoring", "drive", "encoder", "controller", "input", "encoders"});
      const auto drive = axis["drive"],
                 encoder = axis["encoder"], controller = axis["controller"];
      checkKeys(drive, {"type", "numerator", "denominator", "control", "status", "setpoint", "enable", "enabled", "reduceTorque", "reduceTorqueEnable"});
      checkKeys(controller, {"Kp", "Ki", "Kd"});
      system.axes.emplace_back(PhysicalAxis{
        common.id, axis["name"].as<std::string>(),
        axis["device"].as<std::string>(),
        common.velocity, common.acceleration, common.deceleration,
        drive["numerator"].as<double>(), drive["denominator"] ? std::optional<double>{drive["denominator"].as<double>()} : std::nullopt,
        encoder["numerator"].as<double>(), encoder["denominator"] ? std::optional<double>{encoder["denominator"].as<double>()} : std::nullopt,
        controller["Kp"].as<double>(), controller["Ki"].as<double>(), controller["Kd"].as<double>()});
      auto &entry = system.axes.back();
      entry.common = common;
      auto &hardware = *entry.hardware;
      const auto mode = axis["mode"] ? axis["mode"].as<std::string>() : "CSV";
      if (mode != "CSV" && mode != "CSP") throw std::runtime_error("Expected CSV or CSP axis mode");
      hardware.csp = mode == "CSP";
      if (drive["type"]) hardware.driveType = drive["type"].as<unsigned>();
      const auto readString = [](const YAML::Node &n, const char *key, std::optional<std::string> &value) { if (n[key]) value = n[key].as<std::string>(); };
      const auto readBit = [](const YAML::Node &n, const char *key, std::optional<unsigned> &value) { if (n[key]) value = n[key].as<unsigned>(); };
      readString(drive, "control", hardware.driveControl);
      readString(drive, "status", hardware.driveStatus);
      readString(drive, "setpoint", hardware.driveSetpoint);
      readBit(drive, "enable", hardware.enableBit);
      readBit(drive, "enabled", hardware.enabledBit);
      readBit(drive, "reduceTorque", hardware.reduceTorqueBit);
      static_cast<EncoderConfig &>(hardware) = parseEncoder(encoder);
      if (axis["encoders"]) {
        if (!axis["encoders"].IsSequence()) throw std::runtime_error("Expected encoders sequence");
        for (const auto &item : axis["encoders"]) {
          hardware.additionalEncoders.push_back(parseAdditionalEncoder(item, system.topology, profileDirectory));
        }
      }
      if (drive["reduceTorqueEnable"]) hardware.reduceTorqueEnable = drive["reduceTorqueEnable"].as<bool>();
      if (axis["input"]) {
        const auto input = axis["input"];
        checkKeys(input, {"limit", "home", "interlock", "homePolarity", "interlockPolarity"});
        auto &hw = *entry.hardware;
        if (input["home"]) hw.homeInput = input["home"].as<std::string>();
        if (input["interlock"]) hw.interlockInput = input["interlock"].as<std::string>();
        if (input["homePolarity"]) hw.homePolarity = input["homePolarity"].as<int>();
        if (input["interlockPolarity"]) hw.interlockPolarity = input["interlockPolarity"].as<int>();
        if (input["limit"]) {
          const auto l = input["limit"];
          checkKeys(l, {"forward", "backward", "forwardPolarity", "backwardPolarity", "latchInput"});
          if (l["forward"]) hw.forwardInput = l["forward"].as<std::string>();
          if (l["backward"]) hw.backwardInput = l["backward"].as<std::string>();
          if (l["forwardPolarity"]) hw.forwardPolarity = l["forwardPolarity"].as<int>();
          if (l["backwardPolarity"]) hw.backwardPolarity = l["backwardPolarity"].as<int>();
          if (l["latchInput"]) hw.latchLimit = l["latchInput"].as<bool>();
        }
      }
      continue;
    }
    checkKeys(axis, {"id", "type", "name", "trajectory", "softlimits", "monitoring", "encoder"});
    if (axis["encoder"]) checkKeys(axis["encoder"], {"homing"});
    system.axes.push_back(common);
  }
  const auto error = validate(system);
  if (!error.empty()) throw std::runtime_error(error);
  return system;
}
}
