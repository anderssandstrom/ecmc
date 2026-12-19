/*************************************************************************\
* Copyright (c) 2019 European Spallation Source ERIC
* ecmc is distributed subject to a Software License Agreement found
* in file LICENSE that is included with this distribution.
*
*  ecmcAxisBase.h
*
*  Created on: Mar 10, 2016
*      Author: anderssandstrom
*
\*************************************************************************/

#ifndef ECMCAXISBASE_H_
#define ECMCAXISBASE_H_

#define __STDC_FORMAT_MACROS  // To "reinclude" inttypes
#include <atomic>
#include <vector>
#include "ecmcDataAccess.h"
#include "ecmcDefinitions.h"
#include "ecmcError.h"
#include "ecmcAsynPortDriver.h"
#include "ecmcDriveBase.h"
#include "ecmcDriveStepper.h"
#include "ecmcDriveDS402.h"
#include "ecmcEncoder.h"
#include "ecmcMonitor.h"
#include "ecmcPIDController.h"
#include "ecmcAxisSequencer.h"
#include "ecmcTrajectoryBase.h"
#include "ecmcTrajectoryS.h"
#include "ecmcTrajectoryTrapetz.h"
#include "ecmcAxisData.h"
#include "ecmcFilter.h"
#include "ecmcMotionUtils.h"
#include "ecmcPositionCompare.h"

class ecmcMotionStateYamlWriter;

enum axisState {
  ECMC_AXIS_STATE_STARTUP  = 0,
  ECMC_AXIS_STATE_DISABLED = 1,
  ECMC_AXIS_STATE_ENABLED  = 2,
};

typedef struct {
  unsigned char stopMRCmdTgl : 1;  // Trigger command toggle
  unsigned char stopMRVal    : 1;  // STOP value
  unsigned char syncMRCmdTgl : 1;  // Trigger command toggle
  unsigned char syncMRVal    : 1;  // SYNC value
  unsigned char cnenMRCmdTgl : 1;  // Trigger command toggle
  unsigned char cnenMRVal    : 1;  // CNEN value
  unsigned int  dummy        : 26;
} ecmcMRCmds;

class ecmcAxisBase : public ecmcError {
  friend class ecmcMotionStateYamlWriter;
public:
  ecmcAxisBase(ecmcAsynPortDriver *asynPortDriver,
               int                 axisID,
               double              sampleTime,
               ecmcTrajTypes       trajType);
  virtual ~ecmcAxisBase();
  virtual ecmcDriveBase*     getDrv()               = 0;
  virtual ecmcPIDController* getCntrl()             = 0;
  virtual int                validate()             = 0;
  virtual void               execute(bool masterOK) = 0;
  int                        setErrorID(int errorID) override;
  int                        setErrorID(int               errorID,
                                        ecmcAlarmSeverity severity) override;
  int                        setErrorID(const char *fileName,
                                        const char *functionName,
                                        int         lineNumber,
                                        int         errorID) override;
  int                        setErrorID(const char       *fileName,
                                        const char       *functionName,
                                        int               lineNumber,
                                        int               errorID,
                                        ecmcAlarmSeverity severity) override;
  int                        getCntrlError(double *error);
  int                        setEnable(bool enable);
  int                        setEnableAtStartup(bool enable);
  bool                       getEnable();
  bool                       getEnabled();  // Enable and Enabled
  bool                       getEnabledOnly();  // Only Enabled
  void                       preExecute(bool masterOK);
  void                       postExecute(bool masterOK);
  int                        setExecute(bool execute);
  int                        setExecute(bool execute, bool ignoreBusy);
  void setMotionStartPermissive(const bool *permissive, bool *cancelOnDisable = nullptr) {
    motionStartPermissive_ = permissive;
    motionStartDisableRequest_ = cancelOnDisable;
  }
  // RT-only: a motion request is accepted but Execute has not started yet.
  // Do not use global Busy alone (it also has other owners).
  bool getMotionStartPending() const {
    return autoEnableRequest_ || motionStartPending_;
  }
  int getActiveInterlock() const { return data_.interlocks_.interlockStatus; }
  bool                       getExecute();
  int                        getAxisHomed(bool *homed);
  int                        setAxisHomed(bool homed);
  int                        getEncScaleNum(double *scale);
  int                        setEncScaleNum(double scale);
  int                        getEncScaleDenom(double *scale);
  int                        setEncScaleDenom(double scale);
  int                        getEncPosRaw(int64_t *rawPos);
  bool                       getLimitBwd();
  bool                       getLimitFwd();
  int                        setEncInvHwReady(int invert);
  int                        loadEncLookupTable(const char* filename);
  int                        setEncLookupTableEnable(int enable);
  int                        setCommand(motionCommandTypes command);
  int                        setCmdData(int cmdData);
  void                       bumpMotionCommandMotorRecordRequestCounter();
  unsigned int               getMotionCommandMotorRecordRequestCounter() const;
  unsigned int               getMotionCommandRequestCounter() const;
  unsigned int               getMotionCommandExecuteCounter() const;
  motionCommandTypes         getCommand();
  int                        getCmdData();
  // Updated by the non-RT motor-record/asyn thread and read by RT PLCs.
  // Relaxed atomics avoid taking the asyn controller lock in the RT path.
  void setMotorRecordOffset(double value);
  double getMotorRecordOffset() const;
  void setMotorRecordDirection(int value) {
    motorRecordDirection_.store(value, std::memory_order_relaxed);
  }
  int getMotorRecordDirection() const {
    return motorRecordDirection_.load(std::memory_order_relaxed);
  }
  void setMotorRecordLoaded() {
    motorRecordLoaded_.store(1, std::memory_order_release);
  }
  bool getMotorRecordLoaded() const {
    return motorRecordLoaded_.load(std::memory_order_acquire) != 0;
  }
  int                        slowExecute();
  ecmcAxisDataStatus*        getAxisStatusDataPtr();
  // Configuration-time lookup of the same readable names supported by PLCs.
  static ecmcAxisDataType parseDataSource(const char *path, int *isBoolean = nullptr);
  std::shared_ptr<ecmcDataAccess> getDataSource(const char *path);
  int readDataSource(ecmcAxisDataType source, double *value);
  void invalidateDataSources();
  int                        getAxisDebugInfoData(char *buffer,
                                       int   bufferByteSize,
                                       int  *bytesUsed);
  ecmcTrajectoryBase*        getTraj();
  ecmcMonitor*               getMon();
  ecmcEncoder*               getEnc();
  ecmcEncoder*               getEnc(int  encIndex,
                                    int *error);
  ecmcEncoder*               getConfigEnc();  // get current encoder being configured
  ecmcEncoder*               getPrimEnc();
  ecmcEncoder*               getCSPEnc();
  int                        setTouchProbeArm(int encoderIndex, bool arm);
  ecmcEcTimedValue<double>   getTouchProbeResult(int encoderIndex,
                                                  uint64_t nearbyDcTimeNs,
                                                  int *error);
  ecmcPositionCompare*       getPositionCompare();
  int                        createPositionCompareAsynParams();
  int                        armPositionCompare(double target,
                                                int direction,
                                                uint64_t outputValue);
  int                        cancelPositionCompare();
  ecmcPositionCompareStatus  getPositionCompareStatus();
  ecmcAxisSequencer*         getSeq();
  int                        getPosAct(double *pos);
  int                        getPosSet(double *pos);
  int                        getVelSet(double *vel);
  int                        getVelAct(double *vel);
  axisTypes                  getAxisType();
  int                        getAxisID();
  void                       setReset(bool reset);
  bool                       getReset();
  int                        setAllowCmdFromPLC(bool enable);
  bool                       getAllowCmdFromPLC();
  void                       setInStartupPhase(bool startup);
  bool                       getInStartupPhase();
  bool getStartupCommandsHeld() const;
  const char *getStartupHoldReason() const;
  int getStartupBlockingAxis() const;
  int getStartupBlockingGroup() const;
  void setStartupHoldReason(const char *reason, int axis = -1, int group = -1) {
    // Internal callers supply static string literals; never allocate in RT.
    startupBlockingAxis_.store(axis, std::memory_order_release);
    startupBlockingGroup_.store(group, std::memory_order_release);
    startupHoldReason_.store(reason, std::memory_order_release);
  }
  void setStartupCommandsReleased(bool released) {
    if (!released) setStartupHoldReason("waiting for IOC/bus stabilization");
    startupCommandsReleased_.store(released, std::memory_order_release);
  }
  bool getMotorRecordStartupReady() const {
    return motorRecordStartupReady_.load(std::memory_order_acquire);
  }
  void setMotorRecordStartupReady(bool ready) {
    motorRecordStartupReady_.store(ready, std::memory_order_release);
  }
  int                        setEncDataSourceType(dataSource refSource);
  dataSource                 getTrajDataSourceType();
  dataSource                 getEncDataSourceType();
  int                        setRealTimeStarted(bool realtime);
  int                        getRealTimeStarted();
  bool                       getError();
  int                        getErrorID();
  void                       errorReset();
  int                        setSlavedAxisInError();
  int                        setSlavedAxisInterlock();
  int                        setSlavedAxisTrajSourceChanged();
  int                        setEnableLocal(bool enable);
  int                        validateBase();
  bool                       getBusy();
  bool                       getGlobalBusy();
  bool                       getLocalBusy();
  bool                       getTrajBusy();
  int                        getBlockCom();
  int                        setBlockCom(int block);
  int                        setExternalCommandBlockedError();
  int                        setMasterSlaveCommandBlockedError();
  int                        getCycleCounter();
  void                       printAxisStatus();
  int                        initAsyn();
  int                        setEcStatusOutputEntry(ecmcEcEntry *entry);
  int setStatusOutputData(std::shared_ptr<ecmcDataAccess> entry);
  motionDirection            getAxisSetDirection();
  int                        setModRange(double mod);
  double                     getModRange();
  int                        setModType(int type);
  int                        getModType();
  int                        setExtSetPos(double pos);
  int                        setExtActPos(double pos);
  int                        setEnableExtEncVeloFilter(bool enable);
  int                        setEnableExtTrajVeloFilter(bool enable);
  bool                       getEnableExtEncVeloFilter();
  bool                       getEnableExtTrajVeloFilter();
  int                        setExtTrajVeloFiltSize(size_t size);
  int                        getExtTrajVeloFiltSize();
  int                        setExtEncVeloFiltSize(size_t size);
  int                        getExtEncVeloFiltSize();
  int                        setEncVeloFiltSize(size_t size);
  int                        setEncVeloFiltEnable(bool enable);
  int                        setEncPosFiltSize(size_t size);
  int                        setEncPosFiltEnable(bool enable);
  int                        setDisableAxisAtErrorReset(bool disable);
  int                        moveAbsolutePosition(double positionSet,
                                                  double velocitySet,
                                                  double accelerationSet,
                                                  double decelerationSet);
  int                        moveAbsolutePosition(double positionSet);
  int moveRelativePosition(double positionSet,
                           double velocitySet,
                           double accelerationSet,
                           double decelerationSet);
  int moveVelocity(double velocitySet,
                   double accelerationSet,
                   double decelerationSet);
  int moveHome(int    nCmdData,
               double homePositionSet,
               double velocityTowardsCamSet,
               double velocityOffCamSet,
               double accelerationSet,
               double decelerationSet);
  int        movePVTAbs();
  int        movePVTAbs(bool ignoreBusy);  // Ignores busy (for triggering from PVT controller)
  int        moveHome(); // Use configs from encoder object
  int        setPosition(double homePositionSet);                  // Autosave
  int        stopMotion(int killAmplifier);
  int        setAutoEnableTimeout(double timeS);
  double     getAutoEnableTimeout();
  int        setAutoDisableAfterTime(double timeS);
  double     getAutoDisableAfterTime();
  int        setEnableAutoEnable(bool enable);
  int        setEnableAutoDisable(bool enable);
  int        getEnableAutoEnable();
  int        getEnableAutoDisable();
  int        setAutoDisableAtTgtLtch(bool enable);
  int        getAutoDisableAtTgtLtch();
  asynStatus axisAsynWriteCmd(void         *data,
                              size_t        bytes,
                              asynParamType asynParType);
  asynStatus axisAsynWriteTargetVelo(void         *data,
                                     size_t        bytes,
                                     asynParamType asynParType);
  asynStatus axisAsynWriteTargetPos(void         *data,
                                    size_t        bytes,
                                    asynParamType asynParType);
  asynStatus axisAsynWriteCommand(void         *data,
                                  size_t        bytes,
                                  asynParamType asynParType);
  asynStatus axisAsynWriteCmdData(void         *data,
                                  size_t        bytes,
                                  asynParamType asynParType);
  asynStatus axisAsynWriteSetEncPos(void         *data,
                                    size_t        bytes,
                                    asynParamType asynParType);
  asynStatus axisAsynWritePrimEncCtrlId(void         *data,
                                        size_t        bytes,
                                        asynParamType asynParType);
  asynStatus axisAsynWriteAcc(void         *data,
                              size_t        bytes,
                              asynParamType asynParType);
  asynStatus axisAsynWriteDec(void         *data,
                              size_t        bytes,
                              asynParamType asynParType);
  asynStatus axisAsynWriteSetTweakValue(void         *data,
                                        size_t        bytes,
                                        asynParamType asynParType);
  int        setAllowMotionFunctions(bool enablePos,
                                     bool enableConstVel,
                                     bool enableHome);
  // Accessed under the same serialization as axis status; never by logger.
  bool diagnosticTextPublished_ = false;
  int diagnosticTextError_ = 0, diagnosticTextWarning_ = 0;
  int diagnosticTextInterlock_ = 0, diagnosticTextIgnored_ = 0;
  bool ignoreDisabledMotionCmds_ = false;
  int setIgnoreDisabledMotionCommands(int enable) { ignoreDisabledMotionCmds_ = enable != 0; return 0; }
  bool ignoreMotionCommand(motionCommandTypes command);
  bool motionCommandDisabled(motionCommandTypes command);
  unsigned int ignoredMotionCommandCount_ = 0;
  motionCommandTypes lastIgnoredMotionCommand_ = ECMC_CMD_NOCMD;
  motionCommandTypes ignoredMotionMessage_ = ECMC_CMD_NOCMD;
  int        getAllowPos();
  int        getAllowConstVelo();
  int        getAllowHome();
  int        addEncoder();
  int        selectPrimaryEncoder(int index,
                                  int overrideError);
  int        selectPrimaryEncoder(int index);
  int        selectCSPDriveEncoder(int index);
  int        selectConfigEncoder(int index);
  int        getPrimaryEncoderIndex();                  // Control (PID)
  int setEncoderPowerBackup(int source, int backup, double tolerance);
  int setEncoderMode(int mode);
  int getEncoderMode() const { return encoderMode_; }
  int setEncoderForceOn(int force);
  int getEncoderForceOn() const;
  int getEncoderPowerSource() const { return encoderPowerSourceIndex_ + 1; }
  int getEncoderPowerBackup() const { return encoderPowerBackupIndex_ + 1; }
  double getEncoderPowerDiffTol() const { return encoderPowerDiffTol_; }
  int        getConfigEncoderIndex();                   // Config
  int        getDrvMode();
  int        getCSPDriveEncoderIndex();
  double     getExtSetPos();
  double     getExtActPos();
  int        setAllowSourceChangeWhenEnabled(bool allow);
  int        getAllowSourceChangeWhenEnabled();
  int        setAutoResetError(bool enable);
  void       setTargetVel(double velTarget);
  void       setTargetPos(double posTarget);
  void       setTargetPosAndCmd(double posTarget);
  int        syncTargetToActual();
  void       setAutoExecuteOnTargetPos(bool enable);
  bool       getAutoExecuteOnTargetPos() const;
  int        moveOnTargetPosWrite(double posTarget);
  void       setTargetPosToCurrSetPos();
  void       setTweakDist(double dist);
  double     getTweakDist();
  void       setAcc(double acc);
  void       setDec(double dec);
  void       setEmergencyStopInterlock(int stop);
  void       setExternalMaxVelo(double veloLimit,int active);
  double     getTrajVelo();
  double     getEncVelo();
  void       setMRSync(bool sync);    // SYNC motor record
  void       setMRStop(bool stop);    // STOP motor record
  void       setMRCnen(bool cnen);    // CNEN motor record
  int        setCntrlKp(double kp);
  int        setCntrlKi(double ki);
  int        setCntrlKd(double kd);
  int        setCntrlKff(double kff);
  void       setBlocked(bool blocked); // Block axes, for use in master slave systems
  bool       getBlocked(); // get blocked

  /*
     Ignore status when motor record tries to disable.
     Only to be used when axis groups and PSI PLC state machine is in use.
     This PLC code overrides the enable commands since indiviual virtual axes 
     are not allowed to disable during motion.
     NOTE: the disable bit will be set and ecmcAxisMotorRecord:setClosedLoop(0) will always return asynSuccess.
  */
  void       setMRIgnoreDisableStatusCheck(bool ignore);
  bool       getMRIgnoreDisableStatusCheck();  // Ignore status when

  int        getSumInterlock();
  int        getSumInterlockOrStop();  // also include no_execute stop interlock
  int        getSoftLimitInterlock();
  int        getPrintDbg();
  ecmcAxisPVTSequence* getPVTObject();
  double     getCurrentPositionSetpoint();
  ecmcAxisDataStatus* getAxisStatusStruct();
  bool       getHwReady();
  const char *getHwNotReadyReason();

  // Startup-only opt-in and bounds for commissioning.
  int setExcEnable(int enable);
  asynStatus writeExcCommand(unsigned index, void *data, size_t bytes, asynParamType type);
  asynStatus writeExcWave(unsigned index, void *data, size_t bytes, asynParamType type);
  asynStatus writeExcLimit(unsigned index, void *data, size_t bytes, asynParamType type);
  // Bind commissioning variables once, during PLC configuration.
  int bindExcPlc(const char *name, const double **real, const int **integer);
  int writeExcPlc(int index, double value);
  int setExcLimits(double minPos, double maxPos, double maxVel, double maxAcc, double maxLag);

protected:
  int createExcLimitParams();
  int createExcWaveParams();
  int createExcStatusParams();
  int createExcCommandParams();
  ecmcAsynDataItem *excCommandParams_[3] = {};
  int32_t excCommandValues_[3] = {};
  void refreshExcStatus();
  void checkExcProtection();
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
  // Experimental commissioning entry point, not exposed through IOC commands.
  bool startPositionExcitation(double frequency, double amplitude,
                               double duration, double maxOffset,
                               double maxVelocity, double maxAcceleration,
                               double rampSeconds, double maxFollowingError, bool validateOnly = false);
  void abortPositionExcitation();
  bool positionExcitationActive();
  double excitationMaxFollowingError_ = 0;
  static_assert(sizeof(double) == sizeof(unsigned long long),
                "motor-record offset cache requires a 64-bit double");
  static_assert(ATOMIC_LLONG_LOCK_FREE == 2 && ATOMIC_INT_LOCK_FREE == 2,
                "motor-record PLC cache requires lock-free atomics");
  std::atomic<unsigned long long> motorRecordOffsetBits_ {0};
  std::atomic<int> motorRecordDirection_ {0};
  std::atomic<int> motorRecordLoaded_ {0};
  std::atomic<bool> motorRecordStartupReady_ {true};
  std::atomic<bool> startupCommandsReleased_ {false};
  std::atomic<const char *> startupHoldReason_ {"waiting for IOC/bus stabilization"};
  std::atomic<int> startupBlockingAxis_ {-1}, startupBlockingGroup_ {-1};
  bool startupEnablePending_ {false};
  void       initVars();
  void       refreshDebugInfoStruct();

  int        createAsynParam(const char        *nameFormat,
                             asynParamType      asynType,
                             ecmcEcDataType     ecmcType,
                             uint8_t           *data,
                             size_t             bytes,
                             ecmcAsynDataItem **asynParamOut);
  void refreshStatusWd();
  void initControlWord();
  void initEncoders();  
  void autoEnableSM();
  int validateEncoderPowerBackup(int source, int backup);
  int executeStartupReference();
  bool encoderPowerReady();
  bool encoderPowerFeedbackReady();
  void switchEncoderPowerFeedback(int index);
  bool encoderPowerBackupSelected() const;
  void encoderPowerBackupSM();
  void encoderPowerEnableSM();
  void encoderPowerIdleSM();
  int prepareEncoderPowerMotion();
  void syncEncoderPowerPosition();
  void autoDisableSM();
  void refreshAsynTargetValue();
  void bumpMotionCommandRequestCounter();
  void bumpMotionCommandExecuteCounter();
  void publishMotionCommandCounters();
  bool commandValid(motionCommandTypes command);
  bool shouldSyncSetpointToActual();
  void clearStaleSoftLimitInterlockForValidTarget();

  ecmcTrajectoryBase *traj_;
  ecmcMonitor *mon_;
  ecmcEncoder *encArray_[ECMC_MAX_ENCODERS];
  ecmcPositionCompare positionCompare_;
  ecmcAxisSequencer seq_;
  std::vector<std::shared_ptr<ecmcDataAccess>> dataSources_;
  ecmcAxisData data_;
  axisState axisState_;

  // Axis default parameters over asyn I/O intr
  ecmcAsynPortDriver *asynPortDriver_;
  std::shared_ptr<ecmcDataAccess> statusOutputEntry_;
  ecmcFilter *extTrajVeloFilter_;
  ecmcFilter *extEncVeloFilter_;
  bool allowCmdFromOtherPLC_;
  bool executeCmdOld_;
  bool enableExtTrajVeloFilter_;
  bool enableExtEncVeloFilter_;
  bool disableAxisAtErrorReset_;
  bool firstEnableDone_;
  char diagBuffer_[AX_MAX_DIAG_STRING_CHAR_LENGTH];
  int printHeaderCounter_;
  double setEncoderPos_;
  ecmcTrajTypes currentTrajType_;
  int encPrimIndexAsyn_;
  int hwReadyOld_;
  int hwReady_;
  // Commads to trigger MR record actions like SYNC and STOP from ecmc over PVs
  ecmcMRCmds mrCmds_;
  ecmcMRCmds mrCmdsOld_;
  bool globalBusy_;
  bool ignoreMRDisableStatusCheck_;
  double autoEnableTimoutS_;
  double autoDisableAfterS_;
  bool autoEnableRequest_;
  bool encoderPowerEnablePending_;
  bool encoderPowerInitPending_;
  bool encoderPowerMoveCompleted_;
  int encoderMode_; // Auto power=0 (default), fixed encoder index=1..8
  int encoderPowerSourceIndex_;
  int encoderPowerBackupIndex_;
  double encoderPowerDiffTol_;
  bool encoderPowerBackupAligned_;
  const bool *motionStartPermissive_;
  bool *motionStartDisableRequest_ = nullptr;
  bool motionStartPending_;
  double autoEnableTimeCounter_;
  double autoDisbleTimeCounter_;
  bool enableAutoEnable_;
  bool enableAutoDisable_;
  bool autoDisableAtTgtLtchEnable_;
  bool autoDisableAtTargetLatched_;
  double positionTargetAsyn_;
  bool autoExecuteOnTargetPos_;
  ecmcAsynDataItem *statusWord2Param_;
  double invSampleTime_;
  bool masterSlaveBlocked_;
  bool enableAutoResetError_;
  unsigned int motionCommandMotorRecordRequestCounter_;
  unsigned int motionCommandRequestCounter_;
  unsigned int motionCommandExecuteCounter_;
};

#endif  /* ECMCAXISBASE_H_ */
