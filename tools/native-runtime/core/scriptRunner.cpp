#include "ecmcNativePort.h"
#include "nativeYamlConfig.h"
#include "ecmcCom.h"
#include "ecmcCmdParser.h"
#include "ecmcConfigExecution.h"
#include "ecmcConfigInterpreter.h"
#include "ecmcMainThread.h"
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <string>
#ifdef ECMC_ENABLE_OPCUA
#include "opcUaServer.h"
#include <csignal>
static volatile std::sig_atomic_t stopRequested = 0;
static void stopHandler(int) { stopRequested = 1; }
#endif

static int run(const char *path, bool opcua, bool readOnly) {
  const std::string filename(path);
  const bool yaml = filename.size() >= 5 && filename.substr(filename.size()-5) == ".yaml";
  ecmcNativeConfig::System system;
  if (yaml) {
    try { system = ecmcNativeConfig::loadYaml(path); }
    catch (const std::exception &error) { std::cerr << path << ": " << error.what() << '\n'; return 1; }
  }
  std::ifstream input(path);
  if (!input) { std::cerr << "Cannot open " << path << '\n'; return 1; }
  // Existing runtime workers and their port have process lifetime.
  auto *port = new ecmcNativePort;
  if (ecmcInit(port)) return 1;
  ecmcConfigInterpreter interpreter;
  bool running = false;
  std::string line;
  unsigned number = 0;
  int result = 0;
  if (yaml) {
    const auto error = ecmcNativeConfig::configure(system);
    if (!error.empty()) { std::cerr << error << '\n'; return 1; }
    ecmcNotifyIocRunning();
    result = setAppMode(1);
    running = result == 0;
  }
  while (!yaml && std::getline(input, line)) {
    ++number;
    const auto first = line.find_first_not_of(" \t\r");
    if (first == std::string::npos || line[first] == '#') continue;
    line = line.substr(first, line.find_last_not_of(" \t\r") - first + 1);
    if (line == "@start") {
      if (running) { result = 1; }
      else {
        ecmcNotifyIocRunning();
        result = setAppMode(1);
        running = result == 0;
      }
    } else if (line == "@stop") {
      if (!running) result = 1;
      else { result = setAppMode(0); if (!result) running = false; }
    } else if (running || line[0] == '@') {
      // First increment deliberately excludes live parser commands.
      result = 1;
    } else {
      if (line.compare(0, 8, "epicsEnv") == 0 ||
          line.compare(0, 10, "ecmcConfig") == 0 ||
          line.rfind("ecmcEpicsEnvSetCalc", 0) == 0 ||
          line.compare(0, 6, "ecmcIf") == 0 ||
          line.compare(0, 9, "ecmcEndIf") == 0 ||
          line.compare(0, 18, "ecmcLogBufferWrite") == 0 ||
          line.compare(0, 8, "ecmcExit") == 0 ||
          line.compare(0, 2, "${") == 0 ||
          line.compare(0, 2, "$(") == 0) {
        const auto execution = interpreter.statement(line);
        result = execution.status;
        if (!execution.response.empty()) std::cout << execution.response << '\n';
      } else if (line.find(';') == std::string::npos) {
        const auto execution = ecmcExecuteConfigCommand(line);
        result = execution.status;
        std::cout << execution.response << '\n';
      } else {
        // Preserve the existing restricted legacy batch path.
        ecmcOutputBufferType output{};
        output.bufferSize = sizeof(output.buffer);
        result = ecmcCmdParser(line.c_str(), line.size(), &output);
        std::cout << output.buffer << '\n';
        if (std::string(output.buffer).find("Error") == 0) result = 1;
      }
    }
    if (result) {
      std::cerr << path << ':' << number << ": command failed (" << result << "): " << line << '\n';
      break;
    }
  }
  if (input.bad()) result = 1;
#ifdef ECMC_ENABLE_OPCUA
  if (!result && opcua) {
    if (!running) {
      std::cerr << "OPC UA mode requires @start and no final @stop\n";
      result = 1;
    } else {
      result = ecmcOpcUaServe(*port, stopRequested, readOnly);
    }
  }
#endif
  if (running && setAppMode(0)) result = 1;
  return result ? 1 : 0;
}
int main(int argc, char **argv) {
  const bool readOnly = argc == 3 && std::string(argv[2]) == "--opcua-read-only";
  const bool opcua = readOnly || (argc == 3 && std::string(argv[2]) == "--opcua");
  if (argc != 2 && !opcua) { std::cerr << "Usage: ecmc-native <script|system.yaml> [--opcua|--opcua-read-only]\n"; return 2; }
#ifdef ECMC_ENABLE_OPCUA
  if (opcua) {
    std::signal(SIGINT, stopHandler);
    std::signal(SIGTERM, stopHandler);
  }
#else
  if (opcua) { std::cerr << "OPC UA not enabled at build time\n"; return 2; }
#endif
  const int result = run(argv[1], opcua, readOnly);
  std::cout.flush();
  std::cerr.flush();
  std::fflush(nullptr);
  std::_Exit(result);
}
