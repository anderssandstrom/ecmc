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
