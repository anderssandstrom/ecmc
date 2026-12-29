#ifndef ECMC_CONFIG_EXECUTION_H
#define ECMC_CONFIG_EXECUTION_H

#include "ecmcCmdParser.h"
#include <string>

// Trusted, serialized startup use only. Never expose through a network API.
// The caller owns configuration lifecycle and must exclude runtime execution.
struct ecmcConfigResult {
  int status;
  std::string response;
};

inline ecmcConfigResult ecmcExecuteConfigCommand(const std::string& command) {
  if (command.empty() || command.size() >= ECMC_CMD_MAX_SINGLE_CMD_LENGTH - 1 ||
      command.find_first_of("\r\n") != std::string::npos ||
      command.find('\0') != std::string::npos ||
      command.find(';') != std::string::npos)
    return {1, "Error: expected one configuration command"};
  ecmcOutputBufferType output{};
  output.bufferSize = sizeof(output.buffer);
  int status = motorHandleOneArg(command.c_str(), &output);
  std::string response(output.buffer);
  if (!status && (response.empty() || response.compare(0, 5, "Error") == 0))
    status = 1;
  return {status, response};
}

#endif
