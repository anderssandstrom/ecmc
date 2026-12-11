#ifndef ECMC_PLC_PROFILE_H
#define ECMC_PLC_PROFILE_H
#include <atomic>
#include <chrono>
#include <cstdint>
#include "ecmcDefinitions.h"

namespace ecmcPlcProfile {
constexpr int count = ECMC_MAX_PLCS + ECMC_MAX_AXES;
constexpr int phases = 5; // read, evaluate, write/publication, snapshot, total
static_assert(ATOMIC_INT_LOCK_FREE == 2, "PLC profiling requires lock-free control");
struct Statistics {
  uint64_t scans=0;
  double sum[phases]{}, maximum[phases]{};
  unsigned generation=0;
};
using Clock=std::chrono::steady_clock;
struct Slot {
  // Low bit enables measurement, upper bits identify the reset/session.
  std::atomic<unsigned> command{0};
  std::atomic<unsigned> mailbox{0}; // idle, requested, ready
  Clock::time_point deadline{};
  bool windowStarted=false;
  Statistics accumulated, published; // RT owns accumulated; mailbox transfers published
};
inline Slot* slots() { static Slot value[count]; return value; }
// Only the cyclic thread configures and reads the window duration.
inline Clock::duration& windowDuration() {
  static Clock::duration value=std::chrono::milliseconds(1000);
  return value;
}
inline void configureWindow(double ms) {
  windowDuration()=std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double,std::milli>(ms));
  for(int i=0;i<count;++i) slots()[i].command.fetch_add(2,std::memory_order_release);
}
inline bool valid(int i) { return i>=0 && i<count; }
inline unsigned command(int i) { return slots()[i].command.load(std::memory_order_relaxed); }
inline void enable(int i,bool enabled) {
  auto &c=slots()[i].command;
  unsigned old=c.load(std::memory_order_relaxed);
  // A new enable session must not include time or samples from a previous one.
  while (bool(old&1u)!=enabled &&
         !c.compare_exchange_weak(old,((old&~1u)+2u)|(enabled?1u:0u),
                                  std::memory_order_release,std::memory_order_relaxed)) {}
}
inline void reset(int i) { slots()[i].command.fetch_add(2,std::memory_order_release); }
inline Clock::time_point now(bool active) { return active?Clock::now():Clock::time_point{}; }
inline void record(int i,unsigned cmd,const Clock::time_point (&t)[5]) {
  auto &s=slots()[i];
  auto &a=s.accumulated;
  if (a.generation!=(cmd&~1u)) {
    a=Statistics{};
    a.generation=cmd&~1u;
    s.windowStarted=false;
  }
  if(!s.windowStarted) {
    s.deadline=t[0]+windowDuration();
    s.windowStarted=true;
  }
  if (a.scans != UINT64_MAX) {
    ++a.scans;
    for(int k=0;k<phases;++k) {
      const double ns=std::chrono::duration<double,std::nano>(
        k==4?t[4]-t[0]:t[k+1]-t[k]).count();
      a.sum[k]+=ns;
      if(ns>a.maximum[k]) a.maximum[k]=ns;
    }
  }
  if(t[4]>=s.deadline && s.mailbox.load(std::memory_order_acquire)==1) {
    s.published=a;
    s.mailbox.store(2,std::memory_order_release);
    // Extend the window if the consumer is behind; never discard unreported scans.
    a=Statistics{};
    a.generation=cmd&~1u;
    s.deadline=t[4]+windowDuration();
  }
}
// Single non-RT consumer. Never waits for the cyclic producer.
inline bool collect(int i,Statistics &out) {
  auto &s=slots()[i];
  const unsigned state=s.mailbox.load(std::memory_order_acquire);
  if(state==2) {
    out=s.published;
    s.mailbox.store(1,std::memory_order_release);
    return out.generation==(command(i)&~1u);
  }
  if(state==0) s.mailbox.store(1,std::memory_order_release);
  return false;
}
}
#endif
