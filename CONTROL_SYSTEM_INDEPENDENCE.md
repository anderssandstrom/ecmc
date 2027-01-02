# Control-system independence

Updated 2027-01-02. Development branch: `control-system-independent` in ECMC and ecmccfg. Baseline: v11.2.5_RC2 (merged history). See [current handover](CONTROL_SYSTEM_INDEPENDENT_HANDOVER.md) for verified commits, qualification limits and next tasks.

## Architecture and compatibility

- One common ECMC motion, EtherCAT, PLC, sequencer, PVT, plugin and parser implementation. The production native build is independent of EPICS/asyn/motor; OPC UA is an optional native control-system adapter, not a separate motion core.
- The EPICS build retains existing IOCSH startup, record/asyn integration, RT callbacks and compatibility. Compile-time platform and parameter-store selection avoids introducing mandatory native queues, copies, locks or dispatch in the EPICS RT path.
- Native/OPC UA system configuration is typed YAML interpreted in C++, with inline and existing axis YAML support, multiple encoders, reusable hardware profiles, named devices and declarative PDO/SDO/startup definitions. It does not require IOCSH or Python for production startup. Internally it reuses existing core configuration operations.
- ecmccfg remains the hardware/axis configuration source of truth. Existing EPICS scripts, Python/Jinja engineering renderer and ECB workflows remain supported. The engineering-only converter derives catalogs from existing scripts, rejecting unsupported constructs rather than guessing. The shared hardware-profile resolver is checked byte-for-byte in CI.
- The native offline planner supports generic PDO datatypes, multi-channel motor-SDO guards, typed DC timing, watchdogs, reset opt-in, startup delays, endpoint timing and U32 sum checks. New generated catalogs are offline-only. No terminal-specific C++ branches. Full native/EPICS functionality and hardware support are objectives, not yet proven parity.

## Verification and release gates

The full EPICS/native/OPC UA builds at `7f24c3a` passed. Hardware-free tests at that revision passed 107/108; standalone PLC library compilation exceeded its 120-second timeout. ecmccfg `394c21d` passed all three workflows. The next revision adds actual ecmccfg catalog integration to native and OPC UA full-build CI; results pending.

Before lifting physical startup guards: complete conversion audit and unsupported features; implement generic motor/axis channel binding and verification; compare actual startup sequences and hardware behavior with EPICS; exercise shared integration tests (including real motion and EtherCAT timing); measure RT latency/jitter and confirm EPICS regression parity on representative systems. Offline plans are not hardware qualification.

## Historical dependency audit

The original dependency audit below is retained for context, not a current task list.

## Initial verified dependency audit

- `devEcmcSup/com/ecmcDataItem.h`: existing generic base class and non-asyn subscriber callbacks; reuse rather than introduce a second registry.
- `devEcmcSup/com/ecmcAsynDataItem.h`: derived class with asyn types, scalar/array refresh, RT refresh and alarm/write interfaces.
- `devEcmcSup/main/ecmcMainThread.cpp`: direct asyn port locking, refresh scheduling, EPICS mutex and thread creation. Preserve lock ownership, ordering, startup/shutdown and error semantics.
- `devEcmcSup/Makefile`: links motor, asyn and EPICS IOC libraries; separate build target eventually required.
- Existing tests include test_asyn_refresh_equivalence.py, test_asyn_rt_refresh_gate.py, test_asyn_subscriber_dispatch.py, test_asyn_refresh_balance.py and test_asyn_startup_linkage.py. Their coverage and baseline results remain to be verified.

## Requirements

- No mandatory additional RT copies, queues, allocations, locks, virtual dispatch or thread switches in the EPICS path.
- Preserve RT scalar and array callbacks, scheduling, timestamps, alarms, write semantics and existing configuration/plugin compatibility.
- Preserve existing EPICS build and use the same motion algorithms for all backends.
- Native backend must eventually build without EPICS headers or libraries.


## Production native implementation and verification

The native target now includes the production diagnostic publisher with a
compile-time native host binding. Its existing RT setters and backing atomics
are shared with EPICS. Native host reads, process-lifetime logging, zero-copy
PVT result visits, exact-storage writes and variable array views are available.
Owner teardown removes native registry entries and aliases; async SDO
constructor failure removes partially registered items. PLC expression edits
explicitly rebind their configuration-time storage, including empty expressions.
Controller error text borrows the existing static strings without a native copy.

`tools/native-runtime/check-linux.sh` is the common Podman/local/CI build,
link-dependency and CTest entry point. The full core is no longer merely a
compiler dependency audit. See `tools/native-runtime/core/README.md` for the
host contract and qualification limits. Hardware-free success must not be
reported as EPICS/native parity or hardware/RT qualification.
