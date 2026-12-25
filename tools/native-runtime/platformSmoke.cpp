#include "ecmcPlatform.h"
#include <atomic>
#include <cerrno>

struct Worker {
  ecmcPlatformMutex mutex;
  ecmcPlatformEventId entered;
  std::atomic<int> result{0};
};

static void lockWorker(void *arg) {
  auto *worker = static_cast<Worker *>(arg);
  int policy = -1;
  sched_param sched{};
  if (pthread_getschedparam(pthread_self(), &policy, &sched) ||
      policy != SCHED_OTHER || sched.sched_priority != 0) {
    worker->result.store(-1);
    ecmcPlatformEventSignal(worker->entered);
    return;
  }
  ecmcPlatformEventSignal(worker->entered);
  if (ecmcPlatformMutexLock(worker->mutex) != ecmcPlatformMutexLockOK) {
    worker->result.store(-2);
    return;
  }
  worker->result.store(1);
  ecmcPlatformMutexUnlock(worker->mutex);
}

int main() {
  auto mutex = ecmcPlatformMutexCreate();
  auto event = ecmcPlatformEventCreate(ecmcPlatformEventEmpty);
  if (!mutex || !event) return 1;
  if (ecmcPlatformMutexLock(mutex) || ecmcPlatformMutexLock(mutex)) return 2;
  Worker worker{mutex, event};
  auto thread = ecmcPlatformThreadCreateJoinable("ecmcTest", 0,
    ecmcPlatformThreadGetStackSize(ecmcPlatformThreadStackSmall), lockWorker, &worker);
  if (!thread) return 3;
  ecmcPlatformEventWait(event);
  if (worker.result.load() != 0) return 4;
  if (ecmcPlatformMutexUnlock(mutex) || worker.result.load() != 0) return 5;
  if (ecmcPlatformMutexUnlock(mutex) || ecmcPlatformThreadJoin(thread) ||
      worker.result.load() != 1) return 6;
  if (ecmcPlatformMutexDestroy(mutex)) return 7;
  ecmcPlatformEventSignal(event);
  ecmcPlatformEventSignal(event);
  ecmcPlatformEventWait(event);
  // A binary event consumes both coalesced signals together.
  { std::lock_guard<std::mutex> guard(event->mutex); if (event->pending) return 8; }
  ecmcPlatformEventDestroy(event);
  auto full = ecmcPlatformEventCreate(ecmcPlatformEventFull);
  if (!full) return 9;
  ecmcPlatformEventWait(full);
  ecmcPlatformEventDestroy(full);
  // A priority outside the OS range must fail, not create a normal thread.
  if (ecmcPlatformThreadCreateJoinable("badprio", sched_get_priority_max(SCHED_FIFO) + 1,
      0, lockWorker, &worker)) return 10;
  return 0;
}
