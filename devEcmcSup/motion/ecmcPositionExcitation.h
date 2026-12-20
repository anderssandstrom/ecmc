#ifndef ECMC_POSITION_EXCITATION_H
#define ECMC_POSITION_EXCITATION_H

#include <algorithm>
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
    // Bound each ramp interval independently, using monotonic w and
    // the maximum of x*(1-x). Sine/cosine terms are in quadrature,
    // so hypot bounds their sum for every phase, not just sampled phases.
    double vBound = omega, aBound = omega*omega;
    for (int i = 0; i < 16; ++i) {
      const double lo = i / 16.0, hi = (i+1) / 16.0;
      const double x = std::max(lo, std::min(0.5, hi));
      const double q = x*(1-x);
      const double w = hi*hi*hi*(10+hi*(-15+6*hi));
      const double d = 30*q*q/rampTime;
      const double dd = 60*q*std::max(std::abs(1-2*lo), std::abs(1-2*hi))
                        /(rampTime*rampTime);
      // w'' is nonnegative in the first half, so it can only
      // cancel the sine acceleration there (or reverse its sign).
      const double sineAcc = hi <= 0.5 ? std::max(w*omega*omega,dd)
                                      : w*omega*omega+dd;
      vBound = std::max(vBound,std::hypot(w*omega,d));
      aBound = std::max(aBound,std::hypot(sineAcc,2*d*omega));
    }
    velocity = amplitude * vBound;
    acceleration = amplitude * aBound;
    return std::isfinite(velocity) && std::isfinite(acceleration);
  }

  bool configure(double sampleRate, double frequency, double amplitude,
                 double duration, double maxOffset, double maxVelocity,
                 double maxAcceleration, double rampSeconds = 0.0) {
    if (active_) return false;
    count_ = 0;
    mode_ = 0;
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
    mode_ = 0;
    chirpSlope_ = 0;
    count_ = static_cast<std::size_t>(std::round(samples));
    amplitude_ = amplitude;
    phaseStep_ = omega / sampleRate;
    omega_ = omega;
    sampleRate_ = sampleRate;
    rampCount_ = static_cast<std::size_t>(rampSamples);
    return true;
  }

  // Shared by axis stopping-clearance preflight and generator validation.
  static bool broadbandBounds(double sampleRate, double startFrequency,
                              double endFrequency, double amplitude,
                              double duration, double rampSeconds, bool step,
                              double &velocity, double &acceleration) {
    if (!std::isfinite(sampleRate) || !std::isfinite(duration) ||
        !std::isfinite(amplitude) || !std::isfinite(rampSeconds) ||
        !std::isfinite(startFrequency) || !std::isfinite(endFrequency) ||
        sampleRate <= 0 || duration <= 0 || amplitude <= 0 ||
        rampSeconds <= 0 || (!step && (startFrequency <= 0 ||
        endFrequency < startFrequency || endFrequency > sampleRate/10)))
      return false;
    const double ramp = std::ceil(sampleRate*rampSeconds);
    if (!std::isfinite(ramp) || ramp < 2 || 2*ramp >= sampleRate*duration)
      return false;
    const double invT = sampleRate/ramp;
    const double omega = step ? 0 : 6.2831853071795864769*endFrequency;
    const double slope = step ? 0 :
        6.2831853071795864769*(endFrequency-startFrequency)/duration;
    velocity = amplitude*(omega+1.875*invT);
    acceleration = amplitude*(omega*omega+slope+3.75*invT*omega+6*invT*invT);
    return std::isfinite(velocity) && std::isfinite(acceleration);
  }

  // Step-and-return and linear chirp; same quintic envelope as sine.
  bool configureBroadband(double sampleRate, double startFrequency,
                          double endFrequency, double amplitude,
                          double duration, double maxOffset, double maxVelocity,
                          double maxAcceleration, double rampSeconds,
                          bool step) {
    if (active_) return false;
    count_ = 0;
    const double samples = sampleRate * duration;
    const double ramp = std::ceil(sampleRate * rampSeconds);
    if (!std::isfinite(samples) || !std::isfinite(ramp) ||
        !std::isfinite(amplitude) || !std::isfinite(maxOffset) ||
        !std::isfinite(maxVelocity) || !std::isfinite(maxAcceleration) ||
        !std::isfinite(startFrequency) || !std::isfinite(endFrequency) ||
        sampleRate <= 0 || duration <= 0 || samples < 10 ||
        samples > 2000000 || std::abs(samples-std::round(samples)) > 1e-9 ||
        ramp < 2 || 2*ramp >= samples || amplitude <= 0 ||
        amplitude > maxOffset || maxVelocity <= 0 || maxAcceleration <= 0 ||
        (!step && (startFrequency <= 0 || endFrequency < startFrequency ||
                   endFrequency > sampleRate/10))) return false;
    double v, a;
    if (!broadbandBounds(sampleRate, startFrequency, endFrequency, amplitude,
                         duration, rampSeconds, step, v, a) ||
        v > maxVelocity || a > maxAcceleration) return false;
    const double slope = step ? 0 :
        6.2831853071795864769*(endFrequency-startFrequency)/duration;
    mode_ = step ? 1 : 2;
    count_ = static_cast<std::size_t>(std::round(samples));
    rampCount_ = static_cast<std::size_t>(ramp);
    amplitude_ = amplitude;
    sampleRate_ = sampleRate;
    omega_ = step ? 0 : 6.2831853071795864769*startFrequency;
    chirpSlope_ = slope;
    phaseStep_ = 0;
    return true;
  }

  // A sampled reference step: baseline for 1/4 duration, high for 1/2,
  // then return and observe for 1/4. Derivatives are finite differences
  // for diagnostics only; never feed these impulses forward or use them
  // to limit a reference step. Axis protection uses measured motion.
  static bool stepBounds(double sampleRate, double amplitude,
                         double &velocity, double &acceleration) {
    if (!std::isfinite(sampleRate) || !std::isfinite(amplitude) ||
        sampleRate <= 0 || amplitude <= 0) return false;
    velocity = amplitude * sampleRate;
    acceleration = velocity * sampleRate;
    return std::isfinite(velocity) && std::isfinite(acceleration);
  }
  bool configureStep(double sampleRate, double amplitude, double duration,
                     double maxOffset, double maxVelocity, double maxAcceleration) {
    if (active_) return false;
    count_ = 0;
    double v, a;
    const double samples = sampleRate * duration;
    if (!stepBounds(sampleRate, amplitude, v, a) ||
        !std::isfinite(samples) || samples < 20 || samples > 2000000 ||
        std::abs(samples-std::round(samples)) > 1e-9 ||
        !std::isfinite(maxOffset) || !std::isfinite(maxVelocity) ||
        !std::isfinite(maxAcceleration) || amplitude > maxOffset ||
        maxVelocity <= 0 || maxAcceleration <= 0) return false;
    count_ = static_cast<std::size_t>(std::round(samples));
    rampCount_ = count_ / 4;
    amplitude_ = amplitude;
    sampleRate_ = sampleRate;
    mode_ = 3;
    return true;
  }
  bool referenceStep() const { return mode_ == 3; }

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
    if (mode_ == 3) {
      if (index_ <= rampCount_) return 1;
      return index_ <= count_ - rampCount_ ? 2 : 3;
    }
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
    if (mode_ == 3) {
      const std::size_t fall = count_ - rampCount_;
      const double p = i >= rampCount_ && i < fall ? amplitude_ : 0;
      const double v = i == rampCount_ ? amplitude_*sampleRate_ :
                       i == fall ? -amplitude_*sampleRate_ : 0;
      const double a = (i == rampCount_ || i == fall+1) ? amplitude_*sampleRate_*sampleRate_ :
                       (i == rampCount_+1 || i == fall) ? -amplitude_*sampleRate_*sampleRate_ : 0;
      return {p, v, a};
    }
    double p, v, a;
    if (mode_ == 1) {
      p = amplitude_; v = 0; a = 0;
    } else if (mode_ == 2) {
      const double t = static_cast<double>(i)/sampleRate_;
      const double omega = omega_ + chirpSlope_*t;
      const double phase = t*(omega_+0.5*chirpSlope_*t);
      p = amplitude_*std::sin(phase);
      v = amplitude_*omega*std::cos(phase);
      a = -omega*omega*p + amplitude_*chirpSlope_*std::cos(phase);
    } else {
      const double phase = phaseStep_*i;
      p = amplitude_*std::sin(phase);
      v = amplitude_*omega_*std::cos(phase);
      a = -amplitude_*omega_*omega_*std::sin(phase);
    }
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
  int mode_ = 0;
  double chirpSlope_ = 0;
  bool active_;
  bool completed_ = false;
  std::size_t count_, index_;
  double amplitude_, phaseStep_, omega_, sampleRate_;
  std::size_t rampCount_;
};

#endif
