#!/usr/bin/env python3
"""Verify the backend declaration boundary without EPICS or asyn."""
import os
from pathlib import Path
import shlex
import subprocess
import tempfile

header_dir = Path(__file__).resolve().parents[1] / "devEcmcSup" / "com"
source = r'''
#include "ecmcBackend.h"
#include "ecmcBackend.h"
#include <type_traits>

class ecmcAsynDataItem {};
class ecmcAsynPortDriver {};

static_assert(std::is_same<ecmcBackendDataItem, ecmcAsynDataItem>::value);
static_assert(std::is_same<ecmcBackendPort, ecmcAsynPortDriver>::value);

void useItem(ecmcAsynDataItem *) {}
void usePort(ecmcAsynPortDriver *) {}

int main() {
    ecmcBackendDataItem item;
    ecmcBackendPort port;
    useItem(&item);
    usePort(&port);
}
'''
with tempfile.TemporaryDirectory() as tmp:
    path = Path(tmp) / "backend.cpp"
    path.write_text(source)
    subprocess.run(
        shlex.split(os.environ.get("CXX", "g++")) +
        ["-std=c++17", "-Wall", "-Wextra", "-Werror",
         "-I", str(header_dir), "-fsyntax-only", str(path)],
        check=True,
    )
print("Backend declaration and type identity: PASS")
