#!/usr/bin/env bash
# Hardware-free integration against the pinned ecmccfg catalog, not synthetic profiles.
set -euo pipefail
runner=$1
cfg=$2
logs=$3
catalog="$cfg/hardware/native/beckhoff"
mkdir -p "$logs"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT

expect_failure() {
    local mode=$1 diagnostic=$2 log=$3 status=0
    timeout 10s "$runner" "$tmp/system.yaml" "$mode" "$catalog" > "$log" 2> "$log.err" || status=$?
    if [[ $status != 1 || -s "$log" ]] || ! grep -F "$diagnostic" "$log.err"; then
        echo "Unexpected status $status: $mode ($diagnostic)" >&2
        cat "$log" "$log.err" >&2
        return 1
    fi
}

for profile in EL7062 EL7062_CSP; do
    if [[ $profile == EL7062 ]]; then
        mode=9
        channel2='Cfg.EcAddEntryDT(0,0x2,0x1b963052,1,2,0x1681,0x7110,0x6,S32,velocitySetpoint02)'
    else
        mode=8
        channel2='Cfg.EcAddEntryDT(0,0x2,0x1b963052,1,2,0x1686,0x7110,0x5,S32,positionSetpoint02)'
    fi
    for rate in 1000 2000; do
        period=$((1000000000 / rate))
        sync1=$((period - 62500))
        log="$logs/catalog-$profile-$rate.log"
        cat > "$tmp/system.yaml" <<EOF
version: 1
axes: []
ethercat:
  masters:
    - id: 0
      sampleRateHz: $rate
      slaves:
        - {name: drive, type: $profile, reset: true}
EOF
        "$runner" "$tmp/system.yaml" --plan-bus "$catalog" > "$log"
        grep -Fx "Cfg.SetSampleRate($rate)" "$log"
        grep -Fx 'Cfg.EcSlaveVerify(0,0,0x2,0x1b963052)' "$log"
        grep -Fx 'Cfg.EcWriteSdo(0,0x1011,0x1,1684107116,4)' "$log"
        for index in 0x7010 0x7110; do
            grep -Fx "Cfg.EcWriteSdo(0,$index,0x3,$mode,1)" "$log"
            grep -Fx "Cfg.EcAddSdo(0,$index,0x3,$mode,1)" "$log"
        done
        grep -Fx "Cfg.EcSlaveConfigDC(0,0x700,62500,0,$sync1,0)" "$log"
        grep -Fx 'Cfg.EcSetSlaveTimingSource(0,2,0)' "$log"
        grep -Fx 'Cfg.EcSetSlaveTimingOverride(0,2,-1,-45000,31250)' "$log"
        grep -Fx 'Cfg.EcSlaveConfigWatchDog(0,2498,2000)' "$log"
        for index in 0x1c32 0x1c33; do
            grep -Fx "Cfg.EcAddSdo(0,$index,0x2,$period,4)" "$log"
        done
        grep -Fx 'Cfg.EcAddSdo(0,0xf800,0x18,0,1)' "$log"
        grep -Fx 'Cfg.EcAddStartupSdoU32SumCheck(0,0x8011,0x34,0x8111,0x34,5000,6000)' "$log"
        grep -Fx "$channel2" "$log"
        test "$(grep -c '^Cfg.EcAddEntryDT(' "$log")" = 22
        grep -Fx 'Cfg.EcSetSlaveNeedSDOSettings(0,1,1)' "$log"
        if [[ $profile == EL7062 ]]; then
            grep -Fx 'Cfg.EcSetSlaveNeedSDOSettings(0,2,1)' "$log"
        else
            # Preserve the canonical CSP script's current channel-1-only guard.
            if grep -Fx 'Cfg.EcSetSlaveNeedSDOSettings(0,2,1)' "$log"; then exit 1; fi
        fi
        if grep -F 'Cfg.EcSetSlaveSDOSettingsDone(' "$log"; then exit 1; fi
    done

    # No explicit rate: verify the catalog-specific physical guard rather than
    # the explicit-sample-rate guard. This must fail BEFORE requesting hardware.
    cat > "$tmp/system.yaml" <<EOF
version: 1
axes: []
ethercat: {masters: [{id: 0, slaves: [{name: drive, type: $profile, reset: true}]}]}
EOF
    expect_failure --configure-bus "Hardware profile is offline-only: $profile" "$logs/catalog-$profile-physical"
    cat > "$tmp/system.yaml" <<EOF
version: 1
axes: []
ethercat: {masters: [{id: 0, slaves: [{name: drive, type: $profile}]}]}
EOF
    expect_failure --plan-bus 'Explicit reset opt-in required: drive' "$logs/catalog-$profile-reset"
done

# Parse the expanded directory and plan a mixed bus (50 PDO entries).
cat > "$tmp/system.yaml" <<'EOF'
version: 1
axes: []
ethercat:
  masters:
    - id: 0
      slaves:
        - {name: di, type: EL1008}
        - {name: latch, type: EL1252}
        - {name: dout, type: EL2004}
        - {name: rtd, type: EL3202, reset: true}
        - {name: resistor, type: EL3255, reset: true}
        - {name: aout, type: EL4132, reset: true}
        - {name: absolute, type: EL5042, reset: true}
        - {name: incremental, type: EL5102, reset: true}
EOF
log="$logs/catalog-mixed-io.log"
"$runner" "$tmp/system.yaml" --plan-bus "$catalog" > "$log"
test "$(grep -c '^Cfg.EcSlaveVerify(' "$log")" = 8
test "$(grep -c '^Cfg.EcAddEntryDT(' "$log")" = 50
test "$(grep -c ',U64,' "$log")" = 6
grep -Fx 'Cfg.EcApplyConfig(1)' "$log"
expect_failure --configure-bus 'Hardware profile is offline-only: EL1008' "$logs/catalog-mixed-physical"

# Existing servo example must still plan with the newer catalog.
"$runner" "$cfg/hardware/native/examples/EL7211-9014-CSP-system.yaml" --plan-bus "$catalog" > "$logs/catalog-el7211.log"
grep -Fx 'Cfg.EcApplyConfig(1)' "$logs/catalog-el7211.log"
echo "Shared hardware catalog integration passed"
