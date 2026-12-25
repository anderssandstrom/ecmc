// Native prototype logging. Synchronous output: not for an RT cyclic thread.
#include "ecmcRtLogger.h"
#include <cstdarg>
#include <cstdio>

unsigned int debug_print_flags = 0;
unsigned int die_on_error_flags = 0;

extern "C" int ecmcNativePrint(int level, const char *format, ...) {
  (void)level;
  va_list args;
  va_start(args, format);
  const int result = vfprintf(stderr, format, args);
  va_end(args);
  return result;
}

static void logSource(const char *level, int type, int index,
                      const char *format, va_list args) {
  fprintf(stderr, "%s [%d:%d] ", level, type, index);
  vfprintf(stderr, format, args);
}
#define NATIVE_LOG(Name, Level) \
void ecmcRtLoggerLog##Name##Source(int type, int index, const char *format, ...) { \
  va_list args; va_start(args, format); \
  logSource(Level, type, index, format, args); va_end(args); \
}
NATIVE_LOG(Info, "INFO")
NATIVE_LOG(Error, "ERROR")
NATIVE_LOG(Warning, "WARNING")
NATIVE_LOG(Debug, "DEBUG")
#undef NATIVE_LOG
