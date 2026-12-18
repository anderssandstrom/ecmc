#!/usr/bin/env python3
"""Build and run the production PID notch without an IOC."""
from pathlib import Path
import os
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
SUP = ROOT / "devEcmcSup"
OFFLINE = ROOT / "tools/plc-test/offline"
with tempfile.TemporaryDirectory(prefix="ecmc-notch-") as directory:
    executable = Path(directory) / "notchTests"
    command = [os.environ.get("CXX", "c++"), "-std=c++17", "-O2", "-g0",
               "-Wall", "-Wextra", "-UNDEBUG"]
    command += ["-I" + str(OFFLINE)]
    command += ["-I" + str(SUP / name)
                for name in ("motion", "main", "misc", "com", "ethercat", "sequence")]
    command += [str(ROOT / "tests/controller-notch/notch_checks.cpp")]
    command += [str(SUP / name) for name in (
        "main/ecmcError.cpp", "motion/ecmcAxisData.cpp",
        "motion/ecmcPIDController.cpp")]
    subprocess.run([*command, "-o", str(executable)], check=True)
    subprocess.run([str(executable)], check=True)
