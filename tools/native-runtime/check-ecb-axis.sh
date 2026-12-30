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
# Render the unchanged physical-axis example through both production templates.
# This is a rendering parity gate, not physical hardware qualification.
physical="$cfg/examples/test/ecmccomp/cfg/axis_el7041_no_plc.yaml"
for variant in axis axis_native; do
  "$ecb" --yaml "$physical" --schemafile "$cfg/scripts/jinja2/ecbSchema.json" \
    --schema axis --template "$templates/$variant.jinja2" \
    --templatedir "$templates" --output "$tmp/$variant.physical.cmd"
  test -s "$tmp/$variant.physical.cmd"
  # Compare direct core commands in order; EPICS metadata and conditional
  # prefix expansion are deliberately outside this initial rendering check.
  grep -E '^[[:space:]]*ecmcConfigOrDie[[:space:]]+"Cfg\.' "$tmp/$variant.physical.cmd" |
    sed -E 's/^[[:space:]]+//' > "$tmp/$variant.core"
  test -s "$tmp/$variant.core"
done
diff -u "$tmp/axis.core" "$tmp/axis_native.core"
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
