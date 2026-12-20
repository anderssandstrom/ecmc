#!/usr/bin/env python3
"""Exercise production PVT interpolation and profile validation without an IOC."""
from pathlib import Path
import os
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
SUP = ROOT / "devEcmcSup"
with tempfile.TemporaryDirectory(prefix="ecmc-pvt-interpolation-") as directory:
    executable = Path(directory) / "interpolationTests"
    command = [os.environ.get("CXX", "c++"), "-std=c++17", "-O2", "-g0",
               "-Wall", "-Wextra", "-UNDEBUG", "-fsanitize=address,undefined"]
    command += ["-I" + str(ROOT / "tools/plc-test/offline")]
    command += ["-I" + str(SUP / name)
                for name in ("motion", "main", "misc", "com", "ethercat")]
    command += [str(ROOT / "tests/pvt-interpolation/interpolation_checks.cpp"),
                str(SUP / "motion/ecmcAxisPVTSequence.cpp")]
    subprocess.run([*command, "-o", str(executable)], check=True)
    subprocess.run([str(executable)], check=True)
