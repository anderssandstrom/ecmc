#ifndef ECMC_NATIVE_PLATFORM_H
#define ECMC_NATIVE_PLATFORM_H

// Linux native binding. Creation/destruction is configuration-time only.
// The runtime mutex is recursive and uses priority inheritance; do not
// silently fall back to a mutex without the configured protocol.
#include <pthread.h>
#include <sched.h>
#include <chrono>
#include <condition_variable>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <mutex>
#include <new>
#include <thread>

using ecmcPlatformMutex = pthread_mutex_t *;
constexpr int ecmcPlatformMutexLockOK = 0;

inline ecmcPlatformMutex ecmcPlatformMutexCreate() {
  auto *mutex = new (std::nothrow) pthread_mutex_t;
  if (!mutex) return nullptr;
  pthread_mutexattr_t attr;
  if (pthread_mutexattr_init(&attr)) {
    delete mutex;
    return nullptr;
  }
  int result = pthread_mutexattr_settype(&attr, PTHREAD_MUTEX_RECURSIVE);
  if (!result) result = pthread_mutexattr_setprotocol(&attr, PTHREAD_PRIO_INHERIT);
  if (!result) result = pthread_mutex_init(mutex, &attr);
  pthread_mutexattr_destroy(&attr);
  if (result) {
    delete mutex;
    return nullptr;
  }
  return mutex;
}

inline ecmcPlatformMutex ecmcPlatformMutexMustCreate() {
  auto mutex = ecmcPlatformMutexCreate();
  if (!mutex) std::abort();
  return mutex;
}

inline int ecmcPlatformMutexLock(ecmcPlatformMutex mutex) {
  return pthread_mutex_lock(mutex);
}
inline int ecmcPlatformMutexUnlock(ecmcPlatformMutex mutex) {
  return pthread_mutex_unlock(mutex);
}
// Caller must ensure all users are quiescent.
inline int ecmcPlatformMutexDestroy(ecmcPlatformMutex mutex) {
  const int result = pthread_mutex_destroy(mutex);
  if (!result) delete mutex;
  return result;
}

using ecmcPlatformThreadId = pthread_t;
constexpr int ecmcPlatformThreadPriorityLow = 0;
constexpr size_t ecmcPlatformThreadStackSmall = 128 * 1024;
inline size_t ecmcPlatformThreadGetStackSize(size_t bytes) { return bytes; }

namespace ecmcNativePlatformDetail {
struct ThreadStart {
  void (*entry)(void *);
  void *arg;
  char name[16];
};
inline void *startThread(void *arg) {
  std::unique_ptr<ThreadStart> start(static_cast<ThreadStart *>(arg));
#ifdef __linux__
  pthread_setname_np(pthread_self(), start->name);
#endif
  auto entry = start->entry;
  void *user = start->arg;
  start.reset(); // no allocation is kept by the cyclic callback
  entry(user);
  return nullptr;
}
inline ecmcPlatformThreadId createThread(const char *name, int priority,
    size_t stackSize, void (*entry)(void *), void *arg, bool joinable) {
  if (!entry || priority < 0) return {};
  std::unique_ptr<ThreadStart> start(new (std::nothrow) ThreadStart{entry, arg, {}});
  if (!start) return {};
  if (name) std::strncpy(start->name, name, sizeof(start->name) - 1);
  pthread_attr_t attr;
  if (pthread_attr_init(&attr)) return {};
  const int policy = priority ? SCHED_FIFO : SCHED_OTHER;
  sched_param sched{};
  sched.sched_priority = priority;
  int result = pthread_attr_setinheritsched(&attr, PTHREAD_EXPLICIT_SCHED);
  if (!result) result = pthread_attr_setschedpolicy(&attr, policy);
  if (!result) result = pthread_attr_setschedparam(&attr, &sched);
  if (!result && stackSize) {
    const size_t minimum = static_cast<size_t>(PTHREAD_STACK_MIN);
    result = pthread_attr_setstacksize(&attr, stackSize < minimum ? minimum : stackSize);
  }
  if (!result && !joinable)
    result = pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
  pthread_t id{};
  if (!result) {
    // Transfer ownership before creation: the new thread may run immediately.
    ThreadStart *context = start.release();
    result = pthread_create(&id, &attr, startThread, context);
    if (result) delete context;
  }
  pthread_attr_destroy(&attr);
  return result ? ecmcPlatformThreadId{} : id;
}
}

// Runtime and logger have process-lifetime workers. A privileged RT request
// fails explicitly if SCHED_FIFO is unavailable, enabling existing fallback.
inline ecmcPlatformThreadId ecmcPlatformThreadCreate(const char *name,
    int priority, size_t stackSize, void (*entry)(void *), void *arg) {
  return ecmcNativePlatformDetail::createThread(name, priority, stackSize, entry, arg, false);
}
// Object-owned workers must join before freeing their state or events.
inline ecmcPlatformThreadId ecmcPlatformThreadCreateJoinable(const char *name,
    int priority, size_t stackSize, void (*entry)(void *), void *arg) {
  return ecmcNativePlatformDetail::createThread(name, priority, stackSize, entry, arg, true);
}
inline int ecmcPlatformThreadJoin(ecmcPlatformThreadId thread) {
  return pthread_join(thread, nullptr);
}
inline void ecmcPlatformThreadSleep(double seconds) {
  if (seconds > 0) std::this_thread::sleep_for(std::chrono::duration<double>(seconds));
}

// Binary auto-reset event for non-RT configuration/worker communication.
// Signals coalesce. Never wait or signal this implementation from the RT loop.
enum ecmcPlatformEventState { ecmcPlatformEventEmpty, ecmcPlatformEventFull };
struct ecmcNativeEvent {
  std::mutex mutex;
  std::condition_variable cv;
  bool pending = false;
};
using ecmcPlatformEventId = ecmcNativeEvent *;
inline ecmcPlatformEventId ecmcPlatformEventCreate(ecmcPlatformEventState initial) {
  try {
    auto *event = new ecmcNativeEvent;
    event->pending = initial == ecmcPlatformEventFull;
    return event;
  } catch (...) {
    return nullptr;
  }
}
inline void ecmcPlatformEventSignal(ecmcPlatformEventId event) {
  { std::lock_guard<std::mutex> guard(event->mutex); event->pending = true; }
  event->cv.notify_one();
}
inline void ecmcPlatformEventWait(ecmcPlatformEventId event) {
  std::unique_lock<std::mutex> guard(event->mutex);
  event->cv.wait(guard, [event] { return event->pending; });
  event->pending = false;
}
// Only after every producer and waiter has stopped.
inline void ecmcPlatformEventDestroy(ecmcPlatformEventId event) { delete event; }

#endif
