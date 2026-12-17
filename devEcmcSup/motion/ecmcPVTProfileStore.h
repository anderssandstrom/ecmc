#ifndef ECMC_PVT_PROFILE_STORE_H
#define ECMC_PVT_PROFILE_STORE_H

#include <array>
#include <memory>
#include <vector>
#include <cmath>
#include "ecmcAxisPVTSequence.h"

// Configuration-only storage. The caller must exclude RT access when
// publishing or replacing a profile. Lookup does not allocate or lock.
class ecmcPVTProfileStore {
public:
  static constexpr unsigned int Capacity = 32;
  static constexpr unsigned int MaxPoints = 4096;
  static constexpr unsigned int MaxSamples = 4096;
  struct Point { double time, position, velocity; };
  struct AxisProfile {
    int axis;
    std::unique_ptr<ecmcAxisPVTSequence> trajectory;
  };
  struct Profile {
    std::vector<AxisProfile> axes;
    double duration = 0;
  };

  const Profile *get(unsigned int id) const {
    return id < Capacity ? profiles_[id].get() : nullptr;
  }

  // Build privately, then publish only after every axis has succeeded.
  static bool appendAxis(Profile &profile, int axis, double sampleTime,
                         const std::vector<Point> &points, bool relative,
                         size_t acquisitionSamples = 0) {
    if (axis < 0 || !std::isfinite(sampleTime) || sampleTime <= 0 ||
        points.size() < 2 || points.size() > MaxPoints || acquisitionSamples > MaxSamples ||
        points.front().time != 0) return false;
    for (const auto &entry : profile.axes)
      if (entry.axis == axis) return false;
    for (size_t i = 0; i < points.size(); ++i) {
      const auto &p = points[i];
      if (!std::isfinite(p.time) || !std::isfinite(p.position) ||
          !std::isfinite(p.velocity) ||
          (i && p.time <= points[i-1].time)) return false;
    }
    const double duration = points.back().time;
    if (!profile.axes.empty() && duration != profile.duration) return false;
    auto trajectory = std::unique_ptr<ecmcAxisPVTSequence>(
        new ecmcAxisPVTSequence(sampleTime, points.size()));
    for (const auto &p : points)
      trajectory->addPoint(new ecmcPvtPoint(p.position, p.velocity, p.time));
    if (trajectory->getSegCount() != points.size() - 1) return false;
    trajectory->reserveResultCapacity(acquisitionSamples);
    trajectory->setRelMode(relative);
    profile.axes.push_back({axis, std::move(trajectory)});
    profile.duration = duration;
    return true;
  }

  // Startup/non-RT only; never replace a profile referenced by RT.
  bool publish(unsigned int id, std::unique_ptr<Profile> profile) {
    if (id >= Capacity || !profile || profile->axes.empty() ||
        profiles_[id]) return false;
    profiles_[id] = std::move(profile);
    return true;
  }

  // Caller excludes RT. Swap ownership, never destroy old data here.
  bool exchange(unsigned int id, std::unique_ptr<Profile> &profile) {
    if (id >= Capacity || !profile || profile->axes.empty()) return false;
    profiles_[id].swap(profile);
    return true;
  }

private:
  std::array<std::unique_ptr<Profile>, Capacity> profiles_{};
};
#endif
