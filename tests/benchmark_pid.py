#!/usr/bin/env python3
"""Offline PID CPU cost; not a full closed-loop IOC latency measurement."""
import argparse
import json
import os
from pathlib import Path
import statistics
import subprocess
import tempfile
import tarfile
import io

root = Path(__file__).resolve().parents[1]
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("--baseline", default="v11.2.4")
parser.add_argument("--candidate", default="HEAD")
parser.add_argument("--runs", type=int, default=7)
args = parser.parse_args()
if args.runs < 3:
    parser.error("at least three runs required")

with tempfile.TemporaryDirectory() as directory:
    work = Path(directory)
    binaries = {}
    revisions = {}
    for name, revision in (("baseline", args.baseline), ("candidate", args.candidate)):
        sha = subprocess.check_output(["git", "rev-parse", revision], cwd=root, text=True).strip()
        revisions[name] = sha
        tree = work / name
        tree.mkdir()
        archive = subprocess.check_output(["git", "archive", sha], cwd=root)
        with tarfile.open(fileobj=io.BytesIO(archive)) as tar:
            tar.extractall(tree, filter="data")
        sup = tree / "devEcmcSup"
        exe = work / (name + "-pid")
        cmd = [os.environ.get("CXX", "c++"), "-std=c++17", "-O2", "-UNDEBUG"]
        if name == "candidate":
            cmd.append("-DBENCH_NOTCH")
        cmd += ["-I" + str(tree / "tools/plc-test/offline")]
        cmd += ["-I" + str(sup / p) for p in ("motion", "main", "misc", "com", "ethercat", "sequence")]
        cmd += [str(root / "tests/controller-notch/pid_benchmark.cpp")]
        cmd += [str(sup / p) for p in ("main/ecmcError.cpp", "motion/ecmcAxisData.cpp", "motion/ecmcPIDController.cpp")]
        subprocess.run(cmd + ["-o", str(exe)], check=True)
        binaries[name] = exe
    result = {"revisions": revisions, "scope": "offline P controller CPU cost, ns per control call"}
    cases = [("baseline", "baseline", 0), ("bypass", "candidate", 0), ("active", "candidate", 1)]
    for rate in (1000, 2000):
        samples = {case[0]: [] for case in cases}
        checksums = {}
        for run in range(args.runs):
            for name, binary, enabled in (cases if run % 2 == 0 else reversed(cases)):
                output = subprocess.check_output([str(binaries[binary]), str(rate), str(enabled)], text=True)
                ns, checksum = map(float, output.strip().splitlines()[-1].split())
                samples[name].append(ns)
                if name in checksums and checksums[name] != checksum:
                    raise RuntimeError("Non-reproducible PID output")
                checksums[name] = checksum
        if checksums["baseline"] != checksums["bypass"]:
            raise RuntimeError("Disabled notch changed PID output checksum")
        result[str(rate)] = {"median_ns": {k: statistics.median(v) for k, v in samples.items()},
                             "runs_ns": samples, "checksums": checksums}
    print(json.dumps(result, indent=2))
