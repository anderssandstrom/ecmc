# Full native core build (development target)

This target deliberately compiles the existing production sources, including the
RT main loop, command parser, axis state machines, EtherCAT, PLC and plugins.
It excludes the motor-record directory and four explicitly asyn-specific
translation units. Mixed EPICS/core files remain visible as build blockers.
No test stubs or EPICS libraries are included.

```sh
cmake -S tools/native-runtime/core -B build/native-core \
  -DECMC_ETHERLAB_ROOT=/opt/etherlab \
  -DECMC_RUCKIG_ROOT=/path/to/ruckig \
  -DECMC_EXPRTK_ROOT=/path/to/exprtk
cmake --build build/native-core -- -k -j4
```

This is intentionally not yet a passing build. Resolve compiler and linker
failures at shared backend/platform boundaries; do not remove core functionality
to make it pass. Linux linking rejects unresolved symbols. Keep the existing
EPICS build and its regression tests unchanged. The smaller native smoke tests
remain independent of this development target.
