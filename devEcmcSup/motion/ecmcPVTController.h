/*************************************************************************\
* Copyright (c) 2024 Paul Scherrer Institut
* ecmc is distributed subject to a Software License Agreement found
* in file LICENSE that is included with this distribution.
*
*  ecmcPVTController.h
*
*  Created on: September 04, 2024
*      Author: anderssandstrom
*
\*************************************************************************/

#ifndef ECMCPVTCONTROLLER_H_
#define ECMCPVTCONTROLLER_H_

enum ecmcPVTSMType {
  ECMC_PVT_IDLE                         = 0,
  ECMC_PVT_ENABLE_AXES                  = 1,
  ECMC_PVT_TRIGG_MOVE_AXES_TO_START     = 2,
  ECMC_PVT_WAIT_FOR_AXES_TO_REACH_START = 3,
  ECMC_PVT_TRIGG_PVT                    = 4,
  ECMC_PVT_EXECUTE_PVT                  = 5,
  ECMC_PVT_ABORT                        = 6,
  ECMC_PVT_ERROR                        = 7,
};

#define ECMC_PVT_EC_ENTRY_TRIGGER "pvtctrl.trigg.output"

// For future use when timestamped output might be needed
//#define ECMC_PVT_EC_ENTRY_TRIGGER_TIME "pvtctrl.trigg.timestamp"

#include "ecmcErrorsList.h"
#include "ecmcBackend.h"
#include "ecmcDataLink.h"
#include "ecmcAxisPVTSequence.h"
#include "ecmcAxisBase.h"
#include <vector>
#include "ecmcPVTProfileStore.h"

class ecmcMotionStateYamlWriter;

class ecmcEcEntry;

class ecmcPVTController: public ecmcDataLink {
  friend class ecmcMotionStateYamlWriter;
  public:
    ecmcPVTController(ecmcBackendPort *asynPortDriver,double sampleTime);
    ~ecmcPVTController();
    void   addAxis(ecmcAxisBase* axis);
    void   clearPVTAxes();    
    size_t getCurrentTriggerId();
    double getCurrentTime();
    void   execute();
    void   setExecute(bool execute);
    bool   getBusy();
    // RT-only entry point for a previously bound profile.
    int    startBoundProfile();
    struct ProfileBinding {
      ecmcAxisBase *axis;
      ecmcAxisPVTSequence *trajectory;
    };
    // Non-RT configuration; allocate only when independent profiles are used.
    void prepareIndependentBindings();
    // Startup only; ownership transfers to the controller on publication.
    bool registerProfile(unsigned int id, std::unique_ptr<ecmcPVTProfileStore::Profile> profile);
    bool hasProfile(unsigned int id) const;
    // Non-RT readers must exclude profile replacement and RT writes.
    const ecmcPVTProfileStore::Profile *getProfileResult(unsigned int id) const {
      return profiles_ ? profiles_->get(id) : nullptr;
    }
    bool exchangeProfile(unsigned int id, std::unique_ptr<ecmcPVTProfileStore::Profile> &profile);
    int selectProfile(unsigned int id, ecmcAxisBase *const *axisTable, size_t axisCount);
    int startIndependentBoundProfile();
    // RT-only, caller supplies an already prepared group.
    int bindIndependentProfile(const ProfileBinding *bindings, size_t count);
    void restoreIndependentBindings();
    bool independentBindingsActive() const;
    // Access under the existing RT exclusion, or from the RT sequence runner.
    bool sequenceOwned() const { return sequenceOwned_; }
    void setSequenceOwned(bool owned) { sequenceOwned_ = owned; }
    bool asynReserved() const { return asynOperationDepth_ || asynRunPending_; }
    bool beginAsynOperation() {
      if (sequenceOwned_ || independentBindingsActive()) return false;
      ++asynOperationDepth_;
      return true;
    }
    void endAsynOperation() { if (asynOperationDepth_) --asynOperationDepth_; }
    void setAsynRunPending(bool pending) { asynRunPending_ = pending; }
    // Time arguments are seconds, relative to interpolation start.
    int    startTriggeredBoundProfile(double start, double period, size_t count, double pulse);
    void   restoreSequenceTrigger();
    bool   containsAxis(ecmcAxisBase *axis) const;
    unsigned int abortGeneration() const { return abortGeneration_; }
    unsigned int runGeneration() const { return runGeneration_; }
    bool triggersDone(size_t count) const {
      return count && static_cast<size_t>(softTrigger_) >= count && (newTrg_ || !busy_);
    }
    void   errorReset();
    int    abortPVT();
    int    setData(std::shared_ptr<ecmcDataAccess> entry, int entryIndex, int bitIndex);
    int    setEcEntry(ecmcEcEntry *entry, int entryIndex, int bitIndex);
    int    setTriggerInfo(double start, double between,double end, size_t count);
    int    setTriggerDuration(double durationS);
    ecmcPVTSMType getSMState();

  private:
    int    setEnable(bool enable);
    int    checkEnabledState(bool enabled);
    int    triggMoveAxesToStart();
    int    axesAtStart();
    int    triggPVT();
    int    axisNotBusy();
    int    validate();
    int    anyAxisInterlocked();
    void   initPVT();
    int    setAxesBusy(bool busy);
    void   setAxesDAQTrgMode();
    int    initAsyn();
    void   refreshAsyn();
    void   setTriggerOutput(bool high);
    int    validateAxisBindings();

    double sampleTime_;
    double nextTime_, endTime_;
    std::vector<double> startPositions_;
    std::vector<ecmcAxisBase*> axes_;
    std::vector<ecmcAxisPVTSequence*> pvtObjs_;
    bool executeOld_, execute_;
    ecmcPVTSMType state_;
    ecmcPVTSMType stateOld_;
    bool busy_;
    bool sequenceOwned_ = false;
    unsigned int asynOperationDepth_ = 0;
    bool asynRunPending_ = false;
    struct IndependentBindings {
      std::vector<ecmcAxisBase*> savedAxes;
      std::vector<ecmcAxisPVTSequence*> savedObjects;
      std::vector<double> savedStartPositions;
      std::vector<ProfileBinding> previous;
      bool active = false;
    };
    std::unique_ptr<IndependentBindings> independent_;
    std::unique_ptr<ecmcPVTProfileStore> profiles_;
    ecmcPVTProfileStore::Profile *activeProfile_ = nullptr;
    void finishProfileAcquisition(bool valid);
    unsigned int abortGeneration_ = 0;
    unsigned int runGeneration_ = 0;
    bool sequenceTriggerActive_ = false;
    double savedTriggerStart_ = 0, savedTriggerEnd_ = 0;
    double savedTriggerPeriod_ = 0, savedTriggerDuration_ = 0;
    size_t savedTriggerCount_ = 0;
    bool triggerDefined_;
    bool triggerValidatedOK_;
    size_t triggerEcEntryIndex_;
    //size_t triggerStartPoint_;
    //size_t triggerEndPoint_;
    size_t triggerCount_;
    double triggerStartTime_;
    double triggerEndTime_;
    double triggerTimeBetween_;
    double triggerDuration_;
    size_t triggerCurrentId_;
    bool   newTrg_;
    bool   triggerOutputHigh_;
    bool   axesBusyState_;
    bool   axesBusyStateValid_;
    double halfSampleTime_;
    ecmcBackendPort *asynPortDriver_;
    ecmcBackendDataItem *asynSoftTrigger_;
    int softTrigger_;
};
#endif  /* ECMCPVTCONTROLLER_H_ */
