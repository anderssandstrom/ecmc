#!/usr/bin/env bash
set -euo pipefail
runner=$1
config=$2
log=$(mktemp)
pid=
cleanup() {
  if [[ -n "$pid" ]]; then kill -KILL "$pid" 2>/dev/null || true; wait "$pid" 2>/dev/null || true; fi
  cat "$log"
  rm -f "$log"
}
trap cleanup EXIT
for signal in TERM INT; do
  "$runner" "$config" >"$log" 2>&1 &
  pid=$!
  # Allow the production startup stability gate to complete.
  sleep 4
  kill -0 "$pid"
  kill -s "$signal" "$pid"
  for ((i=0;i<100;i++)); do
    if ! kill -0 "$pid" 2>/dev/null; then break; fi
    sleep 0.1
  done
  if kill -0 "$pid" 2>/dev/null; then echo "Shutdown timed out"; exit 1; fi
  wait "$pid"
  pid=
done
