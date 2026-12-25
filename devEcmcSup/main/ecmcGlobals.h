/*************************************************************************\
* Copyright (c) 2019 European Spallation Source ERIC
* ecmc is distributed subject to a Software License Agreement found
* in file LICENSE that is included with this distribution.
*
*  ecmcGlobals.h
*
*  Created on: Jan 10, 2019
*      Author: anderssandstrom
*
\*************************************************************************/

#ifndef ECMC_GLOBALS_H_
#define ECMC_GLOBALS_H_
#include "ecmcErrorsList.h"
#include "ecmcBackend.h"
#include "ecmcPlatform.h"
#include "ecmcEc.h"
#include "ecmcAxisBase.h"
#include "ecmcAxisGroup.h"
#include "ecmcDataStorage.h"
#include "ecmcPLCMain.h"
#include "ecmcMotion.h"
#ifdef ECMC_NATIVE_RUNTIME
#include "ecmcNativeDataItem.h"
#else
#include "ecmcAsynDataItem.h"
#endif
#ifdef ECMC_NATIVE_RUNTIME
class ecmcMotorRecordController;
#else
#include "ecmcMotorRecordController.h"
#endif
#include "ecmcPluginLib.h"
#include "ecmcCppLogicLib.h"
#include "ecmcPVTController.h"
#include "ecmcLookupTable.h"
#include "ecmcMasterSlaveStateMachine.h"

ecmcAxisBase *axes[ECMC_MAX_AXES];
ecmcAxisGroup *axisGroups[ECMC_MAX_AXES];
size_t axisGroupCounter = 0;
ecmcEc *ec;
ecmcDataStorage  *dataStorages[ECMC_MAX_DATA_STORAGE_OBJECTS];
ecmcPLCMain *plcs;
ecmcBackendPort *asynPort = NULL;
ecmcBackendDataItem   *mainAsynParams[ECMC_ASYN_MAIN_PAR_COUNT];
ecmcMainThreadDiag  threadDiag = { 0 };
app_mode_type appModeCmd, appModeCmdOld, appModeStat;
ecmcMotorRecordController *asynPortMotorRecord;
ecmcPluginLib *plugins[ECMC_MAX_PLUGINS];
ecmcCppLogicLib *cppLogics[ECMC_MAX_PLUGINS];
ecmcPluginLib *safetyplugin = NULL;
ecmcShm shmObj;
ecmcPVTController *pvtCtrl_ = NULL;
ecmcLookupTable<double, double>  *luts[ECMC_MAX_LUTS];
ecmcMasterSlaveStateMachine *masterSlaveSMs[ECMC_MAX_MST_SLVS_SMS];

// Mutex for motor record access
ecmcPlatformMutex ecmcRTMutex;
int axisDiagIndex;
int diagnosticsUpdateFreqHz;
int controllerError              = ERROR_MAIN_IN_STARTUP_PHASE;
int controllerErrorOld           = -2;
int controllerReset              = 0;
const char *controllerErrorMsg   = "ERROR_MAIN_IN_STARTUP_PHASE";
uint64_t    ecmcUpdatedCounter   = 0;
int asynSkipCyclesFastest        = -1;
int asynSkipUpdateCounterFastest = 0;
int ecTimeoutSeconds             = EC_START_TIMEOUT_S;
double mcuFrequency              = MCU_FREQUENCY;
double mcuPeriod                 = MCU_PERIOD_NS;
int    sampleRateChangeAllowed   = 1;
int    blockCmdParserInRt        = 0;
int    pluginsError              = 0;
int    cppLogicError          = 0;
int    safetypluginError         = 0;
int    shmInitError              = 0;
int    shmAccessError            = 0;
int    currentMasterSlaveSMIndex = 0;
int    allowCallbackEpicsState   = 0;
int    epicsHookState            = 0;

#endif  /* ECMC_GLOBALS_H_ */
