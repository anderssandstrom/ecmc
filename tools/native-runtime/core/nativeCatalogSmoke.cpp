#include "nativeBusPlan.h"
#include <cstdio>
using namespace ecmcNativeConfig;
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "Failed line %d\n", __LINE__); return 1; } } while (0)
int main() {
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
    "Cfg.EcSlaveVerify(0,0,2,72100946)",
    "Cfg.EcAddSlave(0,0,2,72100946)",
    "Cfg.EcSetSlavePortWiringCheckEnable(0,1)",
    "Cfg.EcSlaveVerify(0,1,2,131608658)",
    "Cfg.EcAddEntryDT(1,2,131608658,1,0,5632,28672,1,B1,binaryOutput01)",
    "Cfg.EcAddEntryAlias(1,binaryOutput01,BO01)",
    "Cfg.EcApplyConfig(1)"
  };
  CHECK(plan == expected);
  bool rejected = false;
  try { validateProfiles({{0, {{"missing", "unknown"}}}}, catalog); }
  catch (const std::runtime_error &) { rejected = true; }
  CHECK(rejected);
  return 0;
}
