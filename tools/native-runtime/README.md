# Native runtime verification

The complete production library and shared local/CI verification entry point are
documented in [core/README.md](core/README.md). That build reuses the production
EtherCAT, motion, PLC, sequencer, PVT, plugins, parser and real-time loop.

This directory also contains small independent smoke tests:

```sh
cmake -S tools/native-runtime -B build/native
cmake --build build/native
ctest --test-dir build/native --output-on-failure
```

These cover the production trapezoidal trajectory, native parameter backend and
POSIX services. The trajectory executable's synchronous prototype logger is
used only by that small test; the full core links the production logger. The
full-core test suite includes these tests as well as production integration and
live cyclic-loop tests. Neither suite qualifies hardware or RT timing parity.

Native variable-length and static-rebinding parameters expose array descriptors
only, even when their current extent is one element. This prevents a cached
scalar descriptor from freezing subsequent length or address changes. Alarm
observers can register one synchronous callback per native parameter using
`setAlarmCallback`; callbacks run only when status or severity changes and must
obey the publishing thread's RT constraints. Registration/removal requires the
same cyclic exclusion as data callbacks. No queue or extra storage copy is added.

The production smoke test also exercises a simulated SDO registration collision,
checks rollback preserves the pre-existing parameter, and retries successfully.
Constructor allocation failures remove native diagnostic registrations before
freeing their backing storage.
