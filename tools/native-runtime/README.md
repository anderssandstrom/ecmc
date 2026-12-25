# Native runtime prototype

Hybrid development: retain production ECMC algorithms and the existing EPICS runtime.
This first executable links the actual trapezoidal trajectory, axis data and error
implementations without EPICS libraries. It uses native synchronous logging and opaque parameter pointers, without offline test headers or support code. The logger is not suitable for real-time scheduling.
It runs logical 1 ms samples as fast as possible; no real-time scheduling, full axis,
hardware, or Tango support is claimed.

Build and test:
```sh
cmake -S tools/native-runtime -B build/native
cmake --build build/native
ctest --test-dir build/native --output-on-failure
./build/native/ecmc-native
```

Next: replace test support with native platform services, remove unused header
dependencies, introduce a native axis runtime and simulated feedback, then add
cyclic scheduling and native I/O. Keep the EPICS build and callback path unchanged.
