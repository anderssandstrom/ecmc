#include "nativeBusTopology.h"
#include <cstdio>
using namespace ecmcNativeConfig;
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "Failed line %d\n", __LINE__); return 1; } } while (0)
template<class F> bool rejects(F f) {
  try { f(); } catch (const std::runtime_error &) { return true; }
  return false;
}
int main() {
  Topology bus{{0, {{"coupler", "EK1100"}, {"outputs", "EL2008"}}},
               {1, {{"remote", "EK1100"}}}};
  auto index = indexDevices(bus);
  CHECK(resolveDevice(index, "outputs").position == 1);
  CHECK(resolveDevice(index, "remote").master == 1);
  bus[0].slaves.insert(bus[0].slaves.begin()+1, {"inputs", "EL1008"});
  CHECK(resolveDevice(indexDevices(bus), "outputs").position == 2);
  CHECK(rejects([&] { resolveDevice(index, "missing"); }));
  CHECK(rejects([] { indexDevices({{0, {}}, {0, {}}}); }));
  CHECK(rejects([] { indexDevices({{-1, {}}}); }));
  CHECK(rejects([] { indexDevices({{0, {{"a", "X"}}}, {1, {{"a", "Y"}}}}); }));
  CHECK(resolveDevice(indexDevices({{0, {{"", "X"}, {"", "Y"}}}}), "1").position == 1);
  CHECK(resolveDevice(index, "1").position == resolveDevice(index, "outputs").position);
  CHECK(rejects([] { indexDevices({{0, {{"1", "X"}}}}); }));
  CHECK(rejects([] { indexDevices({{0, {{"a", ""}}}}); }));
  return 0;
}
