#ifndef ECMC_POSITION_EXCITATION_H
#define ECMC_POSITION_EXCITATION_H

#include <cmath>
#include <cstddef>

// Standalone, bounded position-reference sine generator.
// All methods must be called by
// the same owner; configure only while inactive.
class ecmcPositionExcitation {
 public:
  ecmcPositionExcitation() : active_(false), count_(0), index_(0),
      amplitude_(0), phaseStep_(0), omega_(0), sampleRate_(0), rampCount_(0) {}

  // Conservative reference stopping envelope, not a certified safety limit.
  // Bound outward travel during one reaction cycle, acceleration reversal,
  // constant deceleration, and jerk-limited release of deceleration.
  static double stoppingMargin(double velocity, double acceleration,
                               double deceleration, double jerk,
                               double sampleTime, double followingError) {
    if (!std::isfinite(velocity) || !std::isfinite(acceleration) ||
        !std::isfinite(deceleration) || !std::isfinite(jerk) ||
        !std::isfinite(sampleTime) || !std::isfinite(followingError) ||
        velocity < 0 || acceleration < 0 || deceleration <= 0 ||
        jerk < 0 || sampleTime <= 0 || followingError < 0)
      return -1;
    // Zero jerk denotes the trapezoidal stop model.
    const double reaction = sampleTime +
        (jerk > 0 ? (acceleration + deceleration) / jerk : 0);
    const double peakVelocity = velocity + acceleration * reaction;
    const double release = jerk > 0 ? deceleration / jerk : 0;
    const double distance = followingError +
        velocity * reaction + 0.5 * acceleration * reaction * reaction +
        peakVelocity * peakVelocity / (2 * deceleration) +
        peakVelocity * release;
    return std::isfinite(distance) ? distance : -1;
  }

  // Shared conservative bounds for the ramped reference.
  static bool waveformBounds(double sampleRate, double frequency,
                             double amplitude, double rampSeconds,
                             double &velocity, double &acceleration) {
    if (!std::isfinite(sampleRate) || sampleRate <= 0 ||
        !std::isfinite(frequency) || frequency <= 0 ||
        !std::isfinite(amplitude) || amplitude <= 0 ||
        !std::isfinite(rampSeconds) || rampSeconds < 0) return false;
    const double rampSamples = std::ceil(sampleRate *
        (rampSeconds > 0 ? rampSeconds : 1 / frequency));
    if (!std::isfinite(rampSamples) || rampSamples < 2) return false;
    const double rampTime = rampSamples / sampleRate;
    const double omega = 6.2831853071795864769 * frequency;
    const double d = 1.875 / rampTime;
    const double dd = 6 / (rampTime * rampTime);
    velocity = amplitude * (omega + d);
    acceleration = amplitude * (omega*omega + 2*d*omega + dd);
    return std::isfinite(velocity) && std::isfinite(acceleration);
  }

  bool configure(double sampleRate, double frequency, double amplitude,
                 double duration, double maxOffset, double maxVelocity,
                 double maxAcceleration, double rampSeconds = 0.0) {
    if (active_) return false;
    count_ = 0;
    if (!std::isfinite(sampleRate) || !std::isfinite(frequency) ||
        !std::isfinite(amplitude) || !std::isfinite(duration) ||
        !std::isfinite(maxOffset) || !std::isfinite(maxVelocity) ||
        !std::isfinite(maxAcceleration) || !std::isfinite(rampSeconds) ||
        rampSeconds < 0 || sampleRate <= 0 ||
        frequency <= 0 || frequency > sampleRate / 10 ||
        amplitude <= 0 || duration <= 0 || maxOffset <= 0 ||
        maxVelocity <= 0 || maxAcceleration <= 0) return false;
    const double omega = 6.2831853071795864769 * frequency;
    const double samples = sampleRate * duration;
    if (!std::isfinite(samples) || samples < 10 || samples > 2000000)
      return false;
    // Default ramp is one period. Require a nonempty constant-amplitude interval.
    const double rampSamples = std::ceil(sampleRate *
        (rampSeconds > 0 ? rampSeconds : 1 / frequency));
    if (!std::isfinite(rampSamples) || rampSamples < 2 ||
        2 * rampSamples >= samples) return false;
    double velocity, acceleration;
    if (!waveformBounds(sampleRate, frequency, amplitude, rampSeconds,
                        velocity, acceleration) ||
        amplitude > maxOffset || velocity > maxVelocity ||
        acceleration > maxAcceleration) return false;
    const double cycles = frequency * duration;
    if (cycles < 1 || std::abs(cycles - std::round(cycles)) > 1e-9 ||
        std::abs(samples - std::round(samples)) > 1e-9) return false;
    count_ = static_cast<std::size_t>(std::round(samples));
    amplitude_ = amplitude;
    phaseStep_ = omega / sampleRate;
    omega_ = omega;
    sampleRate_ = sampleRate;
    rampCount_ = static_cast<std::size_t>(rampSamples);
    return true;
  }

  bool start() {
    if (active_ || !count_) return false;
    index_ = 0;
    completed_ = false;
    active_ = true;
    return true;
  }

  // Abort only clears the generator. Axis integration must implement
  // the appropriate controlled stop, not simply remove a live offset.
  void abort() { active_ = false; }
  bool active() const { return active_; }
  double progress() const { return count_ ? 100.0 * index_ / count_ : 0; }
  bool completed() const { return completed_; }
  int phase() const {
    if (!active_) return 0;
    if (index_ <= rampCount_) return 1;
    if (index_ <= count_ - rampCount_) return 2;
    return 3;
  }

  struct Sample { double position, velocity, acceleration; };

  Sample nextSample() {
    if (!active_) return {0, 0, 0};
    if (index_ >= count_) {
      active_ = false;
      completed_ = true;
      return {0, 0, 0};
    }
    const std::size_t i = index_++;
    const double phase = phaseStep_ * i;
    const double p = amplitude_ * std::sin(phase);
    const double v = amplitude_ * omega_ * std::cos(phase);
    const double a = -amplitude_ * omega_ * omega_ * std::sin(phase);
    if (i >= rampCount_ && i <= count_ - rampCount_)
      return {p, v, a};
    const bool rising = i < rampCount_;
    const double x = static_cast<double>(rising ? i : count_ - i) / rampCount_;
    const double invT = sampleRate_ / rampCount_;
    const double w = x*x*x*(10 + x*(-15 + 6*x));
    const double dw = (rising ? 1 : -1)*30*x*x*(1-x)*(1-x)*invT;
    const double ddw = 60*x*(1-x)*(1-2*x)*invT*invT;
    return {w*p, w*v + dw*p, w*a + 2*dw*v + ddw*p};
  }

  double next() { return nextSample().position; }

 private:
  bool active_;
  bool completed_ = false;
  std::size_t count_, index_;
  double amplitude_, phaseStep_, omega_, sampleRate_;
  std::size_t rampCount_;
};

#endif
