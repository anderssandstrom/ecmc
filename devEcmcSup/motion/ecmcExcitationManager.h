#ifndef ECMC_EXCITATION_MANAGER_H
#define ECMC_EXCITATION_MANAGER_H
#include "ecmcExcitationOwnership.h"
#include "ecmcPositionExcitation.h"
#include "ecmcDefinitions.h"
#include "ecmcAsynPortDriver.h"
class ecmcAxisBase;

// One instance per IOC. Commands and cycle() run under the existing main
// asyn-port/RT serialization. Storage lives for the entire IOC lifetime.
// No allocation, locks or parameter discovery in cycle().
class ecmcExcitationManager {
  friend class ecmcAxisBase;
 public:
  int enable(int value);
  asynStatus select(void *data, size_t bytes, asynParamType type);
  asynStatus writeExcCommand(unsigned index, void *data, size_t bytes, asynParamType type);
  asynStatus writeExcWave(unsigned index, void *data, size_t bytes, asynParamType type);
  asynStatus writeExcLimit(unsigned index, void *data, size_t bytes, asynParamType type);
  void cycle();
  void shutdown();
  void detach(ecmcAxisBase *axis);
  std::shared_ptr<const ecmcDataAccess> dataSource(const char *name);
 private:
  int createAsynParam(const char *name, asynParamType type, ecmcEcDataType ecType,
                      uint8_t *data, size_t bytes, ecmcAsynDataItem **out);
  int createExcLimitParams();
  int createExcWaveParams();
  int createExcStatusParams();
  int createExcCommandParams();
  bool acquire();
  bool settingsLocked() const;
  ecmcExcitationOwnership ownership_;
  ecmcAxisBase *axis_ = nullptr;
  int32_t selectedAxis_ = -1;
  ecmcAsynDataItem *axisParam_ = nullptr;
  ecmcPositionExcitation generator_;
  ecmcAsynDataItem *excCommandParams_[3] = {};
  int32_t excCommandValues_[3] = {};
  ecmcAsynDataItem *excStatusParams_[6] = {};
  // Last preflight clearance calculation; NaN until evaluated.
  ecmcAsynDataItem *excClearanceParams_[8] = {};
  double excClearance_[8] = {};
  int excState_ = 0;
  // 0 none, 1 operator stop, 2 position limit, 3 feedback invalid,
  // 4 following error, 5 stopping clearance, 6 interlock/disable.
  int excAbortReason_ = 0;
  double excProgress_ = 0, excPos_ = 0, excVel_ = 0, excAcc_ = 0;
  ecmcAsynDataItem *excWaveParams_[6] = {};
  double excAmp_ = 0, excFreq_ = 1, excDuration_ = 10, excRampTime_ = 0;
  double excWaveformMode_ = 0, excEndFreq_ = 1;
  ecmcAsynDataItem *excLimitParams_[5] = {};
  bool excEnabled_ = false;
  double excMinPos_ = 0, excMaxPos_ = 0, excMaxVel_ = 0, excMaxAcc_ = 0, excMaxLag_ = 0;
  double excitationMaxFollowingError_ = 0;
};
extern ecmcExcitationManager ecmcExcitation;
#endif
