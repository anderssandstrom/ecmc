#ifndef ECMC_PLC_DIAGNOSTIC_H
#define ECMC_PLC_DIAGNOSTIC_H
// Metadata is generated during compilation and synchronized by Store::mutex.
#include <array>
#include <algorithm>
#include <atomic>
#include <iomanip>
#include <sstream>
#include <locale>
#include <chrono>
#include <mutex>
#include <string>
#include <utility>
#include "ecmcDefinitions.h"
#include "../com/ecmcParameterSnapshot.h"
#include <vector>

namespace ecmcPlcDiagnostic {
constexpr size_t capacity = 65536;
constexpr int count = ECMC_MAX_PLCS + ECMC_MAX_AXES;
// Negative commands request a page of up to 32 registered variables.
// Low six bits select the page, remaining bits identify the request.
constexpr unsigned snapshotSize=ecmcParameterSnapshot::capacity;
inline ecmcParameterSnapshot::Mailbox& mailbox() {
  static ecmcParameterSnapshot::Mailbox value;
  return value;
}
inline void tickRT() noexcept { mailbox().tickRT(); }
struct Entry {
  std::string metadata;
  std::string response;
  int status = 0;
  int snapshotToken = 0;
  std::vector<ecmcParameterSnapshot::Source> sources;
};
struct Store {
  std::mutex mutex;
  std::array<Entry,count> entries;
  std::chrono::steady_clock::time_point nextRequest{};
  int pendingIndex=-1;
  unsigned pendingStart=0, pendingSize=0;
};
inline Store& store() { static Store value; return value; }
inline bool valid(int index) { return index>=0 && index<count; }

// The metadata mutex serializes all non-RT mailbox ownership. Invalidation
// cancels an outstanding copy before the PLC can destroy its variable storage.
inline void cancelPending(Store& s) {
  if (s.pendingIndex<0) return;
  mailbox().cancel();
  s.entries[s.pendingIndex].snapshotToken=0;
  s.pendingIndex=-1;
}
inline void finish(Store& s) {
  if (s.pendingIndex<0 || !mailbox().ready()) return;
  auto& e=s.entries[s.pendingIndex];
  try {
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out<<"ECMCPLCV1 "<<e.snapshotToken<<" "<<s.pendingStart<<" "<<s.pendingSize<<"\n";
    out<<std::setprecision(17);
    for (unsigned i=0;i<s.pendingSize;++i) out<<mailbox().values()[i]<<"\n";
    e.response=out.str();
    e.status=e.snapshotToken;
  } catch (...) { e.response.clear(); e.status=0; }
  cancelPending(s);
}
inline void invalidate(int index) {
  if (!valid(index)) return;
  auto& s=store();
  std::lock_guard<std::mutex> lock(s.mutex);
  if (s.pendingIndex==index) cancelPending(s);
  s.entries[index]=Entry{};
}
inline void publish(int index,std::string metadata,
                    std::vector<ecmcParameterSnapshot::Source> sources={}) {
  if (!valid(index)) return;
  auto& s=store();
  std::lock_guard<std::mutex> lock(s.mutex);
  if (s.pendingIndex==index) cancelPending(s);
  s.entries[index]=Entry{};
  if (metadata.size()+64<=capacity) {
    s.entries[index].metadata=std::move(metadata);
    s.entries[index].sources=std::move(sources);
  }
}
inline bool request(int index,int token) {
  if (!valid(index) || token==0 || token==(-2147483647-1)) return false;
  auto& s=store();
  std::lock_guard<std::mutex> lock(s.mutex);
  const auto now=std::chrono::steady_clock::now();
  if (now<s.nextRequest) return false;
  auto& e=s.entries[index];
  unsigned start=0, size=0;
  if (token<0 && !e.metadata.empty()) {
    start=(static_cast<unsigned>(-token)&63u)*snapshotSize;
    if (start>=e.sources.size()) return false;
    size=std::min(snapshotSize,static_cast<unsigned>(e.sources.size()-start));
  }
  finish(s);
  cancelPending(s);
  s.nextRequest=now+std::chrono::seconds(1);
  e.response.clear();
  e.snapshotToken=0;
  e.status=token<0 ? 0 : -token;
  if (e.metadata.empty()) return true;
  if (token<0) {
    if (!mailbox().submit(e.sources.data()+start,size)) return false;
    e.snapshotToken=token;
    s.pendingIndex=index;
    s.pendingStart=start;
    s.pendingSize=size;
    return true;
  }
  try {
    e.response="ECMCPLC1 "+std::to_string(token)+"\n"+e.metadata;
    e.status=token;
  } catch (...) { e.response.clear(); }
  return true;
}
inline int status(int index) {
  if (!valid(index)) return 0;
  auto& s=store();
  std::lock_guard<std::mutex> lock(s.mutex);
  finish(s);
  return s.entries[index].status;
}
inline bool read(int index,char* data,size_t max,size_t* actual) {
  if (!valid(index) || !data || !actual) return false;
  auto& s=store();
  std::lock_guard<std::mutex> lock(s.mutex);
  auto& e=s.entries[index];
  finish(s);
  *actual=0;
  if (e.response.size()>max) return false;
  e.response.copy(data,e.response.size());
  *actual=e.response.size();
  return true;
}
}
#endif
