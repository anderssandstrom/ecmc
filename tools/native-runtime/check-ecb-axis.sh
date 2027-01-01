#!/usr/bin/env bash
# Integration test only: render with actual standalone ECB, execute unchanged.
set -euo pipefail
: "${1:?native runner path}"
: "${2:?standalone ECB path}"
: "${3:?ecmccfg checkout}"
runner=$(realpath "$1")
ecb=$(realpath "$2")
cfg=$(realpath "$3")
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
templates="$cfg/scripts/jinja2/templates"
# Offline DS402 planning with the canonical CSP profile and mapped PDOs.
# Synthetic catalog with only the signals needed by this test.
servo="$tmp/servo.yaml"
cat > "$tmp/servo-pdos.yaml" <<'EOF'
version: 1
type: EL7211-9014_CSP_ALL
vendor: 2
product: 1
requiresSdoSettings: true
syncManagers:
  - id: 2
    direction: output
    entries:
      - {name: driveControl01, pdo: 0x1600, index: 0x7000, subindex: 1, type: U16}
      - {name: positionSetpoint01, pdo: 0x1601, index: 0x7000, subindex: 2, type: S32}
  - id: 3
    direction: input
    entries:
      - {name: driveStatus01, pdo: 0x1a00, index: 0x6000, subindex: 1, type: U16}
      - {name: positionActual01, pdo: 0x1a01, index: 0x6000, subindex: 2, type: U32}
      - {name: inputs, pdo: 0x1a02, index: 0x6000, subindex: 3, type: U16}
EOF
cat > "$servo" <<'EOF'
version: 1
ethercat:
  masters:
    - id: 0
      slaves: [{name: servo, type: EL7211-9014_CSP_ALL}]
axes:
  - device: servo
    axis: {id: 1, type: joint, mode: CSP}
    epics: {name: test}
    drive: {type: 1, numerator: 1}
    encoder: {numerator: 1, useAsCSPDrvEnc: true}
    controller: {Kp: 0, Ki: 0, Kd: 0}
    trajectory: {axis: {velocity: 10, acceleration: 20, deceleration: 20}}
    input:
      limit:
        forward: ec0.s0.inputs.15
        backward: ec0.s0.inputs.7
EOF
plan_servo() {
  "$runner" "$1" --plan-axis-parameters "$tmp/servo-pdos.yaml" "$cfg/scripts"
}
plan_servo "$servo" > "$tmp/csp.plan"
while IFS= read -r expected; do
  grep -Fx "$expected" "$tmp/csp.plan"
done <<'EOF'
Cfg.CreateAxis(1,1,1,0)
Cfg.LinkEcEntryToObject(ec0.s0.driveControl01,ax1.drv.control)
Cfg.LinkEcEntryToObject(ec0.s0.driveStatus01,ax1.drv.status)
Cfg.LinkEcEntryToObject(ec0.s0.positionSetpoint01,ax1.drv.position)
Cfg.LinkEcEntryToObject(ec0.s0.positionActual01,ax1.enc.actpos)
Cfg.LinkEcEntryToObject(ec0.s0.inputs.15,ax1.mon.highlim)
Cfg.LinkEcEntryToObject(ec0.s0.inputs.7,ax1.mon.lowlim)
Cfg.SetAxisDrvScaleDenom(1,1048576)
Cfg.SetAxisEncScaleDenom(1,1048576)
Cfg.SetAxisEncBits(1,32)
Cfg.SetAxisEncAbsBits(1,32)
Cfg.SelectAxisEncCSPDrv(1,1)
EOF
if grep -E 'drv\.(velocity|reducetorque)|SetAxisDrvReduceTorqueEnable' "$tmp/csp.plan"; then
  exit 1
fi
for change in 's/mode: CSP/mode: CSV/' 's/type: 1,/type: 0,/' '/forward:/d' \
              's/type: 1,/type: 1, setpoint: ec0.s0.positionActual01,/'; do
  sed "$change" "$servo" > "$tmp/invalid-csp.yaml"
  if plan_servo "$tmp/invalid-csp.yaml" > "$tmp/rejected.plan"; then
    echo "Unexpected CSP acceptance for $change" >&2
    exit 1
  fi
  test ! -s "$tmp/rejected.plan"
done
# The native loader reads these original encoder files directly. Only the
# surrounding test topology and base axis are synthetic.
examples="$cfg/examples/test/multi_encoder/psi/cfg"
cat > "$tmp/multi.yaml" <<EOF
version: 1
ethercat:
  masters:
    - id: 0
      slaves: [{name: drive, type: EL7041}]
axes:
  - axis: {id: 1, type: joint}
    epics: {name: test}
    device: drive
    macros: {DRV_ID: 0}
    drive: {numerator: 3600}
    encoder: {numerator: 360}
    controller: {Kp: 10, Ki: 0.2, Kd: 0}
    trajectory:
      axis: {velocity: 500, acceleration: 2000, deceleration: 2000}
    encoders:
      - file: "$examples/enc3.yaml"
      - file: "$examples/enc4.yaml"
EOF
"$runner" "$tmp/multi.yaml" --plan-axis-parameters \
  "$cfg/hardware/native/beckhoff/EL7041.yaml" "$cfg/scripts" > "$tmp/multi.plan"
# The original script also adds a legacy .enc file. Here the two YAML
# documents follow the base encoder directly, so their indices are 2 and 3.
awk '
  /^Cfg\.AddAxisEnc\(/ { added++ }
  /^Cfg\.SelectAxisEncConfig\(/ { selected=$0 }
  /^Cfg\.SetAxisEncSourceType\(/ { sources++ }
  added && /^Cfg\.(SelectAxisEnc(Config|Primary)|SetAxisEnc(ScaleNum|RefToOtherEncAtStartup|EnableRefAtHome|MaxDiffToPrimEnc)|SetAxisHome(Position|SeqId))\(/ { print }
  END { if (added != 2 || sources != 1 || selected != "Cfg.SelectAxisEncConfig(1,1)") exit 1 }
' "$tmp/multi.plan" > "$tmp/multi.actual"
diff -u - "$tmp/multi.actual" <<'EOF'
Cfg.SelectAxisEncConfig(1,2)
Cfg.SetAxisEncScaleNum(1,361)
Cfg.SetAxisEncEnableRefAtHome(1,0)
Cfg.SetAxisEncRefToOtherEncAtStartup(1,1)
Cfg.SetAxisEncEnableRefAtHome(1,1)
Cfg.SetAxisEncMaxDiffToPrimEnc(1,0)
Cfg.SelectAxisEncPrimary(1,2)
Cfg.SelectAxisEncConfig(1,3)
Cfg.SetAxisEncScaleNum(1,362)
Cfg.SetAxisEncEnableRefAtHome(1,0)
Cfg.SetAxisEncRefToOtherEncAtStartup(1,-1)
Cfg.SetAxisEncEnableRefAtHome(1,1)
Cfg.SetAxisEncMaxDiffToPrimEnc(1,0)
Cfg.SelectAxisEncPrimary(1,3)
Cfg.SetAxisHomePosition(1,-30)
Cfg.SetAxisHomeSeqId(1,3)
Cfg.SelectAxisEncConfig(1,1)
EOF
# Render the unchanged physical example as a reference for the new C++ loader.
# EPICS uses conditional command prefixes, so raw command-line equality is
# not a valid semantic parity assertion.
physical="$cfg/examples/test/ecmccomp/cfg/axis_el7041_no_plc.yaml"
"$ecb" --yaml "$physical" --schemafile "$cfg/scripts/jinja2/ecbSchema.json" \
  --schema axis --template "$templates/axis_native.jinja2" \
  --templatedir "$templates" --output "$tmp/physical.cmd"
test -s "$tmp/physical.cmd"
for command in CreateAxis SetAxisDrvScaleDenom SetAxisEncScaleDenom SetAxisHomeSeqId; do
  grep -F "Cfg.$command(" "$tmp/physical.cmd"
done
cat > "$tmp/axis.yaml" <<'EOF'
axis:
  id: 1
  type: virtual
encoder:
  type: 1
  source: 1
  numerator: 1
  bits: 32
trajectory:
  axis:
    velocity: 0.1
    acceleration: 0.5
    deceleration: 0.5
input:
  limit:
    forward: ec0.s-1.ONE.0
    backward: ec0.s-1.ONE.0
EOF
"$ecb" --yaml "$tmp/axis.yaml" --schemafile "$cfg/scripts/jinja2/ecbSchema.json" \
  --schema axis --template "$templates/axis_native.jinja2" \
  --templatedir "$templates" --output "$tmp/axis.cmd"
test -s "$tmp/axis.cmd"
grep -F 'Cfg.CreateAxis(' "$tmp/axis.cmd"
{
  printf '%s\n' 'epicsEnvSet(ECMC_EC_SAMPLE_RATE,1000)'
  cat "$tmp/axis.cmd"
} > "$tmp/startup.cmd"
cat "$tmp/startup.cmd"
if [[ $# -ge 5 ]]; then
  timeout 60s "$4" "$5" "$tmp/startup.cmd"
else
  printf '\n%s\n' '@start' '@stop' >> "$tmp/startup.cmd"
  timeout 30s "$runner" "$tmp/startup.cmd"
fi
