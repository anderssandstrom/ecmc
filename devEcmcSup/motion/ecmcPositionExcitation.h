#ifndef ECMC_POSITION_EXCITATION_H
#define ECMC_POSITION_EXCITATION_H

#include <cmath>
#include <cstddef>

// Standalone, bounded position-reference sine generator.
// Not connected to axis execution yet. All methods must be called by
// the same owner; configure only while inactive.
class ecmcPositionExcitation {
 public:
  ecmcPositionExcitation() : active_(false), count_(0), index_(0),
      amplitude_(0), phaseStep_(0), omega_(0) {}

  bool configure(double sampleRate, double frequency, double amplitude,
                 double duration, double maxOffset, double maxVelocity,
                 double maxAcceleration) {
    if (active_) return false;
    count_ = 0;
    if (!std::isfinite(sampleRate) || !std::isfinite(frequency) ||
        !std::isfinite(amplitude) || !std::isfinite(duration) ||
        !std::isfinite(maxOffset) || !std::isfinite(maxVelocity) ||
        !std::isfinite(maxAcceleration) || sampleRate <= 0 ||
        frequency <= 0 || frequency > sampleRate / 10 ||
        amplitude <= 0 || duration <= 0 || maxOffset <= 0 ||
        maxVelocity <= 0 || maxAcceleration <= 0) return false;
    const double omega = 6.2831853071795864769 * frequency;
    const double samples = sampleRate * duration;
    // Raised-cosine periodic pulse: zero position and velocity at endpoints.
    if (2 * amplitude > maxOffset || amplitude * omega > maxVelocity ||
        amplitude * omega * omega > maxAcceleration ||
        !std::isfinite(samples) || samples < 10 || samples > 2000000)
      return false;
    const double cycles = frequency * duration;
    if (cycles < 1 || std::abs(cycles - std::round(cycles)) > 1e-9 ||
        std::abs(samples - std::round(samples)) > 1e-9) return false;
    count_ = static_cast<std::size_t>(std::round(samples));
    amplitude_ = amplitude;
    phaseStep_ = omega / sampleRate;
    omega_ = omega;
    return true;
  }

  bool start() {
    if (active_ || !count_) return false;
    index_ = 0;
    active_ = true;
    return true;
  }

  // Abort only clears the generator. Axis integration must implement
  // the appropriate controlled stop, not simply remove a live offset.
  void abort() { active_ = false; }
  bool active() const { return active_; }

  struct Sample { double position, velocity, acceleration; };

  Sample nextSample() {
    if (!active_) return {0, 0, 0};
    if (index_ >= count_) {
      active_ = false;
      return {0, 0, 0};
    }
    const double phase = phaseStep_ * index_++;
    return {amplitude_ * (1 - std::cos(phase)),
            amplitude_ * omega_ * std::sin(phase),
            amplitude_ * omega_ * omega_ * std::cos(phase)};
  }

  double next() { return nextSample().position; }

 private:
  bool active_;
  std::size_t count_, index_;
  double amplitude_, phaseStep_, omega_;
};

#endif
