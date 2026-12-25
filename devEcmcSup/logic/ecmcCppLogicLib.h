/*************************************************************************\
* Copyright (c) 2026 Paul Scherrer Institute
* ecmc is distributed subject to a Software License Agreement found
* in file LICENSE that is included with this distribution.
*
*  ecmcCppLogicLib.h
*
\*************************************************************************/

#ifndef ECMC_CPP_LOGIC_LIB_H_
#define ECMC_CPP_LOGIC_LIB_H_

#include "ecmcError.h"
#include <stddef.h>
#include <stdint.h>

class ecmcCppLogicLib : public ecmcError {
 public:
  struct Impl;

  explicit ecmcCppLogicLib(int index);
  ~ecmcCppLogicLib() override;

  int load(const char* libFilenameWP, const char* configStr);
  int appendMacros(const char* macrosText);
  void unload();
  void report();

  int exeRTFunc(int controllerErrorCode);
  int exeEnterRTFunc();
  int exeExitRTFunc();

  const char* getPortName() const;
  const char* getLastErrorMessage() const;
#ifdef ECMC_NATIVE_RUNTIME
  // Non-RT exact-type copies. Host must exclude cyclic execution and unload
  // (using the main native port lock during runtime); no borrowed pointers.
  bool readNativeExport(const char *name, uint32_t type, void *data, size_t bytes);
  bool writeNativeExport(const char *name, uint32_t type, const void *data, size_t bytes);
#endif

 private:
  Impl* impl_;
};

#endif
