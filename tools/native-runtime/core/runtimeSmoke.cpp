#include "ecmcNativePort.h"
#include "ecmcCom.h"
#include "ecmcCmdParser.h"
#include "ecmcPLC.h"
#include "ecmcMainThread.h"
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <thread>

static std::atomic<unsigned> updates{0};
static void observe(uint8_t *, size_t, ecmcEcDataType, void *) { ++updates; }
static int run() {
  // Deliberately process-lifetime: the existing logger worker is not an
  // unloadable runtime. This test never requests an EtherCAT master.
  auto *port = new ecmcNativePort;
  if (ecmcInit(port)) return 1;
  ecmcOutputBufferType output{};
  output.bufferSize = sizeof(output.buffer);
  const char *cmd = "Cfg.CreatePLC(0)";
  if (ecmcCmdParser(cmd, std::strlen(cmd), &output) || std::strncmp(output.buffer, "OK", 2)) return 2;
  char expr[] = "static.counter:=static.counter+1;";
  if (appendPLCExpr(0, expr) || compilePLCExpr(0) || setPLCEnable(0, 1)) return 3;
  auto *counter = port->find("plcs.plc0.static.counter");
  if (!counter) return 4;
  if (counter->regDataUpdatedCallback(observe, nullptr) < 0) return 5;
  if (setPLCStartAfterEpics(0, 1)) return 6;
  ecmcNotifyIocRunning();
  if (setAppMode(1)) return 7;
  // Preserve the production two-second startup stability gate.
  const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
  while (!updates.load() && std::chrono::steady_clock::now() < deadline)
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
  const unsigned before = updates.load();
  std::this_thread::sleep_for(std::chrono::milliseconds(30));
  const unsigned after = updates.load();
  const int stopped = setAppMode(0);
  if (stopped || after <= before) return 8;
  fprintf(stderr, "Production cyclic PLC publications: %u -> %u\n", before, after);
  return 0;
}
int main() {
  const int result = run();
  if (result) fprintf(stderr, "native runtime smoke failed: %d\n", result);
  std::fflush(nullptr);
  // ECMC has process-lifetime background workers; unloading is not supported.
  std::_Exit(result);
}
