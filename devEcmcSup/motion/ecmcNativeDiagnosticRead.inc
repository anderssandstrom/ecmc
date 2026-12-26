int ecmcNativeReadDiagnostic(const char *name, int index, int field, double *value) {
  if (!name || !value) return 1;
  if (!strcmp(name, "mcu.error")) *value = mcuError.load();
  else if (!strcmp(name, "mcu.threadStatus")) *value = mcuThreadStatus.load();
  else if (!strcmp(name, "plc.writeEnabled")) *value = plcWriteEnabled.load();
  else if (!strcmp(name, "plc.scanTime") && portDriver_ && ecmcPlcDiagnostic::valid(index))
    *value = portDriver_->scanTime(index);
  else if (!strcmp(name, "storage.size") && index >= 0 && index < ECMC_MAX_DATA_STORAGE_OBJECTS)
    *value = storageSize[index].load();
  else if (!strcmp(name, "masterSlave.status") && index >= 0 && index < ECMC_MAX_MST_SLVS_SMS)
    *value = masterSlaveStatusSnapshot[index].load();
  else if (index >= 0 && index < ECMC_MAX_AXES) {
    if (!strcmp(name, "axis.error")) *value = axisText[index].error.load();
    else if (!strcmp(name, "axis.warning")) *value = axisText[index].warning.load();
    else if (!strcmp(name, "axis.interlock")) *value = axisText[index].interlock.load();
    else if (!strcmp(name, "axis.ignored")) *value = axisText[index].ignored.load();
    else if (!strcmp(name, "axis.commandCount")) {
      switch (field) {
        case 0: *value = axisCmdMotorRecordRequestCounts_[index].load(); break;
        case 1: *value = axisCmdRequestCounts_[index].load(); break;
        case 2: *value = axisCmdExecuteCounts_[index].load(); break;
        default: return 1;
      }
    } else if (!strcmp(name, "axis.masterSlaveBlock")) {
      switch (field) {
        case 0: *value = axisMsBlockStates_[index].load(); break;
        case 1: *value = axisMsBlockCounts_[index].load(); break;
        case 2: *value = axisMsBlockCycles_[index].load(); break;
        default: return 1;
      }
    } else return 1;
  } else return 1;
  return 0;
}
int ecmcNativeReadDomainCounter(int master, int domain, int *value) {
  if (!value) return 1;
  for (auto *node = domainFailHead.load(std::memory_order_acquire); node; node = node->next)
    if (node->master == master && node->domain == domain) {
      *value = node->counter.load(); return 0;
    }
  return 1;
}
int ecmcNativeReadTiming(int slave, int direction, int64_t *values, size_t count) {
  if (!values || count != ECMC_EC_TIMING_FIELDS || slave < 0 || slave >= EC_MAX_SLAVES ||
      direction < 0 || direction >= ECMC_EC_TIMING_DIRECTIONS) return 1;
  auto &slot = ecTiming_[slave][direction];
  const unsigned before = slot.version.load(std::memory_order_acquire);
  if (before & 1u) return 1;
  for (size_t i = 0; i < count; ++i) values[i] = slot.value[i].load(std::memory_order_acquire);
  return before == slot.version.load(std::memory_order_acquire) ? 0 : 1;
}
int ecmcNativeReadLog(ecmcNativeLogSnapshot *snapshot) {
  if (!snapshot || !portDriver_) return 1;
  portDriver_->readLog(*snapshot);
  return 0;
}
