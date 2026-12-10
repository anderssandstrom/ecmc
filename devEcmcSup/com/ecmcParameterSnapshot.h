#ifndef ECMC_PARAMETER_SNAPSHOT_H
#define ECMC_PARAMETER_SNAPSHOT_H
#include <atomic>
#include <array>
#include <limits>
#include <thread>

namespace ecmcParameterSnapshot {
constexpr unsigned capacity = 32;
static_assert(ATOMIC_INT_LOCK_FREE == 2, "Snapshot requires lock-free atomic int");
// A resolved, borrowed scalar. The owner must cancel before destroying storage.
// No name resolution, allocation, locks, or reference counting during capture.
struct Source {
  const void *context;
  double (*read)(const void *);
  template<class T> static Source scalar(const T *value) {
    return {value, [](const void *p) { return static_cast<double>(*static_cast<const T *>(p)); }};
  }
};
class Mailbox {
public:
  // All methods except tickRT are serialized by the non-RT owner.
  bool submit(const Source *sources, unsigned size) {
    if (!size || size > capacity || state_.load(std::memory_order_acquire) != Idle) return false;
    for (unsigned i=0; i<size; ++i) {
      if (!sources[i].context || !sources[i].read) return false;
      sources_[i]=sources[i];
    }
    size_=size;
    state_.store(Requested,std::memory_order_release);
    return true;
  }
  void tickRT() noexcept {
    if (state_.load(std::memory_order_relaxed)!=Requested) return;
    int expected=Requested;
    if (!state_.compare_exchange_strong(expected,Copying,std::memory_order_acquire)) return;
    for (unsigned i=0;i<size_;++i) values_[i]=sources_[i].read(sources_[i].context);
    state_.store(Ready,std::memory_order_release);
  }
  bool ready() const { return state_.load(std::memory_order_acquire)==Ready; }
  const double *values() const { return values_.data(); }
  void cancel() {
    for (;;) {
      int state=state_.load(std::memory_order_acquire);
      if (state==Idle) return;
      if (state==Copying) { std::this_thread::yield(); continue; }
      if (state_.compare_exchange_weak(state,Idle,std::memory_order_acq_rel)) return;
    }
  }
private:
  enum { Idle, Requested, Copying, Ready };
  std::atomic<int> state_{Idle};
  unsigned size_=0;
  std::array<Source,capacity> sources_{};
  std::array<double,capacity> values_{};
};
}
#endif
