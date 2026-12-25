# Control-system independence

Baseline: v11.2.5_RC2. Preserve the native EPICS build and its RT callbacks.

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

## Next steps

1. Inventory concrete asyn references and transitive EPICS includes, including globals, EtherCAT, motion, PLC and plugins.
2. Establish existing test and hardware timing baselines before runtime changes.
3. Extract startup-only type/registration boundaries first; prefer compile-time selection and retain existing EPICS code path.
4. Evaluate standalone platform primitives and native data backend separately. Do not change RT locking without dedicated equivalence tests.

This is an initial audit, not a completed dependency inventory or performance qualification.
