#include "ecmcNativePort.h"
#include "nativeSystemConfig.h"
#include "ecmcSimulationDriver.h"
#include "ecmcNativeDiagnostics.h"
#include "ecmcNativePVTReadback.h"
#include "ecmcRtLoggerPortDriver.h"
#include "ecmcEcDiagCounter.h"
#include "ecmcCom.h"
#include "ecmcCmdParser.h"
#include "ecmcPLC.h"
#include "ecmcGlobalsExtern.h"
#include "ecmcAxisBase.h"
#include "ecmcEncoder.h"
#include "ecmcDriveBase.h"
#include "ecmcErrorsList.h"
#include <cstring>
#include <cstdio>

#define CHECK(condition) do { if (!(condition)) { fprintf(stderr, "check failed at %d: %s\n", __LINE__, #condition); return 1; } } while (0)
static bool command(const char *text) {
  ecmcOutputBufferType output{};
  output.bufferSize = sizeof(output.buffer);
  const int status = ecmcCmdParser(text, std::strlen(text), &output);
  if (status || std::strncmp(output.buffer, "OK", 2)) {
    fprintf(stderr, "%s => status %d, %s\n", text, status, output.buffer);
    return false;
  }
  return true;
}
int main() {
  // ECMC's process-lifetime runtime owns global objects. No RT worker is
  // started: exercise real configuration, motion and PLC code without hardware.
  static ecmcNativePort port;
  CHECK(ecmcInit(&port) == 0);
  // A name collision must roll back only this failed SDO registration.
  uint8_t collisionStorage[8]{};
  auto *collision = port.add("ec4.s1.sdo.payload.writevalue", collisionStorage,
                             sizeof(collisionStorage), ECMC_EC_U8);
  CHECK(collision);
  {
    ecmcSimulationDriver simulation(4, &port);
    // Fail after ZERO has registered, then verify complete rollback and retry.
    auto *oneCollision = port.add("ec4.s1.ONE", collisionStorage, 4, ECMC_EC_U32);
    CHECK(oneCollision);
    CHECK(simulation.addDevice(0, 1, 0, 0) != 0);
    CHECK(!simulation.findDevice(1));
    CHECK(!port.find("ec4.s1.ZERO") && !port.find("ec4.s1.slavestatus"));
    CHECK(port.find("ec4.s1.ONE") == oneCollision);
    CHECK(simulation.configurationError() == 0);
    CHECK(port.removeItem(oneCollision));
    CHECK(simulation.addDevice(0, 1, 0, 0) == 0);
    CHECK(port.find("ec4.s1.ZERO") && port.find("ec4.s1.ONE"));
    auto *statusCollision = port.add("ec4.s2.slavestatus", collisionStorage, 4, ECMC_EC_U32);
    CHECK(statusCollision);
    CHECK(simulation.addDevice(0, 2, 0, 0) != 0);
    CHECK(!simulation.findDevice(2) && simulation.configurationError() == 0);
    CHECK(port.find("ec4.s2.slavestatus") == statusCollision);
    CHECK(port.removeItem(statusCollision));
    CHECK(simulation.addDevice(0, 2, 0, 0) == 0);
    CHECK(simulation.addSDOAsync(1, 0x2000, 0, ECMC_EC_U8, "payload", 8) != 0);
    CHECK(port.find("ec4.s1.sdo.payload.writevalue") == collision);
    CHECK(!port.find("ec4.s1.sdo.payload.value"));
    CHECK(!port.find("ec4.s1.sdo.payload.bytes"));
    CHECK(port.removeItem(collision));
    CHECK(simulation.addSDOAsync(1, 0x2000, 0, ECMC_EC_U8, "payload", 8) == 0);
  }
  CHECK(!port.find("ec4.s1.sdo.payload.value"));
  CHECK(!port.find("ec4.s1.sdo.payload.writevalue"));
  CHECK(!port.find("ec4.s1.ZERO") && !port.find("ec4.s2.slavestatus"));
  // An entry destroyed before insertion must release its native registration
  // and aliases, and invalidate externally retained borrowed descriptors.
  std::shared_ptr<ecmcArrayAccess> abandonedView;
  {
    ecmcSimulationDriver::Entry abandoned;
    abandoned.parameterPort = &port;
    abandoned.parameter = port.add("abandoned.entry",
      reinterpret_cast<uint8_t *>(&abandoned.value), sizeof(abandoned.value), ECMC_EC_U64);
    CHECK(abandoned.parameter);
    CHECK(port.addParamAlias("abandoned.entry", "abandoned.alias") == 0);
    abandonedView = abandoned.parameter->getArrayAccess();
    CHECK(abandonedView && abandonedView->valid());
  }
  CHECK(!abandonedView->valid());
  CHECK(!port.find("abandoned.entry") && !port.find("abandoned.alias"));
  // Validate the entire typed configuration before creating any axis.
  CHECK(!ecmcNativeConfig::configure({{ecmcNativeConfig::VirtualAxis{1, 1, 2, 2}, ecmcNativeConfig::VirtualAxis{1, 1, 2, 2}}}).empty());
  CHECK(!port.find("ax1.actpos"));
  CHECK(!ecmcNativeConfig::configure({{ecmcNativeConfig::VirtualAxis{1, 1, 2, -2}}}).empty());
  CHECK(!port.find("ax1.actpos"));
  CHECK(!ecmcNativeConfig::configure({{ecmcNativeConfig::VirtualAxis{1, 1, 2, 2}, ecmcNativeConfig::VirtualAxis{ECMC_MAX_AXES, 1, 2, 2}}}).empty());
  CHECK(!port.find("ax1.actpos"));
  CHECK(ecmcNativeConfig::configure({{ecmcNativeConfig::VirtualAxis{1, 1, 2, 2}}}).empty());
  CHECK(!ecmcNativeConfig::configure({{ecmcNativeConfig::VirtualAxis{2, 1, 2, 2}, ecmcNativeConfig::VirtualAxis{1, 1, 2, 2}}}).empty());
  CHECK(!port.find("ax2.actpos"));
  // Exercise the real parser and selected encoder without starting motion.
  auto *originalEncoder = axes[1]->getConfigEnc();
  CHECK(originalEncoder && originalEncoder == axes[1]->getPrimEnc());
  const double originalScale = originalEncoder->getScaleNum();
  CHECK(command("Cfg.AddAxisEnc(1)"));
  CHECK(command("Cfg.SelectAxisEncConfig(1,2)"));
  auto *extraEncoder = axes[1]->getConfigEnc();
  CHECK(extraEncoder && extraEncoder != originalEncoder);
  CHECK(command("Cfg.SetAxisEncScaleNum(1,361)"));
  CHECK(command("Cfg.SetAxisEncRefToOtherEncAtStartup(1,1)"));
  CHECK(command("Cfg.SetAxisEncEnableRefAtHome(1,1)"));
  CHECK(command("Cfg.SetAxisEncMaxDiffToPrimEnc(1,0.25)"));
  CHECK(command("Cfg.SetAxisHomeSeqId(1,3)"));
  CHECK(command("Cfg.SelectAxisEncPrimary(1,2)"));
  CHECK(command("Cfg.SelectAxisEncConfig(1,1)"));
  CHECK(axes[1]->getConfigEnc() == originalEncoder);
  CHECK(axes[1]->getPrimEnc() == extraEncoder);
  CHECK(originalEncoder->getScaleNum() == originalScale);
  CHECK(extraEncoder->getScaleNum() == 361);
  CHECK(extraEncoder->getRefToOtherEncAtStartup() == 0); // zero-based internally
  CHECK(extraEncoder->getRefAtHoming());
  CHECK(extraEncoder->getMaxPosDiffToPrimEnc() == 0.25);
  CHECK(extraEncoder->getHomeSeqId() == 3);
  CHECK(command("Cfg.SelectAxisEncPrimary(1,1)"));
  CHECK(command("Cfg.CreatePLC(0)"));
  char expression[] = "static.counter:=static.counter+1;";
  CHECK(appendPLCExpr(0, expression) == 0);
  CHECK(compilePLCExpr(0) == 0);
  CHECK(setPLCEnable(0, 1) == 0);
  for (int i = 0; i < 10; ++i) CHECK(plcs->execute(0, true) == 0);
  double value = 0;
  const int readStatus = readPLCVar(0, "static.counter", &value);
  fprintf(stderr, "PLC counter: status=%d value=%g\n", readStatus, value);
  CHECK(readStatus == 0 && value > 0);
  CHECK(port.find("ax1.actpos") != nullptr);
  ecmcRtLoggerPortDriverSetAxisWarning(1, 123);
  CHECK(ecmcNativeReadDiagnostic("axis.warning", 1, 0, &value) == 0 && value == 123);
  CHECK(ecmcNativeReadDiagnostic("axis.warning", -1, 0, &value) != 0);
  auto *counter = ecmcRtLoggerRegisterDomainFailCounter(0, 0);
  CHECK(counter != nullptr);
  counter->store(17);
  int count = 0;
  CHECK(ecmcNativeReadDomainCounter(0, 0, &count) == 0 && count == 17);
  CHECK(ecmcRtLoggerRegisterDomainFailCounter(0, 0) == counter);
  ecmcEcTimingDiag timing{};
  timing.cycleTimeNs = 1000000;
  ecmcRtLoggerPortDriverSetEcTiming(0, 0, &timing);
  int64_t fields[13]{};
  CHECK(ecmcNativeReadTiming(0, 0, fields, 13) == 0 && fields[7] == 1000000);
  ecmcRtLoggerPortDriverPublishMessage(2, 1, 1, "native test");
  ecmcRtLoggerPortDriverPublishDropped(3);
  ecmcNativeLogSnapshot log;
  CHECK(ecmcNativeReadLog(&log) == 0 && log.messages == 1 && log.dropped == 3 &&
        std::strcmp(log.message, "native test") == 0);
  CHECK(enablePVTReadback() == 0);
  auto profile = std::make_unique<ecmcPVTProfileStore::Profile>();
  CHECK(ecmcPVTProfileStore::appendAxis(*profile, 1, 0.001, {{0, 0, 0}, {0.01, 1, 0}}, false, 2));
  profile->acquisitionDone = true;
  profile->acquisitionRun = 7;
  const auto *identity = profile.get();
  CHECK(pvtCtrl_->registerProfile(1, std::move(profile)));
  auto visitor = [](const ecmcPVTProfileStore::Profile &result, void *ctx) {
    return &result == ctx && result.acquisitionRun == 7 && pvtCtrl_->asynReserved() ? 0 : 1;
  };
  CHECK(ecmcNativeVisitPVTResult(1, visitor, const_cast<void *>(static_cast<const void *>(identity))) == 0);
  CHECK(!pvtCtrl_->asynReserved());
  CHECK(ecmcNativeVisitPVTResult(2, visitor, nullptr) != 0 && !pvtCtrl_->asynReserved());
  // CSP selection is only valid on a real-axis object before RT. Create
  // the object without linking hardware or enabling motion.
  CHECK(command("Cfg.CreateAxis(2,1,0,0)"));
  auto *driveAxis = axes[2];
  CHECK(driveAxis && driveAxis->getCSPEnc() == driveAxis->getPrimEnc());
  auto *first = driveAxis->getPrimEnc();
  CHECK(command("Cfg.AddAxisEnc(2)"));
  auto *second = driveAxis->getConfigEnc();
  CHECK(second && second != first);
  CHECK(command("Cfg.SetAxisEncBits(2,0)"));
  CHECK(second->getRawMask() == 0 && second->getBits() == 0);
  uint64_t expectedMask = 0;
  for (int width = 1; width <= 64; ++width) {
    expectedMask = (expectedMask << 1) | 1;
    CHECK(second->setBits(width) == 0);
    CHECK(second->getBits() == width && second->getRawMask() == expectedMask);
    for (int shift = 1; shift <= 64 - width; ++shift) {
      const auto shifted = expectedMask << shift;
      CHECK(second->setRawMask(shifted) == 0);
      CHECK(second->getBits() == width && second->getRawMask() == shifted);
    }
  }
  CHECK(command("Cfg.SetAxisEncRawMask(2,0x8000000000000000)"));
  CHECK(second->getBits() == 1 && second->getRawMask() == (uint64_t{1} << 63));
  CHECK(command("Cfg.SetAxisEncBits(2,64)"));
  CHECK(command("Cfg.SetAxisEncAbsBits(2,62)"));
  CHECK(second->getRawMask() == UINT64_MAX);
  CHECK(second->getAbsRangeRaw() == (int64_t{1} << 62));
  CHECK(command("Cfg.SelectAxisEncCSPDrv(2,2)"));
  CHECK(command("Cfg.SelectAxisEncConfig(2,1)"));
  CHECK(driveAxis->getCSPEnc() == second);
  CHECK(driveAxis->getPrimEnc() == first && driveAxis->getConfigEnc() == first);
  // Distinct feedback types make the drive binding observable. Only the
  // second encoder matches the integer CSP setpoint. Keep all storage alive
  // through axis destruction, with no EtherCAT master or RT worker.
  double primaryPosition = 0;
  uint64_t drivePosition = 0, targetPosition = 0;
  uint16_t controlWord = 0, statusWord = 0;
  const auto signal = [](void *storage, ecmcEcDataType type, int bits) {
    ecmcDataAccess access;
    access.identity = storage;
    access.data = static_cast<uint8_t *>(storage);
    access.type = type;
    access.bits = bits;
    return access;
  };
  auto *drive = driveAxis->getDrv();
  CHECK(drive);
  CHECK(first->setDataAtIndex(signal(&primaryPosition, ECMC_EC_F64, 64),
    ECMC_ENCODER_ENTRY_INDEX_ACTUAL_POSITION, -1) == 0);
  CHECK(second->setDataAtIndex(signal(&drivePosition, ECMC_EC_U64, 64),
    ECMC_ENCODER_ENTRY_INDEX_ACTUAL_POSITION, -1) == 0);
  CHECK(drive->setDataAtIndex(signal(&controlWord, ECMC_EC_U16, 16),
    ECMC_DRIVEBASE_ENTRY_INDEX_CONTROL_WORD, -1) == 0);
  CHECK(drive->setDataAtIndex(signal(&statusWord, ECMC_EC_U16, 16),
    ECMC_DRIVEBASE_ENTRY_INDEX_STATUS_WORD, -1) == 0);
  CHECK(drive->setDataAtIndex(signal(&targetPosition, ECMC_EC_U64, 64),
    ECMC_DRIVEBASE_ENTRY_INDEX_POSITION_SETPOINT, -1) == 0);
  drive->setScaleNum(1);
  CHECK(drive->setScaleDenom(1) == 0);
  CHECK(command("Cfg.SetAxisLimitSwitchBwdPLCOverride(2,1)"));
  CHECK(command("Cfg.SetAxisLimitSwitchFwdPLCOverride(2,1)"));
  CHECK(command("Cfg.SetAxisHomeSwitchPLCOverride(2,1)"));
  CHECK(driveAxis->validate() == 0);
  CHECK(driveAxis->getDrvMode() == ECMC_DRV_MODE_CSP);
  CHECK(command("Cfg.SelectAxisEncCSPDrv(2,1)"));
  CHECK(driveAxis->getCSPEnc() == first);
  CHECK(driveAxis->validate() == ERROR_DRV_INVALID_DRV_MODE);
  CHECK(second->setBits(-1) != 0 && second->setBits(65) != 0);
  CHECK(second->setAbsBits(-1) != 0 && second->setAbsBits(63) != 0);
  CHECK(second->setRawMask(0) != 0 && second->setRawMask(UINT64_MAX ^ 2) != 0);
  CHECK(second->getBits() == 64 && second->getRawMask() == UINT64_MAX);
  CHECK(second->getAbsBits() == 62);
  delete axes[2]; axes[2] = nullptr;
  // Native teardown removes registry entries before their owners disappear.
  auto descriptor = port.find("ax1.actpos")->getArrayAccess();
  CHECK(descriptor && descriptor->valid());
  delete axes[1]; axes[1] = nullptr;
  CHECK(!descriptor->valid() && !port.find("ax1.actpos"));
  CHECK(deletePLC(0) == 0);
  CHECK(command("Cfg.CreatePLC(0)"));
  return 0;
}
