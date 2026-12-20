#include "ecmcAxisData.h"
#include "ecmcPIDController.h"

#include <cmath>
#include <limits>
#include <atomic>
#include <iostream>
#include <stdexcept>

asynUser *pPrintOutAsynUser = nullptr;
unsigned int debug_print_flags = 0, die_on_error_flags = 0;
void ecmcRtLoggerLogError(const char *, ...) {}
void ecmcRtLoggerLogInfo(const char *, ...) {}
void ecmcRtLoggerLogDebug(const char *, ...) {}
void ecmcRtLoggerLogInfoSource(int, int, const char *, ...) {}
void ecmcRtLoggerLogErrorSource(int, int, const char *, ...) {}
void ecmcRtLoggerLogDebugSource(int, int, const char *, ...) {}
void ecmcRtLoggerLogWarningSource(int, int, const char *, ...) {}
int ecmcLogBufferWrite(int, const char *, ...) { return 0; }
void ecmcLogAxisSetting(int, const char *, double) {}
void ecmcLogAxisZeroGain(int, const char *, int) {}

#define CHECK(x) do { if (!(x)) throw std::runtime_error(                 \
  std::string("line ") + std::to_string(__LINE__) + ": " #x); } while (0)

#include <chrono>
#include <iomanip>
#include <cstdlib>
int main(int argc, char **argv) {
  const double dt = 1.0 / (argc > 1 ? std::atoi(argv[1]) : 1000);
  ecmcAsynPortDriver port;
  ecmcAxisData data;
  data.status_.axisId = 1;
  data.status_.sampleTime = dt;
  data.status_.statusWord_.enable = true;
  ecmcPIDController controller(&port, data, dt);
  controller.setKp(1); controller.setKi(0); controller.setKd(0); controller.setKff(0);
#ifdef BENCH_NOTCH
  if (argc > 2 && std::atoi(argv[2])) CHECK(controller.setNotch(2, 5, true) == 0);
#endif
  double sum = 0;
  for (int i=0; i<10000; ++i) sum += controller.control((i%101)*.001, 0);
  const auto start = std::chrono::steady_clock::now();
  for (int i=0; i<2000000; ++i) sum += controller.control((i%101)*.001, 0);
  const auto stop = std::chrono::steady_clock::now();
  CHECK(std::isfinite(sum));
  std::cout << std::setprecision(17)
            << std::chrono::duration<double,std::nano>(stop-start).count()/2000000
            << " " << sum << "\n";
}
