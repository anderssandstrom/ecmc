#ifndef ECMC_PVT_SCAN_BUILDER_H
#define ECMC_PVT_SCAN_BUILDER_H
#include <cmath>
#include <cstddef>
#include <vector>

// Shared non-RT ProfileMove geometry. All time arguments are seconds.
namespace ecmcPVTScan {
struct Point { double time, position, velocity; };
inline bool build(const double *positions, const double *intervals,
                  std::size_t count, double fixedTime, double ramp,
                  std::vector<Point> &out) {
  if (!positions || count < 2 || !std::isfinite(ramp) || ramp <= 0)
    return false;
  std::vector<Point> result;
  result.reserve(count + 2);
  double time = ramp;
  double previous = 0;
  for (std::size_t i = 0; i < count; ++i) {
    if (!std::isfinite(positions[i])) return false;
    double next = previous;
    double dt = 0;
    if (i + 1 < count) {
      dt = intervals ? intervals[i] : fixedTime;
      if (!std::isfinite(dt) || dt <= 0) return false;
      next = (positions[i+1] - positions[i]) / dt;
      if (!std::isfinite(next)) return false;
    }
    if (i == 0) {
      const double start = positions[0] - next * ramp / 2;
      if (!std::isfinite(start)) return false;
      result.push_back({0, start, 0});
    }
    const double velocity = i == 0 ? next :
        i + 1 == count ? previous : (previous + next) / 2;
    if (!std::isfinite(velocity) || !std::isfinite(time) ||
        time <= result.back().time) return false;
    result.push_back({time, positions[i], velocity});
    previous = next;
    time += dt;
  }
  const double end = positions[count-1] + previous * ramp / 2;
  time += ramp;
  if (!std::isfinite(end) || !std::isfinite(time) ||
      time <= result.back().time) return false;
  result.push_back({time, end, 0});
  out.swap(result);
  return true;
}
}
#endif
