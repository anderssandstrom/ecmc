#ifndef ECMC_PLUGIN_PROFILE_H
#define ECMC_PLUGIN_PROFILE_H
#include <atomic>
#include <chrono>
#include <cstdint>
#include "ecmcDefinitions.h"

namespace ecmcPluginProfile {
constexpr int safetyId=ECMC_MAX_PLUGINS;
constexpr int count=ECMC_MAX_PLUGINS+1;
using Clock=std::chrono::steady_clock;
static_assert(ATOMIC_INT_LOCK_FREE==2,"Plugin profiling requires lock-free control");
struct Statistics {
  uint64_t executions=0;
  double sum=0, maximum=0, minimum=0;
  unsigned generation=0;
};
struct Slot {
  std::atomic<unsigned> command{0}, mailbox{0};
  Clock::time_point deadline{};
  bool started=false;
  Statistics accumulated,published;
};
inline Slot* slots() { static Slot value[count]; return value; }
inline bool valid(int i) { return i>=0 && i<count; }
inline unsigned command(int i) { return slots()[i].command.load(std::memory_order_acquire); }
inline Clock::duration& windowDuration() {
  static Clock::duration value=std::chrono::milliseconds(1000);
  return value;
}
inline void configureWindow(double ms) {
  windowDuration()=std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double,std::milli>(ms));
  for(int i=0;i<count;++i) slots()[i].command.fetch_add(2,std::memory_order_release);
}
inline void enable(int i,bool enabled) {
  auto &c=slots()[i].command;
  unsigned old=c.load(std::memory_order_relaxed);
  while(bool(old&1u)!=enabled &&
        !c.compare_exchange_weak(old,((old&~1u)+2u)|(enabled?1u:0u),
                                 std::memory_order_release,std::memory_order_relaxed)) {}
}
inline void reset(int i) { slots()[i].command.fetch_add(2,std::memory_order_release); }
inline void record(int i,unsigned cmd,Clock::time_point start,Clock::time_point end) {
  if (!(cmd&1u)) return;
  auto &s=slots()[i];
  auto &a=s.accumulated;
  if(a.generation!=(cmd&~1u)) {
    a=Statistics{};
    a.generation=cmd&~1u;
    s.started=false;
  }
  if(!s.started) { s.deadline=start+windowDuration(); s.started=true; }
  if(a.executions!=UINT64_MAX) {
    const double ns=std::chrono::duration<double,std::nano>(end-start).count();
    if(a.executions==0 || ns<a.minimum) a.minimum=ns;
    ++a.executions;
    a.sum+=ns;
    if(ns>a.maximum) a.maximum=ns;
  }
  if(end>=s.deadline && s.mailbox.load(std::memory_order_acquire)==1) {
    s.published=a;
    s.mailbox.store(2,std::memory_order_release);
    a=Statistics{};
    a.generation=cmd&~1u;
    s.deadline=end+windowDuration();
  }
}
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
