#!/usr/bin/env python3
"""Build and run the standalone trajectory prototype."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory() as build:
    subprocess.run(["cmake", "-S", str(root / "tools/native-runtime"), "-B", build], check=True)
    subprocess.run(["cmake", "--build", build], check=True)
    subprocess.run(["ctest", "--test-dir", build, "--output-on-failure"], check=True)
