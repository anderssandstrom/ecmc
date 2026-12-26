// Included in the production diagnostic publisher's anonymous namespace.
// Keep the same RT setters and backing atomics for both builds. Native hosts
// read these atomics on demand instead of creating EPICS records.
static_assert(std::atomic<double>::is_always_lock_free, "Native scan-time diagnostics require lock-free doubles");
class ecmcRtLoggerPortDriver {
public:
  explicit ecmcRtLoggerPortDriver(const char *) {}
  int lock() { mutex_.lock(); return 0; }
  int unlock() { mutex_.unlock(); return 0; }
  void setPlcScanTime(int plc, double seconds) {
    if (ecmcPlcDiagnostic::valid(plc)) scanTime_[plc].store(seconds);
  }
  double scanTime(int plc) const { return scanTime_[plc].load(); }
  void publishMessage(int level, int type, int index, const char *message) {
    std::lock_guard<std::recursive_mutex> guard(mutex_);
    ++log_.messages;
    log_.level = level;
    log_.sourceType = type;
    log_.sourceIndex = index;
    snprintf(log_.message, sizeof(log_.message), "%s", message ? message : "");
  }
  void publishDropped(unsigned int count) {
    std::lock_guard<std::recursive_mutex> guard(mutex_);
    log_.dropped += count;
  }
  void readLog(ecmcNativeLogSnapshot &out) {
    std::lock_guard<std::recursive_mutex> guard(mutex_);
    out = log_;
  }
  ecmcEcDiag::Counter *registerDomainFailCounter(int master, int domain) {
    std::lock_guard<std::mutex> guard(domainFailRegistration);
    auto *head = domainFailHead.load(std::memory_order_acquire);
    for (auto *node = head; node; node = node->next)
      if (node->master == master && node->domain == domain) return &node->counter;
    std::unique_ptr<DomainFailPublication> node(new DomainFailPublication);
    node->master = master;
    node->domain = domain;
    node->next = head;
    auto *counter = &node->counter;
    domainFailHead.store(node.release(), std::memory_order_release);
    return counter;
  }
  // Native reads are on demand. No additional polling or transport dispatch.
  void service() {}
  // Native readback uses ecmcNativeVisitPVTResult and the existing result
  // store/reservation. No waveform copies or registration are required.
  int enablePVTReadback() { return 0; }
private:
  std::recursive_mutex mutex_;
  ecmcNativeLogSnapshot log_;
  std::atomic<double> scanTime_[ecmcPlcProfile::count]{};
};
