/*************************************************************************\
* Copyright (c) 2019 European Spallation Source ERIC
* ecmc is distributed subject to a Software License Agreement found
* in file LICENSE that is included with this distribution.
*
*  ecmcAsynPortDriverUtils.cpp
*
*  Created on: Jan 25, 2019
*      Author: anderssandstrom
*
\*************************************************************************/

#include "ecmcAsynPortDriverUtils.h"
#include "ecmcErrorsList.h"

#include <string.h>
#include <stdlib.h>
#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <cstdio>
#ifndef ECMC_NATIVE_RUNTIME
#include <initHooks.h>
#include "epicsTime.h"

/** Convert asyn type enum to string.
 *
 * \param[in] type Asyn type (from asynDriver https://github.com/epics-modules/asyn)
 *
 * \return Asyn type string.
 */
const char* asynTypeToString(long type) {
  switch (type) {
  case asynParamInt32:
    return "asynParamInt32";

  case asynParamFloat64:
    return "asynParamFloat64";

  case asynParamUInt32Digital:
    return "asynParamUInt32Digital";

  case asynParamOctet:
    return "asynParamOctet";

  case asynParamInt8Array:
    return "asynParamInt8Array";

  case asynParamInt16Array:
    return "asynParamInt16Array";

  case asynParamInt32Array:
    return "asynParamInt32Array";

  case asynParamFloat32Array:
    return "asynParamFloat32Array";

  case asynParamFloat64Array:
    return "asynParamFloat64Array";

  case asynParamGenericPointer:
    return "asynParamGenericPointer";

#ifdef ECMC_ASYN_ASYNPARAMINT64
  case asynParamInt64:
    return "asynParamInt64";

  case asynParamInt64Array:
    return "asynParamInt64Array";

#endif // ECMC_ASYN_ASYNPARAMINT64

  default:
    return "asynUnknownType";
  }
}

/** Convert EPICS dtyp field to asyn type.
 *
 * \param[in] typeStr field
 *
 * \return asyn param type enum.
 */
asynParamType stringToAsynType(char *typeStr) {
  if (strcmp("asynFloat64", typeStr) == 0) {
    return asynParamFloat64;
  }

  if (strcmp("asynInt32", typeStr) == 0) {
    return asynParamInt32;
  }

  if (strcmp("asynUInt32Digital", typeStr) == 0) {
    return asynParamUInt32Digital;
  }

  if ((strcmp("asynInt8ArrayIn",
              typeStr) == 0) || (strcmp("asynInt8ArrayOut", typeStr) == 0)) {
    return asynParamInt8Array;
  }

  if ((strcmp("asynInt16ArrayIn",
              typeStr) == 0) || (strcmp("asynInt16ArrayOut", typeStr) == 0)) {
    return asynParamInt16Array;
  }

  if ((strcmp("asynInt32ArrayIn",
              typeStr) == 0) || (strcmp("asynInt32ArrayOut", typeStr) == 0)) {
    return asynParamInt32Array;
  }

  if ((strcmp("asynFloat32ArrayIn",
              typeStr) == 0) ||
      (strcmp("asynFloat32ArrayOut", typeStr) == 0)) {
    return asynParamFloat32Array;
  }

  if ((strcmp("asynFloat64ArrayIn",
              typeStr) == 0) ||
      (strcmp("asynFloat64ArrayOut", typeStr) == 0)) {
    return asynParamFloat64Array;
  }

 #ifdef ECMC_ASYN_ASYNPARAMINT64

  if ((strcmp("asynInt64ArrayIn",
              typeStr) == 0) || (strcmp("asynInt64ArrayOut", typeStr) == 0)) {
    return asynParamInt64Array;
  }

  if (strcmp("asynInt64", typeStr) == 0) {
    return asynParamInt64;
  }
#endif // ECMC_ASYN_ASYNPARAMINT64


  //  asynParamOctet,
  //  asynParamGenericPointer

  return asynParamNotDefined;
}

/** Convert EPICS state to string.
 *
 * \param[in] state EPICS state enum.
 *
 * \return EPICS state string.
 */
const char* epicsStateToString(int state) {
  switch (state) {
  case initHookAtIocBuild:
    return "initHookAtIocBuild";

    break;

  case initHookAtBeginning:
    return "initHookAtBeginning";

    break;

  case initHookAfterCallbackInit:
    return "initHookAfterCallbackInit";

    break;

  case initHookAfterCaLinkInit:
    return "initHookAfterCaLinkInit";

    break;

  case initHookAfterInitDrvSup:
    return "initHookAfterInitDrvSup";

    break;

  case initHookAfterInitRecSup:
    return "initHookAfterInitRecSup";

    break;

  case initHookAfterInitDevSup:
    return "initHookAfterInitDevSup";

    break;

  case initHookAfterInitDatabase:
    return "initHookAfterInitDatabase";

    break;

  case initHookAfterFinishDevSup:
    return "initHookAfterFinishDevSup";

    break;

  case initHookAfterScanInit:
    return "initHookAfterScanInit";

    break;

  case initHookAfterInitialProcess:
    return "initHookAfterInitialProcess";

    break;

  case initHookAfterIocBuilt:
    return "initHookAfterIocBuilt";

    break;

  case initHookAtIocRun:
    return "initHookAtIocRun";

    break;

  case initHookAfterDatabaseRunning:
    return "initHookAfterDatabaseRunning";

    break;

  case initHookAfterCaServerRunning:
    return "initHookAfterCaServerRunning";

    break;

  case initHookAfterIocRunning:
    return "initHookAfterIocRunning";

    break;

  case initHookAtIocPause:
    return "initHookAtIocPause";

    break;

  case initHookAfterCaServerPaused:
    return "initHookAfterCaServerPaused";

    break;

  case initHookAfterDatabasePaused:
    return "initHookAfterDatabasePaused";

    break;

  case initHookAfterIocPaused:
    return "initHookAfterIocPaused";

    break;

  case initHookAfterInterruptAccept:
    return "initHookAfterInterruptAccept";

    break;

  default:
    return "Unknown state";

    break;
  }
  return "Unknown state";
}

#endif // ECMC_NATIVE_RUNTIME
