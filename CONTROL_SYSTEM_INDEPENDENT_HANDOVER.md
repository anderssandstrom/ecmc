# Control-system-independent ECMC — handover

Branch: control-system-independent. Base: v11.2.5_RC2. Do not merge into release branches without approval.

## Current state
- Native CMake runtime shares production core, without EPICS/asyn/motor dependencies.
- Optional open62541 OPC UA frontend, non-RT, automatic scalar/array discovery, typed access and command callbacks.
- Native TCP tests cover PLC vectors, virtual motion, stop/reset/limits, data storage; memory-map byte/direction test added.
- Preserve existing PI exclusion and EPICS RT callbacks; avoid cyclic copies, allocations or new RT locks.
- Latest known memory-map test commit: 096a4ea49f4d5b0e7890a00298c028b05a0e3832. Verify current CI, not assumed passing.
- PLC clearExpr lifetime fix exists on native branch; separate RC2 backport requires approval.

## Next
- Check CI and synchronize remaining relevant RC2 changes.
- Qualify real EtherCAT, plugins, lifecycle, RT timing and EPICS regression.
- Verify registry mappings and command permissions; investigate DS index bounds and startup discovery before RT.
- Reuse shared SIMSLIT/HWSLIT functional tests via transport adapters in ecmccfg.
- Generic configuration interpreter belongs in ecmccfg, independent of OPC UA and EPICS; see companion handover.

Update this file after meaningful changes, including actual CI status and next tasks. Keep it short.
