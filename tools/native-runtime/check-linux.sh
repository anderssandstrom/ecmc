#!/usr/bin/env bash
# Shared host/Podman/CI verification; requires real EtherLab and Ruckig builds.
set -euo pipefail
: "${ECMC_ETHERLAB_ROOT:?Set EtherLab installation prefix}"
: "${ECMC_RUCKIG_ROOT:?Set Ruckig source root with build/libruckig.so}"
repo=$(cd "$(dirname "$0")/../.." && pwd)
build=${ECMC_NATIVE_BUILD_DIR:-"$repo/build/native-core"}
cmake -S "$repo/tools/native-runtime/core" -B "$build" \
  -DCMAKE_BUILD_TYPE=Release \
  -DECMC_ENABLE_OPCUA="${ECMC_ENABLE_OPCUA:-OFF}" \
  -DECMC_EXPRTK_ROOT="${ECMC_EXPRTK_ROOT:-$repo/exprtkSupport}" \
  -DECMC_ETHERLAB_ROOT="$ECMC_ETHERLAB_ROOT" \
  -DECMC_RUCKIG_ROOT="$ECMC_RUCKIG_ROOT"
cmake --build "$build" --parallel "${ECMC_BUILD_JOBS:-2}"
ldd -r "$build/libecmc-native-core.so" 2>&1 | tee "$build/native-dependencies.log"
if grep -E 'not found|undefined symbol|lib(Com|ca|asyn|motor|dbCore|dbRecStd|pvAccess|pvData)\.so' "$build/native-dependencies.log"; then
  exit 1
fi
ctest --test-dir "$build" --output-on-failure
