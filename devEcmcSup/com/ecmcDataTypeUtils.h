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

/*Available strings:
 *  ec<masterId>.s<slaveId>.<alias>  (defaults complete ecentry)
 *  ec<masterId>.s<slaveId>.<alias>.<bit> (only one bit)
 *  <alias> (global simulation slave entry)
 *  <alias>.<bit> (only one bit of global simulation slave entry)
*/
// alias must provide at least EC_MAX_OBJECT_PATH_CHAR_LENGTH bytes.
int parseEcPath(char *ecPath,
                int  *master,
                int  *slave,
                char *alias,
                int  *bit);

/** \brief Parse main ECMC object type from string.\n
 *
 * \param[in] objPath variable name.\n
 * \param[out] objIndex Object index.\n
 * \param[out] objectType Object type.\n
 *
 * \return 0 if success or otherwise an error code.\n
 */
int getMainObjectType(char           *objPath,
                      int            *objIndex,
                      mainObjectType *objectType);

/** \brief Parse Axis sub object type from string.\n
 *
 * \param[in] objPath variable name.\n
 * \param[out] objIndex Object index.\n
 * \param[out] objectType Object type.\n
 *
 * \return 0 if success or otherwise an error code.\n
 */
int getAxSubObjectType(char              *objPath,
                       axisSubObjectType *objectType);

/** \brief Parse Axis Encoder function type from string.\n
 *
 * \param[in] objPath variable name.\n
 * \param[out] objectFunction Object Function.\n
 *
 * \return 0 if success or otherwise an error code.\n
 */
int getAxEncFuncType(char *objPath,
                     int  *objectFunction);

/** \brief Parse Axis Drive function type from string.\n
 *
 * \param[in] objPath variable name.\n
 * \param[out] objectFunction Object Function.\n
 *
 * \return 0 if success or otherwise an error code.\n
 */
int getAxDriveFuncType(char *objPath,
                       int  *objectFunction);

/** \brief Parse Axis Monitor function type from string.\n
 *
 * \param[in] objPath variable name.\n
 * \param[out] objectFunction Object Function.\n
 *
 * \return 0 if success or otherwise an error code.\n
 */
int getAxMonFuncType(char *objPath,
                     int  *objectFunction);

/** \brief Parse Axis Main object function type from string.\n
 *
 * \param[in] objPath variable name.\n
 * \param[out] objectFunction Object Function.\n
 *
 * \return 0 if success or otherwise an error code.\n
 */
int getAxMainFuncType(char *objPath,
                      int  *objectFunction);

/** \brief Parse Ec Main object function type from string.\n
 *
 * \param[in] objPath variable name.\n
 * \param[out] objectFunction Object Function.\n
 *
 * \return 0 if success or otherwise an error code.\n
 */
int getEcMainFuncType(char *objPath,
                      int  *objectFunction);

/** \brief Parse PVT object function type from string.\n
 *
 * \param[in] objPath variable name.\n
 * \param[out] objectFunction Object Function.\n
 *
 * \return 0 if success or otherwise an error code.\n
 */
int getPVTCtrlFuncType(char *objPath,
                       int  *objectFunction);


#endif
