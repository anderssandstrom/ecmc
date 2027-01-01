#include "nativePdoIndex.h"
#include "nativeYamlConfig.h"
#include "nativeMotorProfile.h"
#include "nativeAxisPlan.h"
#include <chrono>
#include <fstream>
#include <cstdio>
using namespace ecmcNativeConfig;
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "Failed line %d\n", __LINE__); return 1; } } while (0)
int main() {
  AxisConfig tuning{1, 500, 2000, 1000, "test"};
  const auto defaultPlan = planTrajectory(tuning);
  CHECK(defaultPlan.at(3) == "Cfg.SetAxisJerk(1,2000)");
  CHECK(defaultPlan.at(4) == "Cfg.SetAxisEmergDeceleration(1,10000)");
  CHECK(defaultPlan.at(5) == "Cfg.SetAxisJogVel(1,500)");
  tuning.jerk = 10;
  tuning.jogVelocity = 5;
  tuning.emergencyDeceleration = 3000;
  const auto tuned = planTrajectory(tuning);
  CHECK(tuned.at(3) == "Cfg.SetAxisJerk(1,10)");
  CHECK(tuned.at(4) == "Cfg.SetAxisEmergDeceleration(1,3000)");
  CHECK(tuned.at(5) == "Cfg.SetAxisJogVel(1,5)");
  CHECK(planAxisCreation(tuning, true) == "Cfg.CreateAxis(1,1,0,0)");
  tuning.trajectoryType = 1;
  CHECK(planAxisCreation(tuning, true) == "Cfg.CreateAxis(1,1,0,1)");
  CHECK(planAxisCreation(tuning, false) == "Cfg.CreateAxis(1,2,0,1)");
  tuning.trajectoryType = 2;
  CHECK(!validateTrajectory(tuning).empty());
  tuning.trajectoryType = 0;
  tuning.softlimits = SoftLimits{true, true, true, 100, -100};
  const auto limits = planSoftLimits(tuning);
  CHECK(limits.at(0) == "Cfg.SetAxisSoftLimitPosFwd(1,100)");
  CHECK(limits.at(1) == "Cfg.SetAxisSoftLimitPosBwd(1,-100)");
  CHECK(limits.at(2) == "Cfg.SetAxisEnableSoftLimitFwd(1,1)");
  CHECK(limits.at(3) == "Cfg.SetAxisEnableSoftLimitBwd(1,1)");
  tuning.softlimits->backward = 101;
  CHECK(!validateSoftLimits(tuning).empty());
  tuning.softlimits.reset();
  tuning.monitoring = MonitoringConfig{PositionMonitor{true, 3, 10}, PositionMonitor{true, 0.5, 20}};
  const auto monitoring = planMonitoring(tuning);
  CHECK(monitoring.at(0) == "Cfg.SetAxisMonPosLagTol(1,3)");
  CHECK(monitoring.at(2) == "Cfg.SetAxisMonEnableLagMon(1,1)");
  CHECK(monitoring.at(3) == "Cfg.SetAxisMonAtTargetTol(1,0.5)");
  tuning.monitoring->target->time.reset();
  CHECK(!validateMonitoring(tuning).empty());
  tuning.monitoring->target->time = 20;
  tuning.monitoring->velocity = VelocityMonitor{true, 600, 10, 20};
  tuning.monitoring->velocityDifference = VelocityMonitor{true, 50, 5, 15};
  const auto velocityMonitoring = planMonitoring(tuning);
  CHECK(velocityMonitoring.at(6) == "Cfg.SetAxisMonMaxVel(1,600)");
  CHECK(velocityMonitoring.at(9) == "Cfg.SetAxisMonEnableMaxVel(1,1)");
  CHECK(velocityMonitoring.at(10) == "Cfg.SetAxisMonVelDiffTol(1,50)");
  CHECK(velocityMonitoring.at(13) == "Cfg.SetAxisMonEnableVelocityDiff(1,1)");
  tuning.monitoring->stall = StallMonitor{true, 100, 2};
  tuning.monitoring->slaveControlDeadband = PositionMonitor{true, 0.25, 10};
  const auto fullMonitoring = planMonitoring(tuning);
  CHECK(fullMonitoring.at(14) == "Cfg.SetAxisMonStallMinTimeOut(1,100)");
  CHECK(fullMonitoring.at(16) == "Cfg.SetAxisMonEnableStallMon(1,1)");
  CHECK(fullMonitoring.at(17) == "Cfg.SetAxisMonSlvCtrlDbTol(1,0.25)");
  CHECK(fullMonitoring.at(18) == "Cfg.SetAxisMonSlvCtrlDbTime(1,10)");
  tuning.monitoring->velocity->trajectoryTime = -1;
  CHECK(!validateMonitoring(tuning).empty());
  tuning.monitoring->velocity->trajectoryTime = 10;
  const auto savedFrequency = mcuFrequency;
  mcuFrequency = 500;
  auto &delay = tuning.monitoring->lag->time;
  delay.reset();
  delay.ms = 5;
  CHECK(delay.value_or(0) == 3);
  mcuFrequency = 2000;
  CHECK(delay.value_or(0) == 10);
  delay.cycles = 5;
  CHECK(!validateMonitoring(tuning).empty());
  delay.reset();
  delay.ms = -1;
  CHECK(!validateMonitoring(tuning).empty());
  mcuFrequency = savedFrequency;
  tuning.monitoring.reset();
  HomingConfig home;
  home.type = 1;
  home.position = -30;
  home.velocityTo = 100;
  home.postMoveEnable = true;
  tuning.homing = home;
  CHECK(!validateHoming(tuning).empty());
  tuning.homing->postMovePosition = 10;
  const auto homing = planHoming(tuning);
  CHECK(homing.at(0) == "Cfg.SetAxisHomePosition(1,-30)");
  CHECK(homing.at(2) == "Cfg.SetAxisHomeVelOffCam(1,100)");
  CHECK(homing.back() == "Cfg.SetAxisHomeSeqId(1,1)");
  tuning.homing.reset();
  tuning.jerk = -1;
  CHECK(!validateTrajectory(tuning).empty());
  const auto yamlPath = std::filesystem::temp_directory_path() /
    ("ecmc-native-axis-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + ".yaml");
  {
    std::ofstream yaml(yamlPath);
    yaml << R"(version: 1
axes:
  - {id: 1, type: virtual, trajectory: {type: sCurve, velocity: 500, acceleration: 2000, deceleration: 1000, jerk: 10, jogVelocity: 5, emergencyDeceleration: 3000}}
  - {id: 2, type: physical, name: drive, device: drive, trajectory: {velocity: 500, acceleration: 2000, deceleration: 1000, jerk: 10, jogVelocity: 5, emergencyDeceleration: 3000}, drive: {numerator: 3600}, encoder: {numerator: 360}, controller: {Kp: 10, Ki: 0.2, Kd: 0}}
)";
  }
  const auto mixedAxes = loadYaml(yamlPath.string());
  std::filesystem::remove(yamlPath);
  CHECK(mixedAxes.axes.size() == 2);
  CHECK(!mixedAxes.axes.at(0).hardware);
  CHECK(mixedAxes.axes.at(0).common.trajectoryType == 1);
  CHECK(mixedAxes.axes.at(1).hardware.has_value());
  CHECK(planTrajectory(mixedAxes.axes.at(0).common) == tuned);
  CHECK(planTrajectory(mixedAxes.axes.at(1).physical()).at(3) == "Cfg.SetAxisJerk(2,10)");
  auto duplicate = mixedAxes;
  duplicate.axes.at(1).common.id = 1;
  CHECK(!validate(duplicate).empty());
  const auto catalog = parseCatalog(YAML::Load(R"(
version: 1
profiles:
  EK1100: {vendor: 0x2, product: 0x044c2c52, portWiringCheck: true, entries: []}
  EL2008:
    vendor: 0x2
    product: 0x07d83052
    direction: output
    syncManager: 0
    entries: [{name: binaryOutput01, alias: BO01, pdo: 0x1600, index: 0x7000, subindex: 1, type: B1}]
)"));
  CHECK(catalog.at("EK1100").portWiringCheck);
  CHECK(catalog.at("EL2008").product == 0x07d83052);
  CHECK(catalog.at("EL2008").entries.at(0).index == 0x7000);
  validateProfiles({{0, {{"coupler", "EK1100"}, {"outputs", "EL2008"}}}}, catalog);
  const auto plan = planBus({{0, {{"coupler", "EK1100"}, {"outputs", "EL2008"}}}}, catalog);
  const std::vector<std::string> expected{
    "Cfg.EcSetMaster(0)",
    "Cfg.EcSlaveVerify(0,0,0x2,0x44c2c52)",
    "Cfg.EcAddSlave(0,0,0x2,0x44c2c52)",
    "Cfg.EcSetSlavePortWiringCheckEnable(0,1)",
    "Cfg.EcSlaveVerify(0,1,0x2,0x7d83052)",
    "Cfg.EcAddEntryDT(1,0x2,0x7d83052,1,0,0x1600,0x7000,0x1,B1,binaryOutput01)",
    "Cfg.EcAddEntryAlias(1,binaryOutput01,BO01)",
    "Cfg.EcApplyConfig(1)"
  };
  CHECK(plan == expected);
  auto individual = parseIndividualHardware(YAML::Load(R"(
version: 1
type: EK1100
vendor: 0x2
product: 0x044c2c52
portWiringCheck: true
syncManagers: []
)"));
  const auto output = parseIndividualHardware(YAML::Load(R"(
version: 1
type: EL2008
vendor: 0x2
product: 0x07d83052
syncManagers:
  - id: 0
    direction: output
    entries: [{name: binaryOutput01, aliases: [BO01], pdo: 0x1600, index: 0x7000, subindex: 0x1, type: B1}]
)"));
  individual.insert(output.begin(), output.end());
  CHECK(planBus({{0, {{"coupler", "EK1100"}, {"outputs", "EL2008"}}}}, individual) == expected);
  const auto index = indexPdos({{0, {{"coupler", "EK1100"}, {"outputs", "EL2008"}}}}, catalog);
  CHECK(resolvePdo(index, "outputs", "BO01", "output", "B1").path() == "ec0.s1.binaryOutput01");
  CHECK(resolvePdo(index, "outputs", "binaryOutput01", "output", "B1").path() == "ec0.s1.binaryOutput01");
  const auto moved = indexPdos({{0, {{"outputs", "EL2008"}}}}, catalog);
  CHECK(resolvePdo(moved, "outputs", "BO01", "output", "B1").path() == "ec0.s0.binaryOutput01");
  for (const auto &entry : {"missing", "BO01"}) {
    bool failed = false;
    try { resolvePdo(index, "outputs", entry, "input", "B1"); }
    catch (const std::runtime_error &) { failed = true; }
    CHECK(failed);
  }
  bool wrongType = false;
  try { resolvePdo(index, "outputs", "BO01", "output", "U16"); }
  catch (const std::runtime_error &) { wrongType = true; }
  CHECK(wrongType);
  const auto mixed = parseIndividualHardware(YAML::Load(R"(
version: 1
type: Mixed
vendor: 2
product: 3
syncManagers:
  - id: 2
    direction: output
    entries: [{name: out, aliases: [enable, enable2], pdo: 0x1600, index: 0x7000, subindex: 1, type: U16}]
  - id: 3
    direction: input
    entries: [{name: in, pdo: 0x1a00, index: 0x6000, subindex: 1, type: S16, updateInRealtime: false}]
)"));
  const Topology mixedBus{{0, {{"device", "Mixed"}}}};
  const auto mixedPlan = planBus(mixedBus, mixed);
  CHECK(mixedPlan.size() == 7);
  CHECK(mixedPlan.at(2) == "Cfg.EcAddEntryDT(0,0x2,0x3,1,2,0x1600,0x7000,0x1,U16,out)");
  CHECK(mixedPlan.at(5) == "Cfg.EcAddEntryDT(0,0x2,0x3,2,3,0x1a00,0x6000,0x1,S16,in,0)");
  const auto mixedIndex = indexPdos(mixedBus, mixed);
  CHECK(resolvePdo(mixedIndex, "device", "enable2", "output", "U16").path() == "ec0.s0.out");
  CHECK(resolvePdo(mixedIndex, "device", "in", "input", "S16").path() == "ec0.s0.in");
  // New types are available to the offline bus planner, not to hardware startup.
  const Topology extendedBus{{0, {{"device", "Extended"}}}};
  for (const std::string type : {"B2", "B3", "B4", "U8", "S8", "F32", "F64",
                                  "S8_TO_U8", "S16_TO_U16", "S32_TO_U32", "S64_TO_U64"}) {
    const auto extended = parseIndividualHardware(YAML::Load(
      "version: 1\ntype: Extended\nvendor: 2\nproduct: 3\nsyncManagers:\n"
      "  - {id: 3, direction: input, entries: [{name: value, pdo: 0x1a00, "
      "index: 0x6000, subindex: 1, type: " + type + "}]}\n"));
    CHECK(planBus(extendedBus, extended).at(2) ==
          "Cfg.EcAddEntryDT(0,0x2,0x3,2,3,0x1a00,0x6000,0x1," + type + ",value)");
    CHECK(resolvePdo(indexPdos(extendedBus, extended), "device", "value", "input", type).entry.type == type);
    bool blocked = false;
    try { requireExecutableBus(extendedBus, extended); }
    catch (const std::runtime_error &) { blocked = true; }
    CHECK(blocked);
  }
  CHECK(!supportedPdoType("B5"));
  CHECK(!supportedPdoType("U24"));
  CHECK(!supportedPdoType("NONE"));
  const auto offline = parseIndividualHardware(YAML::Load(
    "version: 1\ntype: Extended\nvendor: 2\nproduct: 3\nofflineOnly: true\nsyncManagers: []\n"));
  CHECK(offline.at("Extended").offlineOnly);
  CHECK(!planBus(extendedBus, offline).empty());
  bool offlineBlocked = false;
  try { requireExecutableBus(extendedBus, offline); }
  catch (const std::runtime_error &error) {
    offlineBlocked = std::string(error.what()).find("offline-only") != std::string::npos;
  }
  CHECK(offlineBlocked);
  const auto legacyOffline = parseCatalog(YAML::Load(
    "version: 1\nprofiles:\n  Extended: {vendor: 2, product: 3, offlineOnly: true, entries: []}\n"));
  CHECK(legacyOffline.at("Extended").offlineOnly);
  CHECK(planBus(extendedBus, legacyOffline) == planBus(extendedBus, offline));
  offlineBlocked = false;
  try { requireExecutableBus(extendedBus, legacyOffline); }
  catch (const std::runtime_error &) { offlineBlocked = true; }
  CHECK(offlineBlocked);
  // Existing profiles and explicitly false flags retain their old behavior.
  CHECK(!mixed.at("Mixed").offlineOnly);
  requireExecutableBus(mixedBus, mixed);
  const auto qualified = parseIndividualHardware(YAML::Load(
    "version: 1\ntype: Extended\nvendor: 2\nproduct: 3\nofflineOnly: false\nsyncManagers: []\n"));
  requireExecutableBus(extendedBus, qualified);
  bool rejected = false;
  try { validateProfiles({{0, {{"missing", "unknown"}}}}, catalog); }
  catch (const std::runtime_error &) { rejected = true; }
  CHECK(rejected);
  const auto motor = parseMotorProfile(YAML::Load(R"(
version: 1
name: motor
hardwareType: EL7041
sdo: [{index: 0x8010, subindex: 1, type: U16, value: 2000}]
)"));
  CHECK(motor.sdo.at(0).value == 2000);
  validateMotorCompatibility(motor, {"drive", "EL7041"});
  bool mismatch = false;
  try { validateMotorCompatibility(motor, {"drive", "EL2008"}); }
  catch (const std::runtime_error &) { mismatch = true; }
  CHECK(mismatch);
  for (const auto *entries : {
      "[{index: 0x8010, subindex: 1, type: U16, value: 65536}]",
      "[{index: 0x8010, subindex: 1, type: U16, value: -1}]",
      "[{index: 0x8010, subindex: 1, type: S16, value: 1}]",
      "[{index: 0x8010, subindex: 1, type: U16, value: 1}, {index: 0x8010, subindex: 1, type: U16, value: 2}]"}) {
    bool invalid = false;
    try { parseMotorProfile(YAML::Load(std::string("version: 1\nname: motor\nhardwareType: EL7041\nsdo: ") + entries)); }
    catch (const std::exception &) { invalid = true; }
    CHECK(invalid);
  }
  const auto driveCatalog = parseIndividualHardware(YAML::Load(R"(
version: 1
type: EL7041
vendor: 2
product: 3
requiresSdoSettings: true
motorSettings:
  allowReset: true
  requiredSdo:
    - {index: 0x8010, subindex: 1, type: U16, min: 1}
    - {index: 0x8010, subindex: 2, type: U16, maxFrom: {index: 0x8010, subindex: 1}}
    - {index: 0x8010, subindex: 3, type: U16, min: 1}
    - {index: 0x8010, subindex: 4, type: U16, min: 1}
    - {index: 0x8010, subindex: 6, type: U16, min: 1}
syncManagers: []
)"));
  auto completeMotor = motor;
  completeMotor.sdo = {{0x8010,1,2000},{0x8010,2,500},{0x8010,3,48000},
                       {0x8010,4,160},{0x8010,6,200}};
  const Topology driveBus{{0, {{"drive", "EL7041", "motor"}}}};
  const MotorCatalog motors{{"motor", completeMotor}};
  const auto drivePlan = planBus(driveBus, driveCatalog, motors);
  const std::vector<std::string> expectedDrive{
    "Cfg.EcSetMaster(0)", "Cfg.EcSlaveVerify(0,0,0x2,0x3)",
    "Cfg.EcAddSlave(0,0,0x2,0x3)", "Cfg.EcSetSlaveNeedSDOSettings(0,1,1)",
    "Cfg.EcAddSdo(0,0x8010,0x1,2000,2)", "Cfg.EcAddSdo(0,0x8010,0x2,500,2)",
    "Cfg.EcAddSdo(0,0x8010,0x3,48000,2)", "Cfg.EcAddSdo(0,0x8010,0x4,160,2)",
    "Cfg.EcAddSdo(0,0x8010,0x6,200,2)",
    "Cfg.EcSetSlaveSDOSettingsDone(0,1,1)", "Cfg.EcApplyConfig(1)"};
  CHECK(drivePlan == expectedDrive);
  auto resetBus = driveBus;
  resetBus.front().slaves.front().reset = true;
  auto expectedReset = expectedDrive;
  expectedReset.insert(expectedReset.begin() + 2, "Cfg.EcWriteSdo(0,0x1011,0x1,1684107116,4)");
  CHECK(planBus(resetBus, driveCatalog, motors) == expectedReset);
  resetBus.front().slaves.front().motorProfile.clear();
  bool resetRejected = false;
  try { planBus(resetBus, driveCatalog, motors); }
  catch (const std::runtime_error &) { resetRejected = true; }
  CHECK(resetRejected);
  bool incomplete = false;
  try { planBus(driveBus, driveCatalog, {{"motor", motor}}); }
  catch (const std::runtime_error &) { incomplete = true; }
  CHECK(incomplete);
  for (const auto invalid : {MotorSdo{0x8010,1,0}, MotorSdo{0x8010,2,2001},
                              MotorSdo{0x8010,3,0}, MotorSdo{0x8010,4,0},
                              MotorSdo{0x8010,6,0}}) {
    auto badMotor = completeMotor;
    for (auto &sdo : badMotor.sdo)
      if (sdo.subindex == invalid.subindex) sdo = invalid;
    bool electrical = false;
    try { planBus(driveBus, driveCatalog, {{"motor", badMotor}}); }
    catch (const std::runtime_error &) { electrical = true; }
    CHECK(electrical);
  }
  bool blocked = false;
  try { requireExecutableBus(driveBus, driveCatalog); }
  catch (const std::runtime_error &) { blocked = true; }
  CHECK(blocked);
  // No terminal-specific C++ mapping is needed for an arbitrary hardware name.
  const auto genericCatalog = parseIndividualHardware(YAML::Load(R"(
version: 1
type: NewDrive
vendor: 2
product: 4
requiresSdoSettings: true
motorSettings:
  requiredSdo:
    - {index: 0x9000, subindex: 1, type: U32, min: 1}
    - {index: 0x9000, subindex: 2, type: U8, maxFrom: {index: 0x9000, subindex: 1}}
syncManagers: []
)"));
  const auto genericMotor = parseMotorProfile(YAML::Load(R"(
version: 1
name: genericMotor
hardwareType: NewDrive
sdo:
  - {index: 0x9000, subindex: 1, type: U32, value: 100000}
  - {index: 0x9000, subindex: 2, type: U8, value: 8}
)"));
  const Topology genericBus{{0, {{"newDrive", "NewDrive", "genericMotor"}}}};
  const auto genericPlan = planBus(genericBus, genericCatalog, {{"genericMotor", genericMotor}});
  for (const auto *command : {"Cfg.EcAddSdo(0,0x9000,0x1,100000,4)",
      "Cfg.EcAddSdo(0,0x9000,0x2,8,1)", "Cfg.EcSetSlaveSDOSettingsDone(0,1,1)"})
    CHECK(std::find(genericPlan.begin(), genericPlan.end(), command) != genericPlan.end());
  auto wrongMotor = genericMotor;
  wrongMotor.sdo.front().bytes = 2;
  wrongMotor.sdo.front().value = 100;
  bool wrongMotorType = false;
  try { planBus(genericBus, genericCatalog, {{"genericMotor", wrongMotor}}); }
  catch (const std::runtime_error &) { wrongMotorType = true; }
  CHECK(wrongMotorType);
  auto noPolicy = genericCatalog;
  noPolicy.at("NewDrive").motorSettings.reset();
  bool missingPolicy = false;
  try { planBus(genericBus, noPolicy, {{"genericMotor", genericMotor}}); }
  catch (const std::runtime_error &) { missingPolicy = true; }
  CHECK(missingPolicy);
  // Multi-channel hardware is described entirely by catalog data; each channel
  // has an independent mandatory SDO policy and completion marker.
  const auto dualCatalog = parseIndividualHardware(YAML::Load(R"(
version: 1
type: DualDrive
vendor: 2
product: 5
requiredSdoChannels: [2, 1]
motorSettingsByChannel:
  1:
    requiredSdo: [{index: 0x9000, subindex: 1, type: U16, min: 1}]
  2:
    requiredSdo: [{index: 0x9100, subindex: 1, type: U16, min: 1}]
syncManagers: []
)"));
  const MotorCatalog dualMotors{
    {"first", {"first", "DualDrive", {{0x9000, 1, 200}}}},
    {"second", {"second", "DualDrive", {{0x9100, 1, 300}}}}
  };
  {
    std::ofstream yaml(yamlPath);
    yaml << R"(version: 1
ethercat:
  masters:
    - id: 0
      slaves:
        - name: dual
          type: DualDrive
          motorProfiles: {1: first, 2: second}
axes: []
)";
  }
  const auto dualSystem = loadYaml(yamlPath.string());
  std::filesystem::remove(yamlPath);
  const auto dualPlan = planBus(dualSystem.topology, dualCatalog, dualMotors);
  const std::vector<std::string> expectedDual{
    "Cfg.EcSetMaster(0)", "Cfg.EcSlaveVerify(0,0,0x2,0x5)", "Cfg.EcAddSlave(0,0,0x2,0x5)",
    "Cfg.EcSetSlaveNeedSDOSettings(0,1,1)", "Cfg.EcSetSlaveNeedSDOSettings(0,2,1)",
    "Cfg.EcAddSdo(0,0x9000,0x1,200,2)", "Cfg.EcSetSlaveSDOSettingsDone(0,1,1)",
    "Cfg.EcAddSdo(0,0x9100,0x1,300,2)", "Cfg.EcSetSlaveSDOSettingsDone(0,2,1)",
    "Cfg.EcApplyConfig(1)"};
  CHECK(dualPlan == expectedDual);
  auto partialDual = dualSystem.topology;
  partialDual.front().slaves.front().motorProfiles.erase(2);
  const auto partialPlan = planBus(partialDual, dualCatalog, dualMotors);
  CHECK(std::find(partialPlan.begin(), partialPlan.end(), "Cfg.EcSetSlaveNeedSDOSettings(0,2,1)") != partialPlan.end());
  CHECK(std::find(partialPlan.begin(), partialPlan.end(), "Cfg.EcSetSlaveSDOSettingsDone(0,2,1)") == partialPlan.end());
  const auto invalidDualPlan = [&](const Topology &topology, const MotorCatalog &catalog) {
    try { planBus(topology, dualCatalog, catalog); }
    catch (const std::runtime_error &) { return true; }
    return false;
  };
  auto wrongChannel = dualSystem.topology;
  wrongChannel.front().slaves.front().motorProfiles.emplace(3, "second");
  CHECK(invalidDualPlan(wrongChannel, dualMotors));
  auto conflict = dualSystem.topology;
  conflict.front().slaves.front().motorProfile = "first";
  CHECK(invalidDualPlan(conflict, dualMotors));
  auto crossWrite = dualMotors;
  crossWrite.at("first").sdo.push_back({0x9100, 1, 500});
  CHECK(invalidDualPlan(partialDual, crossWrite));
  auto invalidSecond = dualMotors;
  invalidSecond.at("second").sdo.front().value = 0;
  CHECK(invalidDualPlan(dualSystem.topology, invalidSecond));
  bool blockedDual = false;
  try { requireExecutableBus(dualSystem.topology, dualCatalog); }
  catch (const std::runtime_error &) { blockedDual = true; }
  CHECK(blockedDual);
  for (const auto *invalid : {"[0]", "[257]", "[1, 1]", "[]", "1"}) {
    bool rejectedChannels = false;
    try {
      parseIndividualHardware(YAML::Load(
        std::string("version: 1\ntype: DualDrive\nvendor: 2\nproduct: 5\nsyncManagers: []\nrequiredSdoChannels: ") + invalid));
    } catch (const std::exception &) { rejectedChannels = true; }
    CHECK(rejectedChannels);
  }
  // Existing one-channel catalogs and topology motorProfile syntax remain supported.
  CHECK(planBus(driveBus, driveCatalog, motors) == expectedDrive);
  // Canonical CSP startup, with a minimal PDO mapping; published catalog is tested separately.
  const auto servoCatalog = parseIndividualHardware(YAML::Load(R"(
version: 1
type: EL7211-9014_CSP_ALL
vendor: 2
product: 0x1c2b3052
requiresSdoSettings: true
startup:
  resetRequired: true
  immediateSdo:
    - {index: 0x8008, subindex: 1, type: U8, value: 1}
    - {index: 0x8008, subindex: 2, type: U8, value: 1}
    - {index: 0x8008, subindex: 3, type: U8, value: 1}
    - {index: 0x8010, subindex: 0x39, type: U8, value: 2}
    - {index: 0x8010, subindex: 0x3a, type: U8, value: 4}
    - {index: 0x8010, subindex: 0x14, type: U32, value: 50}
    - {index: 0x8010, subindex: 0x15, type: U32, value: 50}
  dc: {assignActivate: 0x700}
  watchdog: {divider: 2498, intervals: 2000}
  queuedSdo:
    - {index: 0x8011, subindex: 0x11, type: U32, value: 1000}
    - {index: 0x1c32, subindex: 2, type: U32, value: cycleNs}
    - {index: 0x1c33, subindex: 2, type: U32, value: cycleNs}
    - {index: 0x7010, subindex: 3, type: U8, value: 8}
  delaySeconds: 10
syncManagers:
  - id: 2
    direction: output
    entries: [{name: driveControl01, pdo: 0x1600, index: 0x7010, subindex: 1, type: U16}]
)"));
  Topology servoBus{{0, {{"servo", "EL7211-9014_CSP_ALL", "", true}}, 1000}};
  const std::vector<std::string> expectedServo{
    "Cfg.SetSampleRate(1000)", "Cfg.EcSetMaster(0)", "Cfg.EcSlaveVerify(0,0,0x2,0x1c2b3052)",
    "Cfg.EcWriteSdo(0,0x1011,0x1,1684107116,4)",
    "Cfg.EcWriteSdo(0,0x8008,0x1,1,1)",
    "Cfg.EcWriteSdo(0,0x8008,0x2,1,1)",
    "Cfg.EcWriteSdo(0,0x8008,0x3,1,1)",
    "Cfg.EcWriteSdo(0,0x8010,0x39,2,1)",
    "Cfg.EcWriteSdo(0,0x8010,0x3a,4,1)",
    "Cfg.EcWriteSdo(0,0x8010,0x14,50,4)",
    "Cfg.EcWriteSdo(0,0x8010,0x15,50,4)",
    "Cfg.EcAddEntryDT(0,0x2,0x1c2b3052,1,2,0x1600,0x7010,0x1,U16,driveControl01)",
    "Cfg.EcSetSlaveNeedSDOSettings(0,1,1)",
    "Cfg.EcSlaveConfigDC(0,0x700,1000000,500000,0,0)",
    "Cfg.EcSlaveConfigWatchDog(0,2498,2000)",
    "Cfg.EcAddSdo(0,0x8011,0x11,1000,4)",
    "Cfg.EcAddSdo(0,0x1c32,0x2,1000000,4)",
    "Cfg.EcAddSdo(0,0x1c33,0x2,1000000,4)",
    "Cfg.EcAddSdo(0,0x7010,0x3,8,1)",
    "Cfg.EcSetDelayECOkAtStartup(10000)", "Cfg.EcApplyConfig(1)"};
  CHECK(planBus(servoBus, servoCatalog) == expectedServo);
  servoBus.front().sampleRateHz = 2000;
  const auto fastServoPlan = planBus(servoBus, servoCatalog);
  for (const auto *command : {"Cfg.SetSampleRate(2000)", "Cfg.EcSlaveConfigDC(0,0x700,500000,250000,0,0)",
      "Cfg.EcAddSdo(0,0x1c32,0x2,500000,4)", "Cfg.EcAddSdo(0,0x1c33,0x2,500000,4)",
      "Cfg.EcSlaveConfigWatchDog(0,2498,2000)", "Cfg.EcSetDelayECOkAtStartup(20000)"})
    CHECK(std::find(fastServoPlan.begin(), fastServoPlan.end(), command) != fastServoPlan.end());
  servoBus.front().sampleRateHz.reset();
  bool servoGuarded = false;
  try { requireExecutableBus(servoBus, servoCatalog); }
  catch (const std::runtime_error &) { servoGuarded = true; }
  CHECK(servoGuarded);
  servoBus.front().sampleRateHz = 3000;
  bool badRate = false;
  try { planBus(servoBus, servoCatalog); }
  catch (const std::runtime_error &) { badRate = true; }
  CHECK(badRate);
  servoBus.front().sampleRateHz = 1000;
  servoBus.front().slaves.front().reset = false;
  bool resetRequired = false;
  try { planBus(servoBus, servoCatalog); }
  catch (const std::runtime_error &) { resetRequired = true; }
  CHECK(resetRequired);
  for (const auto *badStartup : {
      "immediateSdo: [{index: 0x1011, subindex: 1, type: U32, value: 1684107116}]",
      "immediateSdo: [{index: 0x8008, subindex: 1, type: U8, value: 256}]",
      "immediateSdo: [{index: 0x8008, subindex: 1, type: U32, value: cycleNs}]",
      "queuedSdo: [{index: 0x1c32, subindex: 2, type: U16, value: cycleNs}]",
      "watchdog: {divider: 2498, intervals: 0}"}) {
    bool invalid = false;
    try { parseStartup(YAML::Load(badStartup)); }
    catch (const std::exception &) { invalid = true; }
    CHECK(invalid);
  }
  // Multi-rate DC and timing data are declarative, not terminal-specific.
  const auto timingCatalog = parseIndividualHardware(YAML::Load(R"(
version: 1
type: TimingDrive
vendor: 2
product: 5
offlineOnly: true
startup:
  dc:
    assignActivate: 0x700
    sync0CycleNs: 62500
    sync0ShiftNs: -100
    sync1CycleNs: {base: cycleNs, offsetNs: -62500}
    sync1ShiftNs: 0
  timing:
    input:
      source: cycleOnly
      override: {cycleOffset: -1, eventOffsetNs: -45100, uncertaintyNs: 31250}
    output:
      source: sync0
      updateDivisor: 2
  queuedSdo:
    - {index: 0x8011, subindex: 0x34, type: U32, value: 3000}
    - {index: 0x8111, subindex: 0x34, type: U32, value: 3000}
  u32SumChecks:
    - {first: {index: 0x8011, subindex: 0x34}, second: {index: 0x8111, subindex: 0x34}, maxEach: 5000, maxSum: 6000}
syncManagers: []
)"));
  Topology timingBus{{0, {{"timed", "TimingDrive"}}, 1000}};
  const std::vector<std::string> expectedTiming{
    "Cfg.SetSampleRate(1000)", "Cfg.EcSetMaster(0)", "Cfg.EcSlaveVerify(0,0,0x2,0x5)",
    "Cfg.EcAddSlave(0,0,0x2,0x5)", "Cfg.EcSlaveConfigDC(0,0x700,62500,-100,937500,0)",
    "Cfg.EcSetSlaveTimingSource(0,1,1)", "Cfg.EcSetSlaveTimingUpdateDivisor(0,1,2)",
    "Cfg.EcSetSlaveTimingSource(0,2,0)", "Cfg.EcSetSlaveTimingOverride(0,2,-1,-45100,31250)",
    "Cfg.EcAddSdo(0,0x8011,0x34,3000,4)", "Cfg.EcAddSdo(0,0x8111,0x34,3000,4)",
    "Cfg.EcAddStartupSdoU32SumCheck(0,0x8011,0x34,0x8111,0x34,5000,6000)", "Cfg.EcApplyConfig(1)"};
  CHECK(planBus(timingBus, timingCatalog) == expectedTiming);
  timingBus.front().sampleRateHz = 2000;
  auto expectedFaster = expectedTiming;
  expectedFaster[0] = "Cfg.SetSampleRate(2000)";
  expectedFaster[4] = "Cfg.EcSlaveConfigDC(0,0x700,62500,-100,437500,0)";
  CHECK(planBus(timingBus, timingCatalog) == expectedFaster);
  timingBus.front().sampleRateHz = 512; // Integral but odd period; no half-cycle expression.
  auto expectedOdd = expectedTiming;
  expectedOdd[0] = "Cfg.SetSampleRate(512)";
  expectedOdd[4] = "Cfg.EcSlaveConfigDC(0,0x700,62500,-100,1890625,0)";
  CHECK(planBus(timingBus, timingCatalog) == expectedOdd);
  const auto invalidTimingPlan = [&](const Topology &bus, const HardwareCatalog &catalog) {
    try { planBus(bus, catalog); }
    catch (const std::runtime_error &) { return true; }
    return false;
  };
  timingBus.front().sampleRateHz = 50000; // Negative sync1 result must reject.
  CHECK(invalidTimingPlan(timingBus, timingCatalog));
  timingBus.front().sampleRateHz = 1000;
  auto overCurrent = timingCatalog;
  overCurrent.at("TimingDrive").startup->queuedSdo.at(1).value = 3500;
  CHECK(invalidTimingPlan(timingBus, overCurrent));
  overCurrent.at("TimingDrive").startup->queuedSdo.at(1).value = 6000;
  CHECK(invalidTimingPlan(timingBus, overCurrent));
  auto wrongWidth = timingCatalog;
  wrongWidth.at("TimingDrive").startup->queuedSdo.at(1).bytes = 2;
  CHECK(invalidTimingPlan(timingBus, wrongWidth));
  auto partialCurrent = timingCatalog;
  partialCurrent.at("TimingDrive").startup->queuedSdo.pop_back();
  auto partialTiming = planBus(timingBus, partialCurrent);
  CHECK(std::find(partialTiming.begin(), partialTiming.end(), expectedTiming[11]) != partialTiming.end());
  bool timingGuarded = false;
  timingBus.front().sampleRateHz.reset();
  try { requireExecutableBus(timingBus, timingCatalog); }
  catch (const std::runtime_error &) { timingGuarded = true; }
  CHECK(timingGuarded);
  for (const auto *invalid : {
      "dc: {assignActivate: 0x700, sync0CycleNs: {base: arbitrary, offsetNs: 1}}",
      "dc: {assignActivate: 0x700, sync0ShiftNs: 2147483648}",
      "timing: {input: {source: sync1}}",
      "timing: {input: {updateDivisor: 0}}",
      "timing: {invalid: {source: cycleOnly}}",
      "timing: {input: {override: {cycleOffset: 0, eventOffsetNs: -1, uncertaintyNs: -1}}}",
      "u32SumChecks: [{first: {index: 0x8000, subindex: 1}, second: {index: 0x8000, subindex: 1}, maxEach: 5, maxSum: 6}]",
      "u32SumChecks: [{first: {index: 0x8000, subindex: 1}, second: {index: 0x8100, subindex: 1}, maxEach: 6, maxSum: 5}]"
    }) {
    bool rejectedTiming = false;
    try { parseStartup(YAML::Load(invalid)); }
    catch (const std::exception &) { rejectedTiming = true; }
    CHECK(rejectedTiming);
  }
  CHECK(resolveTimingNs(parseTimingNs(YAML::Load("{base: halfCycleNs, offsetNs: -10}")), 1000000) == 499990);
  // Existing sample-rate-derived CSP plan remains identical.
  const auto axisProfile = parseStepperAxisProfile(YAML::Load(R"(
version: 1
name: EL7041-stepper
hardwareType: EL7041
drive: {type: stepper, control: dc, status: ds, setpoint: vel, enableBit: 0, enabledBit: 1, reduceTorqueBit: 2}
encoder: {position: pos, control: ec, status: es, bits: 16}
limits: {forward: {entry: ds, bit: 12}, backward: {entry: ds, bit: 11}}
)"));
  const auto axisHardware = parseIndividualHardware(YAML::Load(R"(
version: 1
type: EL7041
vendor: 2
product: 3
syncManagers:
  - id: 2
    direction: output
    entries:
      - {name: dc, pdo: 0x1600, index: 0x7000, subindex: 1, type: U16}
      - {name: vel, pdo: 0x1601, index: 0x7000, subindex: 2, type: S16}
      - {name: ec, pdo: 0x1602, index: 0x7000, subindex: 3, type: U16}
  - id: 3
    direction: input
    entries:
      - {name: ds, pdo: 0x1a00, index: 0x6000, subindex: 1, type: U16}
      - {name: pos, pdo: 0x1a01, index: 0x6000, subindex: 2, type: U16}
      - {name: es, pdo: 0x1a02, index: 0x6000, subindex: 3, type: U16}
      - {name: pos32, pdo: 0x1a03, index: 0x6000, subindex: 4, type: S32}
      - {name: pos64, pdo: 0x1a04, index: 0x6000, subindex: 5, type: U64}
)"));
  const auto resolved = resolveStepperAxis(axisProfile, driveBus, axisHardware, "drive");
  CHECK(resolved.enable == "ec0.s0.dc.0");
  CHECK(resolved.forward == "ec0.s0.ds.12");
  CHECK(resolved.setpoint == "ec0.s0.vel");
  const PhysicalAxis physical{1, "rotation", "drive", 500, 2000, 2000,
                              3600, 32768, 360, 12800, 10, 0.2, 0};
  const AxisProfileCatalog profiles{{"EL7041", axisProfile}};
  CHECK(resolvePhysicalAxis(physical, driveBus, axisHardware, profiles).forward ==
        resolved.forward);
  auto numericAxis = physical;
  numericAxis.device = "0";
  const Topology unnamedBus{{0, {{"", "EL7041", "motor"}}}};
  CHECK(resolvePhysicalAxis(numericAxis, unnamedBus, axisHardware, profiles).forward ==
        resolved.forward);
  CHECK(planPhysicalAxisParameters(numericAxis, unnamedBus, axisHardware, profiles) ==
        planPhysicalAxisParameters(physical, driveBus, axisHardware, profiles));
  const auto physicalPlan = planPhysicalAxisParameters(physical, driveBus, axisHardware, profiles);
  CHECK(physicalPlan.at(0) == "Cfg.CreateAxis(1,1,0,0)");
  CHECK(physicalPlan.at(1) == "Cfg.LinkEcEntryToObject(ec0.s0.dc.0,ax1.drv.control)");
  auto inherited = physical;
  inherited.driveDenominator.reset();
  inherited.encoderDenominator.reset();
  auto defaults = profiles;
  defaults.at("EL7041").driveDenominator = 32768;
  defaults.at("EL7041").encoderDenominator = 12800;
  CHECK(planPhysicalAxisParameters(inherited, driveBus, axisHardware, defaults) ==
        planPhysicalAxisParameters(physical, driveBus, axisHardware, profiles));
  auto motorDefaults = motors;
  motorDefaults.at("motor").encoderDenominator = 6400;
  auto overridden = planPhysicalAxisParameters(inherited, driveBus, axisHardware, defaults, motorDefaults);
  CHECK(std::find(overridden.begin(), overridden.end(), "Cfg.SetAxisEncScaleDenom(1,6400)") != overridden.end());
  CHECK(planPhysicalAxisParameters(physical, driveBus, axisHardware, defaults, motorDefaults) ==
        planPhysicalAxisParameters(physical, driveBus, axisHardware, profiles));
  bool missingScale = false;
  try { planPhysicalAxisParameters(inherited, driveBus, axisHardware, profiles); }
  catch (const std::runtime_error &) { missingScale = true; }
  CHECK(missingScale);
  // Exercise the existing profile grammar through the native adapter.
  const auto profileDir = std::filesystem::temp_directory_path() /
    ("ecmc-native-profile-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
  std::filesystem::create_directory(profileDir);
  {
    std::ofstream indexFile(profileDir / "hwProfiles.index");
    indexFile << "EL7041 EL70xx\nNewDrive EL70xx\n";
    std::ofstream profileFile(profileDir / "hwProfileEL70xx.profile");
    profileFile << R"(channels=1
[part=drive mode=CSV]
supported=1
TYPE=0
CONTROL=@p@dc
STATUS=@p@ds
SETPOINT=@p@vel
DENOM=32768
ENABLE=0
ENABLED=1
REDUCE_TORQUE=2
[part=encoder]
supported=1
TYPE=0
BITS=16
DENOM=12800
POSITION=@p@pos
[part=input]
supported=1
FORWARD=@p@ds.12
BACKWARD=@p@ds.11
)";
  }
  auto shared = resolveSharedAxisProfile(profileDir.string(), "EL7041");
  const auto genericShared = resolveSharedAxisProfile(profileDir.string(), "NewDrive");
  CHECK(genericShared.hardwareType == "NewDrive");
  CHECK(genericShared.setpoint == shared.setpoint);
  CHECK(genericShared.encoderDenominator == shared.encoderDenominator);
  // Exercise the new native loader directly, without ECB or IOCSH.
  {
    std::ofstream axisFile(profileDir / "axis.yaml");
    axisFile << R"AXIS(axis: {id: 1, type: joint}
epics: {name: rotation, description: "$(IOC)"}
drive:
  numerator: 3600
  control: ec0.s$(DRV_SLAVE).dc
  status: ec0.s$(DRV_SLAVE).ds
  setpoint: ec0.s$(DRV_SLAVE).vel
  enable: 0
  enabled: 1
  reduceTorque: 2
encoder:
  numerator: 360
  position: ec0.s$(DRV_SLAVE).pos
  bits: 16
  absOffset: 2.5
  allowOverUnderFlow: true
  control: ec0.s$(DRV_SLAVE).ec
  status: ec0.s$(DRV_SLAVE).es
  reset: 0
  warning: 1
  ready: 2
  error: [3, "ec0.s$(DRV_SLAVE).es.4"]
  filter:
    velocity: {size: 25}
    position: {size: 7, enable: false}
  delayComp: {time: 1.25, enable: true}
  latch: {position: "ec0.s$(DRV_SLAVE).pos", control: 5, status: 6, armCmd: 1, armBits: 1}
controller: {Kp: 10, Ki: 0.2, Kd: 0}
trajectory:
  axis: {velocity: 500, acceleration: 2000, deceleration: 2000}
  jog: {velocity: 5}
)AXIS";
    std::ofstream systemFile(profileDir / "system.yaml");
    systemFile << R"(version: 1
ethercat:
  masters:
    - id: 0
      slaves: [{name: drive, type: EL7041}]
axes: [{file: axis.yaml, device: drive}]
)";
  }
  const auto loaded = loadYaml((profileDir / "system.yaml").string());
  CHECK(loaded.axes.size() == 1);
  const auto loadedAxis = loaded.axes.front().physical();
  CHECK(loadedAxis.name == "rotation");
  CHECK(loadedAxis.driveControl.value() == "ec0.s0.dc");
  CHECK(loadedAxis.encoderPosition.value() == "ec0.s0.pos");
  CHECK(loadedAxis.jogVelocity.value() == 5);
  CHECK(loadedAxis.encoderOffset.value() == 2.5);
  CHECK(!loadedAxis.driveDenominator);
  CHECK(expandAxisMacros("ec0.s$(DRV_SLAVE).$(ENTRY)", {{"DRV_SLAVE","2"},{"ENTRY","pos"}}) == "ec0.s2.pos");
  bool undefinedMacro = false;
  try { expandAxisMacros("$(MISSING)", {}); }
  catch (const std::runtime_error &) { undefinedMacro = true; }
  CHECK(undefinedMacro);
  // Embed the exact same legacy document without modifying its contents.
  {
    auto embedded = YAML::LoadFile((profileDir / "system.yaml").string());
    auto item = YAML::LoadFile((profileDir / "axis.yaml").string());
    item["device"] = "drive";
    embedded["axes"][0] = item;
    std::ofstream out(profileDir / "embedded.yaml");
    out << embedded;
  }
  const auto embedded = loadYaml((profileDir / "embedded.yaml").string());
  CHECK(embedded.axes.size() == 1);
  CHECK(embedded.axes.front().physical().name == loadedAxis.name);
  // Legacy encoder files may contain a var mapping and use either macro spelling.
  {
    std::ofstream encFile(profileDir / "encoder.yaml");
    encFile << R"(var: {drive: 0}
encoder:
  numerator: 360
  denominator: 12800
  position: ec0.s${drive}.pos
  bits: 16
  type: 0
  primary: 1
  useAsCSPDrvEnc: 1
  homing:
    type: 3
    position: -30
    velocity: {to: 10, from: 5}
    refToEncIDAtStartup: 1
    refAtHome: 1
    tolToPrim: 0.25
)";
    encFile.close();
    auto system = YAML::LoadFile((profileDir / "system.yaml").string());
    system["axes"][0]["macros"]["ENC_ENTRY"] = "pos";
    system["axes"][0]["encoders"] = YAML::Load(R"(- {file: encoder.yaml}
- encoder: {numerator: 360, denominator: 12800, position: "ec0.s$(DRV_SLAVE).${ENC_ENTRY}", bits: 16, type: 0}
)");
    std::ofstream out(profileDir / "mixed.yaml");
    out << system;
  }
  const auto encoderSystem = loadYaml((profileDir / "mixed.yaml").string());
  const auto mixedAxis = encoderSystem.axes.front().physical();
  CHECK(mixedAxis.additionalEncoders.size() == 2);
  CHECK(mixedAxis.additionalEncoders[0].encoderPosition.value() == "ec0.s0.pos");
  CHECK(mixedAxis.additionalEncoders[1].encoderPosition.value() == "ec0.s0.pos");
  CHECK(mixedAxis.additionalEncoders[0].encoderHoming->type.value() == 3);
  const auto encoderPlan = planPhysicalAxisParameters(mixedAxis, encoderSystem.topology, axisHardware, {{"EL7041", shared}});
  CHECK(std::find(encoderPlan.begin(), encoderPlan.end(), "Cfg.SetAxisHomeSeqId(1,3)") != encoderPlan.end());
  CHECK(std::find(encoderPlan.begin(), encoderPlan.end(), "Cfg.SelectAxisEncPrimary(1,2)") != encoderPlan.end());
  CHECK(expandAxisMacros("${MISSING=42}/$(MISSING=7)", {}) == "42/7");
  CHECK(expandAxisMacros("${X=42}/$(X=7)", {{"X", "9"}}) == "9/9");
  bool malformedMacro = false;
  try { expandAxisMacros("${X", {}); }
  catch (const std::runtime_error &) { malformedMacro = true; }
  CHECK(malformedMacro);
  // A separate terminal supplies channel-specific defaults for both forms.
  {
    std::ofstream profileFile(profileDir / "hwProfileTestEncoder.profile");
    profileFile << R"(channels=2
[part=encoder]
supported=1
TYPE=0
BITS=32
DENOM=4096
POSITION=@p@pos@channel@
)";
    std::ofstream extraFile(profileDir / "extra.yaml");
    extraFile << "encoder: {numerator: 2, primary: true, homing: {refAtHome: 1, tolToPrim: 0.1}}\n";
    auto doc = YAML::LoadFile((profileDir / "system.yaml").string());
    doc["ethercat"]["masters"][0]["slaves"].push_back(
      YAML::Load("{name: feedback, type: TestEncoder}"));
    doc["axes"][0]["encoders"] = YAML::Load(R"(
- {file: extra.yaml, device: feedback, channel: 2}
- device: feedback
  encoder: {numerator: 1, denominator: 8192, position: ec0.s1.pos32}
)");
    std::ofstream out(profileDir / "named.yaml");
    out << doc;
  }
  const auto namedSystem = loadYaml((profileDir / "named.yaml").string(), profileDir.string());
  const auto namedAxis = namedSystem.axes.front().physical();
  CHECK(namedAxis.additionalEncoders.at(0).encoderPosition == "ec0.s1.pos2");
  CHECK(namedAxis.additionalEncoders.at(0).encoderDenominator == 4096);
  CHECK(namedAxis.additionalEncoders.at(1).encoderDenominator == 8192);
  auto namedCatalog = axisHardware;
  namedCatalog.emplace("TestEncoder", axisHardware.at("EL7041"));
  for (auto &entry : namedCatalog.at("TestEncoder").entries)
    if (entry.name == "pos32") entry.extraAliases.push_back("pos2");
  const auto namedPlan = planPhysicalAxisParameters(namedAxis, namedSystem.topology,
    namedCatalog, {{"EL7041", shared}});
  CHECK(std::count(namedPlan.begin(), namedPlan.end(),
    "Cfg.LinkEcEntryToObject(ec0.s1.pos32,ax1.enc.actpos)") == 2);
  // Replace both the file and wrapped entry with flat keys. Compare every
  // command, including ordering, profile defaults and nested homing settings.
  {
    auto doc = YAML::LoadFile((profileDir / "named.yaml").string());
    doc["axes"][0]["encoders"] = YAML::Load(R"(
- device: feedback
  channel: 2
  numerator: 2
  primary: true
  homing: {refAtHome: 1, tolToPrim: 0.1}
- device: feedback
  numerator: 1
  denominator: 8192
  position: ec0.s1.pos32
)");
    std::ofstream out(profileDir / "flat.yaml");
    out << doc;
  }
  const auto flatSystem = loadYaml((profileDir / "flat.yaml").string(), profileDir.string());
  CHECK(planPhysicalAxisParameters(flatSystem.axes.front().physical(), flatSystem.topology,
    namedCatalog, {{"EL7041", shared}}) == namedPlan);
  for (const auto *invalid : {
       "{device: feedback, numerator: 1, numerator: 2}",
       "{device: feedback, numerator: 1, unknown: 2}",
       "{encoder: {numerator: 1}, numerator: 2}",
       "{file: extra.yaml, numerator: 2}",
       "{device: missing, encoder: {numerator: 1}}",
       "{device: feedback, channel: 3, encoder: {numerator: 1}}",
       "{device: feedback, encoder: {numerator: 1, position: ec0.s0.pos}}",
       "{channel: 1, encoder: {numerator: 1}}"}) {
    bool rejected = false;
    try { parseAdditionalEncoder(YAML::Load(invalid), namedSystem.topology, profileDir.string()); }
    catch (const std::runtime_error &) { rejected = true; }
    CHECK(rejected);
  }
  std::filesystem::remove_all(profileDir);
  // Synthetic catalog uses short names for these two unused PDO fields.
  shared.encoderControl = "ec";
  shared.encoderStatus = "es";
  CHECK(planPhysicalAxisParameters(inherited, driveBus, axisHardware, {{"EL7041", shared}}) ==
        planPhysicalAxisParameters(physical, driveBus, axisHardware, profiles));
  const auto loadedPlan = planPhysicalAxisParameters(loadedAxis, loaded.topology, axisHardware, {{"EL7041", shared}});
  CHECK(planPhysicalAxisParameters(embedded.axes.front().physical(), embedded.topology,
    axisHardware, {{"EL7041", shared}}) == loadedPlan);
  CHECK(std::find(loadedPlan.begin(), loadedPlan.end(), "Cfg.LinkEcEntryToObject(ec0.s0.dc.0,ax1.drv.control)") != loadedPlan.end());
  CHECK(std::find(loadedPlan.begin(), loadedPlan.end(), "Cfg.SetAxisEncScaleDenom(1,12800)") != loadedPlan.end());
  CHECK(std::find(loadedPlan.begin(), loadedPlan.end(), "Cfg.SetAxisJogVel(1,5)") != loadedPlan.end());
  CHECK(std::find(loadedPlan.begin(), loadedPlan.end(), "Cfg.SetAxisEncOffset(1,2.5)") != loadedPlan.end());
  CHECK(std::find(loadedPlan.begin(), loadedPlan.end(), "Cfg.SetAxisEncAllowOverUnderFlow(1,1)") != loadedPlan.end());
  CHECK(std::find(loadedPlan.begin(), loadedPlan.end(), "Cfg.LinkEcEntryToObject(ec0.s0.ec.0,ax1.enc.reset)") != loadedPlan.end());
  CHECK(std::find(loadedPlan.begin(), loadedPlan.end(), "Cfg.LinkEcEntryToObject(ec0.s0.es.1,ax1.enc.warning)") != loadedPlan.end());
  CHECK(std::find(loadedPlan.begin(), loadedPlan.end(), "Cfg.LinkEcEntryToObject(ec0.s0.es.2,ax1.enc.ready)") != loadedPlan.end());
  CHECK(std::find(loadedPlan.begin(), loadedPlan.end(), "Cfg.LinkEcEntryToObject(ec0.s0.es.4,ax1.enc.alarm1)") != loadedPlan.end());
  CHECK(std::find(loadedPlan.begin(), loadedPlan.end(), "Cfg.SetAxisEncVelFilterSize(1,25)") != loadedPlan.end());
  CHECK(std::find(loadedPlan.begin(), loadedPlan.end(), "Cfg.SetAxisEncVelFilterEnable(1,1)") != loadedPlan.end());
  CHECK(std::find(loadedPlan.begin(), loadedPlan.end(), "Cfg.SetAxisEncPosFilterSize(1,7)") != loadedPlan.end());
  CHECK(std::find(loadedPlan.begin(), loadedPlan.end(), "Cfg.SetAxisEncPosFilterEnable(1,0)") != loadedPlan.end());
  CHECK(std::find(loadedPlan.begin(), loadedPlan.end(), "Cfg.SetAxisEncDelayCyclesAndEnable(1,1.25,1)") != loadedPlan.end());
  CHECK(std::find(loadedPlan.begin(), loadedPlan.end(), "Cfg.LinkEcEntryToObject(ec0.s0.pos,ax1.enc.latchpos)") != loadedPlan.end());
  CHECK(std::find(loadedPlan.begin(), loadedPlan.end(), "Cfg.SetAxisEncHomeLatchArmControlWord(1,1,1)") != loadedPlan.end());
  bool missingProfile = false;
  try { resolvePhysicalAxis(physical, driveBus, axisHardware, {}); }
  catch (const std::runtime_error &) { missingProfile = true; }
  CHECK(missingProfile);
  auto unknownDevice = physical;
  unknownDevice.device = "missing";
  bool missingDevice = false;
  try { resolvePhysicalAxis(unknownDevice, driveBus, axisHardware, profiles); }
  catch (const std::runtime_error &) { missingDevice = true; }
  CHECK(missingDevice);
  auto invalidAxis = axisProfile;
  invalidAxis.setpoint = "dc";
  bool badAxis = false;
  try { resolveStepperAxis(invalidAxis, driveBus, axisHardware, "drive"); }
  catch (const std::runtime_error &) { badAxis = true; }
  CHECK(badAxis);
  // An explicit valid mapping must not require the unused profile default.
  auto overrides = physical;
  overrides.driveSetpoint = "ec0.s0.vel";
  overrides.encoderPosition = "ec0.s0.pos";
  overrides.forwardInput = "ec0.s0.ds.12";
  invalidAxis.encoderPosition = "missingEncoder";
  invalidAxis.forward.entry = "missingLimit";
  const auto overriddenMapping = resolveStepperAxis(invalidAxis, driveBus, axisHardware,
                                             "drive", &overrides);
  CHECK(overriddenMapping.setpoint == "ec0.s0.vel");
  CHECK(overriddenMapping.position == "ec0.s0.pos");
  CHECK(overriddenMapping.forward == "ec0.s0.ds.12");
  // Invalid explicit overrides must still be rejected.
  overrides.driveSetpoint = "ec0.s0.dc";
  bool badOverride = false;
  try { resolveStepperAxis(invalidAxis, driveBus, axisHardware, "drive", &overrides); }
  catch (const std::runtime_error &) { badOverride = true; }
  CHECK(badOverride);
  auto wide = physical;
  wide.encoderPosition = "ec0.s0.pos32";
  wide.encoderBits = 32;
  CHECK(resolvePhysicalAxis(wide, driveBus, axisHardware, profiles).position == "ec0.s0.pos32");
  wide.encoderPosition = "ec0.s0.pos64";
  wide.encoderBits = 64;
  CHECK(resolvePhysicalAxis(wide, driveBus, axisHardware, profiles).position == "ec0.s0.pos64");
  const auto rejectedPlan = [&](const PhysicalAxis &candidate) {
    try { planPhysicalAxisParameters(candidate, driveBus, axisHardware, profiles); }
    catch (const std::runtime_error &) { return true; }
    return false;
  };
  const auto widePlan = planPhysicalAxisParameters(wide, driveBus, axisHardware, profiles);
  CHECK(std::find(widePlan.begin(), widePlan.end(), "Cfg.SetAxisEncBits(1,64)") != widePlan.end());
  wide.encoderType = 1;
  wide.encoderAbsBits = 62;
  CHECK(!rejectedPlan(wide));
  wide.encoderAbsBits = 63;
  CHECK(rejectedPlan(wide));
  wide.encoderType = 0;
  wide.encoderAbsBits = 0;
  wide.encoderPosition = "ec0.s0.pos32";
  bool badWidth = false;
  try { resolvePhysicalAxis(wide, driveBus, axisHardware, profiles); }
  catch (const std::runtime_error &) { badWidth = true; }
  CHECK(badWidth);
  wide.encoderPosition = "ec0.s0.vel";
  wide.encoderBits = 16;
  bool badDirection = false;
  try { resolvePhysicalAxis(wide, driveBus, axisHardware, profiles); }
  catch (const std::runtime_error &) { badDirection = true; }
  CHECK(badDirection);
  auto multi = physical;
  EncoderConfig extra;
  extra.encoderPosition = "ec0.s0.pos32";
  extra.encoderBits = 32;
  extra.encoderType = 0;
  extra.encoderDenominator = 10000;
  multi.additionalEncoders.push_back(extra);
  const auto multiPlan = planPhysicalAxisParameters(multi, driveBus, axisHardware, profiles);
  CHECK(std::equal(physicalPlan.begin(), physicalPlan.end(), multiPlan.begin()));
  CHECK(multiPlan.at(physicalPlan.size()) == "Cfg.AddAxisEnc(1)");
  CHECK(multiPlan.at(physicalPlan.size()+1) == "Cfg.SelectAxisEncConfig(1,2)");
  CHECK(multiPlan.back() == "Cfg.SelectAxisEncConfig(1,1)");
  multi.additionalEncoders[0].encoderPrimary = true;
  multi.additionalEncoders[0].encoderCspDrive = true;
  multi.additionalEncoders[0].encoderRefAtStartup = 1;
  multi.additionalEncoders[0].encoderRefAtHome = 1;
  multi.additionalEncoders[0].encoderMaxDiff = 0.25;
  const auto optionsPlan = planPhysicalAxisParameters(multi, driveBus, axisHardware, profiles);
  for (const auto &command : {"Cfg.SelectAxisEncPrimary(1,2)", "Cfg.SelectAxisEncCSPDrv(1,2)",
       "Cfg.SetAxisEncRefToOtherEncAtStartup(1,1)", "Cfg.SetAxisEncEnableRefAtHome(1,1)",
       "Cfg.SetAxisEncMaxDiffToPrimEnc(1,0.25)"})
    CHECK(std::find(optionsPlan.begin(), optionsPlan.end(), command) != optionsPlan.end());
  auto invalidMulti = multi;
  invalidMulti.encoderRefAtStartup = 2;  // 1 -> 2 -> 1
  CHECK(rejectedPlan(invalidMulti));
  invalidMulti = multi;
  auto &other = invalidMulti.additionalEncoders.front();
  other.encoderRefAtStartup = 3;
  CHECK(rejectedPlan(invalidMulti));
  other.encoderRefAtStartup = -1;
  other.encoderMaxDiff = -0.01;
  CHECK(rejectedPlan(invalidMulti));
  other.encoderMaxDiff = 0;
  other.encoderRefAtHome = 2;
  CHECK(rejectedPlan(invalidMulti));
  other.encoderRefAtHome = 0;
  other.encoderDenominator = 0;
  CHECK(rejectedPlan(invalidMulti));
  other.encoderDenominator = 10000;
  other.encoderPosition = "ec0.s0.pos64";
  other.encoderBits = 65;
  CHECK(rejectedPlan(invalidMulti));
  other.encoderBits = 64;
  CHECK(!rejectedPlan(invalidMulti));
  multi.additionalEncoders[0].encoderRefAtStartup = 2;
  bool badReference = false;
  try { planPhysicalAxisParameters(multi, driveBus, axisHardware, profiles); }
  catch (const std::runtime_error &) { badReference = true; }
  CHECK(badReference);
  multi.additionalEncoders.resize(ECMC_MAX_ENCODERS);
  bool tooMany = false;
  try { planPhysicalAxisParameters(multi, driveBus, axisHardware, profiles); }
  catch (const std::runtime_error &) { tooMany = true; }
  CHECK(tooMany);
  return 0;
}
