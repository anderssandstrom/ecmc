#include "ecmcPVTProfileStore.h"
#include <cassert>
#include <cmath>
#include <iostream>
#include <limits>

// Only logging is replaced; interpolation and profile construction are production code.
void ecmcRtLoggerLogInfo(const char *, ...) {}
void ecmcRtLoggerLogError(const char *, ...) {}
void ecmcRtLoggerLogInfoSource(int, int, const char *, ...) {}
void ecmcRtLoggerLogErrorSource(int, int, const char *, ...) {}
void ecmcRtLoggerLogWarningSource(int, int, const char *, ...) {}
void ecmcRtLoggerLogDebugSource(int, int, const char *, ...) {}

int main() {
  using Store = ecmcPVTProfileStore;
  // Several boundaries can lie within one controller cycle, even for a hold.
  Store::Profile hold;
  assert(Store::appendAxis(hold, 1, .001,
      {{0,10,0},{.0001,10,0},{.0002,10,0},{.01,10,0}}, false));
  auto &h = *hold.axes[0].trajectory;
  h.setTrgDAQMode(TRG_EXT_ON_PULSE_TRG);
  h.setExecute(true);
  h.setNextTime(.001);
  assert(h.nextSampleStep());
  assert(h.getCurrentSegementId() == 2);
  assert(h.getCurrPosition() == 10);
  assert(h.getCurrVelocity() == 0);

  // Compare sequential sampling with an independent random-access lookup,
  // including exact knots, multiple skipped knots, restart and end overshoot.
  Store::Profile moving;
  assert(Store::appendAxis(moving, 1, .001,
      {{0,10,0},{.0001,10.1,2},{.0002,10.2,3},{.001,10.3,4},
       {.002,10.4,2},{.01,10.5,0}}, false));
  auto &t = *moving.axes[0].trajectory;
  t.setTrgDAQMode(TRG_EXT_ON_PULSE_TRG);
  for (int repeat = 0; repeat < 2; ++repeat) {
    t.setExecute(false);
    t.setExecute(true);
    for (double time : {0., .0001, .001, .002, .005, .01}) {
      t.setNextTime(time);
      t.nextSampleStep();
      int valid = 0;
      const double expected = t.position(time, &valid);
      assert(valid && std::abs(t.getCurrPosition() - expected) < 1e-9);
      const double velocity = t.velocity(time, &valid);
      assert(valid && std::abs(t.getCurrVelocity() - velocity) < 1e-8);
      assert(std::isfinite(t.getCurrAcceleration()));
    }
    t.setNextTime(.011);
    assert(!t.nextSampleStep());
    assert(!t.getBusy());
    assert(std::abs(t.getCurrPosition() - 10.5) < 1e-9);
  }

  // Finite points may overflow coefficients or evaluation intermediates.
  const double huge = std::numeric_limits<double>::max();
  for (const auto &points : std::vector<std::vector<Store::Point>>{
      {{0,10,0},{1e-110,11,0},{1,11,0}},
      {{0,-huge,0},{1,huge,0}},
      {{0,0,huge/2},{1,0,-huge/2}},
      {{0,1,0},{1e200,1,0}}}) {
    Store::Profile invalid;
    assert(!Store::appendAxis(invalid, 1, .001, points, false));
    assert(invalid.axes.empty());
  }
  // A rejected segment must not silently replace a previously valid segment.
  ecmcAxisPVTSequence raw(.001, 4);
  raw.addPoint(new ecmcPvtPoint(10, 0, 0));
  raw.addPoint(new ecmcPvtPoint(11, 0, 1e-110));
  assert(raw.getSegCount() == 0);
  raw.addPoint(new ecmcPvtPoint(11, 0, 1));
  assert(raw.getSegCount() == 1);
  int valid = 0;
  assert(std::abs(raw.position(.5, &valid) - 10.5) < 1e-12 && valid);
  std::cout << "Production PVT interpolation, boundary and finite-profile checks passed\n";
}
