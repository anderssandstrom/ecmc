#!/usr/bin/env python3
"""Compile the profile registry against a minimal trajectory test double."""
from pathlib import Path
import tempfile
import subprocess
import os

root = Path(__file__).resolve().parents[1]
header = (root / "devEcmcSup/motion/ecmcPVTProfileStore.h").read_text()
with tempfile.TemporaryDirectory() as tmp:
    p = Path(tmp)
    (p / "store.h").write_text(header)
    (p / "ecmcAxisPVTSequence.h").write_text(r'''
#include <cstddef>
struct ecmcPvtPoint {
  ecmcPvtPoint(double, double, double) {}
};
struct ecmcAxisPVTSequence {
  std::size_t n = 0;
  bool relative = false;
  std::size_t capacity = 0;
  void reserveResultCapacity(std::size_t count) { capacity = count; }
  std::size_t getResultCapacity() const { return capacity; }
  ecmcAxisPVTSequence(double, std::size_t) {}
  void addPoint(ecmcPvtPoint *p) { ++n; delete p; }
  std::size_t getSegCount() { return n ? n-1 : 0; }
  void setRelMode(bool r) { relative = r; }
};
''')
    (p / "test.cpp").write_text(r'''
#include "store.h"
#include <cassert>
int main() {
  using S = ecmcPVTProfileStore;
  S store;
  auto a = std::unique_ptr<S::Profile>(new S::Profile);
  auto b = std::unique_ptr<S::Profile>(new S::Profile);
  assert(S::appendAxis(*a, 1, .001, {{0,0,0},{1,1,0}}, false));
  assert(!S::appendAxis(*a, 1, .001, {{0,0,0},{1,1,0}}, false));
  assert(!S::appendAxis(*a, 2, .001, {{0,0,0},{2,1,0}}, false));
  assert(!S::appendAxis(*a, 2, .001, {{0,0,0},{0,1,0}}, false));
  assert(S::appendAxis(*a, 2, .001, {{0,0,0},{1,2,0}}, false));
  assert(S::appendAxis(*b, 1, .001, {{0,0,0},{2,3,0}}, true, 1000));
  assert(store.publish(0, std::move(a)));
  assert(store.publish(1, std::move(b)));
  assert(store.get(0)->axes.size() == 2);
  assert(store.get(1)->duration == 2);
  assert(store.get(0)->axes[0].trajectory.get() != store.get(1)->axes[0].trajectory.get());
  assert(store.get(1)->axes[0].trajectory->relative);
  assert(store.get(1)->axes[0].trajectory->capacity == 1000);
  assert(store.get(1)->triggerCapacity == 1000);
  assert(store.get(1)->triggerTimes.capacity() >= 1000);
  assert(!store.get(32));
  auto replacement = std::unique_ptr<S::Profile>(new S::Profile);
  assert(S::appendAxis(*replacement, 1, .001, {{0,0,0},{3,4,0}}, false));
  const auto *previous = store.get(0);
  assert(store.exchange(0, replacement));
  assert(replacement.get() == previous);
  assert(store.get(0)->duration == 3);
  assert(!store.exchange(32, replacement));
  assert(replacement.get() == previous);
}
''')
    subprocess.run([os.environ.get("CXX", "c++"), "-std=c++14", "-UNDEBUG",
                    str(p / "test.cpp"), "-o", str(p / "test")], check=True)
    subprocess.run([str(p / "test")], check=True)
