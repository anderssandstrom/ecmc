#ifndef ECMC_DATA_TYPE_UTILS_H
#define ECMC_DATA_TYPE_UTILS_H

#include "ecmcDefinitions.h"
#include <stddef.h>
#include <stdint.h>

// Generic EtherCAT data type helpers; no asyn or EPICS headers required.
ecmcEcDataType getEcDataTypeFromStr(const char *dt);
size_t         getEcDataTypeBits(ecmcEcDataType dt);
ecmcEcDataType getEcDataType(size_t bitLength,
                             bool   signedVal);
int            getEcDataTypeSigned(ecmcEcDataType dt);
int64_t        getEcDataTypeMinVal(ecmcEcDataType dt);
uint64_t       getEcDataTypeMaxVal(ecmcEcDataType dt);
const char*    getEcDataTypeStr(ecmcEcDataType dt);
size_t         getEcDataTypeByteSize(ecmcEcDataType dt);
int            getEcDataTypeIsFloat(ecmcEcDataType dt);
int            getEcDataTypeIsInt(ecmcEcDataType dt);

#endif
