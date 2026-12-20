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

static double response(ecmcPIDController *controller,
                       double frequency,
                       int cycles, double dt = .001) {
  constexpr double pi = 3.14159265358979323846;
  double inputEnergy = 0;
  double outputEnergy = 0;
  for (int sample = 0; sample < cycles; ++sample) {
    const double input = std::sin(2 * pi * frequency * sample * dt);
    const double output = controller->control(input, 0);
    if (sample > cycles / 2) {
      inputEnergy += input * input;
      outputEnergy += output * output;
    }
  }
  return std::sqrt(outputEnergy / inputEnergy);
}

int main() {
  ecmcAsynPortDriver port;
  ecmcAxisData data;
  data.status_.axisId = 1;
  data.status_.sampleTime = .001;
  data.status_.statusWord_.enable = true;
  ecmcPIDController controller(&port, data, .001);
  controller.setKp(1);
  controller.setKi(0);
  controller.setKd(0);
  controller.setKff(0);

  // Disabled remains the original, exact P path.
  CHECK(controller.setNotch(0, 0, false) == 0);
  CHECK(controller.control(.25, 0) == .25);
  CHECK(!controller.getNotchEnable());

  // Reject invalid or Nyquist-edge configurations without enabling the filter.
  CHECK(controller.setNotch(500, 5, true) == ERROR_CNTRL_INVALID_NOTCH);
  CHECK(!controller.getNotchEnable());

  CHECK(controller.setNotch(50, 5, true) == 0);
  CHECK(controller.getNotchEnable());
  CHECK(controller.getNotchFrequency() == 50);
  CHECK(controller.getNotchQ() == 5);
  CHECK(controller.setNotch(500, 2, true) == ERROR_CNTRL_INVALID_NOTCH);
  CHECK(controller.getNotchEnable());
  CHECK(controller.getNotchFrequency() == 50);
  CHECK(controller.getNotchQ() == 5);

  // Explicit disabled settings retain their parameters and bypass exactly.
  CHECK(controller.setNotch(60, 4, false) == 0);
  CHECK(!controller.getNotchEnable());
  CHECK(controller.getNotchFrequency() == 60);
  CHECK(controller.getNotchQ() == 4);
  CHECK(controller.control(.25, 0) == .25);
  CHECK(controller.setNotch(0, 0, false) == 0);
  CHECK(controller.getNotchFrequency() == 60);
  CHECK(controller.getNotchQ() == 4);

  // Reject degenerate and non-finite coefficients without changing settings.
  CHECK(controller.setNotch(1e-20, 5, true) == ERROR_CNTRL_INVALID_NOTCH);
  CHECK(controller.setNotch(50, 1e30, true) == ERROR_CNTRL_INVALID_NOTCH);
  CHECK(controller.setNotch(50, 1e-30, true) == ERROR_CNTRL_INVALID_NOTCH);
  CHECK(controller.setNotch(std::numeric_limits<double>::quiet_NaN(), 5, true)
        == ERROR_CNTRL_INVALID_NOTCH);
  CHECK(controller.setNotch(50, std::numeric_limits<double>::infinity(), true)
        == ERROR_CNTRL_INVALID_NOTCH);
  CHECK(!controller.getNotchEnable());
  CHECK(controller.getNotchFrequency() == 60);
  CHECK(controller.getNotchQ() == 4);
  CHECK(std::atomic<double>{}.is_lock_free());
  CHECK(std::atomic<unsigned int>{}.is_lock_free());
  CHECK(std::atomic<bool>{}.is_lock_free());
  CHECK(controller.setNotch(50, 5, true) == 0);

  // Delay-state initialization makes a stationary enable bumpless.
  controller.reset();
  CHECK(controller.control(.25, 0) == .25);

  controller.reset();
  const double centreGain = response(&controller, 50, 5000);
  controller.reset();
  const double passGain = response(&controller, 10, 5000);
  CHECK(centreGain < .02);
  CHECK(passGain > .95);

  // Feedforward is deliberately outside the notch.
  controller.setKp(0);
  controller.setKff(1);
  controller.reset();
  CHECK(controller.control(1, .37) == .37);
  CHECK(controller.control(-1, .37) == .37);

  // Low-frequency commissioning use cases at both supported sample rates.
  for (double dt : {.001, .0005}) {
    ecmcAxisData lowData;
    lowData.status_.axisId = 2;
    lowData.status_.sampleTime = dt;
    lowData.status_.statusWord_.enable = true;
    ecmcPIDController low(&port, lowData, dt);
    low.setKp(1);
    low.setKi(0);
    low.setKd(0);
    low.setKff(0);
    for (double frequency : {1.0, 2.0, 4.0}) {
      for (double q : {2.0, 5.0, 10.0}) {
        CHECK(low.setNotch(frequency, q, true) == 0);
        low.reset();
        CHECK(low.control(.25, 0) == .25);
        const int cycles = static_cast<int>(40 * q / (frequency * dt));
        low.reset();
        CHECK(response(&low, frequency, cycles, dt) < .02);
        low.reset();
        CHECK(response(&low, frequency * .2, cycles, dt) > .95);
        low.reset();
        for (int i = 0; i < cycles; ++i) {
          const double output = low.control(.25, 0);
          CHECK(std::isfinite(output));
          CHECK(std::abs(output - .25) < 1e-6);
        }
        CHECK(low.setNotch(0, 0, false) == 0);
        CHECK(low.control(-.37, 0) == -.37);
      }
    }
  }

  std::cout << "controller notch checks passed\n";
}
