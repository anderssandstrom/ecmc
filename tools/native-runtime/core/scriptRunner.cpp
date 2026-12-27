#include "ecmcNativePort.h"
#include "ecmcCom.h"
#include "ecmcCmdParser.h"
#include "ecmcMainThread.h"
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <string>

static int run(const char *path) {
  std::ifstream input(path);
  if (!input) { std::cerr << "Cannot open " << path << '\n'; return 1; }
  // Existing runtime workers and their port have process lifetime.
  auto *port = new ecmcNativePort;
  if (ecmcInit(port)) return 1;
  bool running = false;
  std::string line;
  unsigned number = 0;
  int result = 0;
  while (std::getline(input, line)) {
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
      ecmcOutputBufferType output{};
      output.bufferSize = sizeof(output.buffer);
      result = ecmcCmdParser(line.c_str(), line.size(), &output);
      std::cout << output.buffer << '\n';
      if (std::string(output.buffer).find("Error") == 0) result = 1;
    }
    if (result) {
      std::cerr << path << ':' << number << ": command failed (" << result << ")\n";
      break;
    }
  }
  if (input.bad()) result = 1;
  if (running && setAppMode(0)) result = 1;
  return result ? 1 : 0;
}
int main(int argc, char **argv) {
  if (argc != 2) { std::cerr << "Usage: ecmc-native <script>\n"; return 2; }
  const int result = run(argv[1]);
  std::cout.flush();
  std::cerr.flush();
  std::fflush(nullptr);
  std::_Exit(result);
}
