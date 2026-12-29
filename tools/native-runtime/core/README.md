# Production native core

This Linux target compiles and links the existing EtherCAT, motion, PLC/ExprTk,
sequencer, PVT, plugin, command parser and cyclic-loop production sources. It
uses the real EtherLab and Ruckig libraries. It excludes the EPICS entry point,
motor-record adapters and asyn-only adapters, rather than substituting test
implementations for production algorithms. Linux linking rejects unresolved
symbols, and the verification script rejects EPICS/asyn/motor dependencies.

## Build and verify

```sh
git submodule update --init -- exprtkSupport
export ECMC_ETHERLAB_ROOT=/opt/etherlab
export ECMC_RUCKIG_ROOT=/path/to/ruckig
# Ruckig must have include/ and build/libruckig.so.
tools/native-runtime/check-linux.sh
```

Optional: `ECMC_NATIVE_BUILD_DIR`, `ECMC_EXPRTK_ROOT`, `ECMC_BUILD_JOBS`.
The GitHub Actions native job uses this same script. It also works inside a
Linux Podman container with the checkout mounted and those dependencies
installed; no container privileges or EtherCAT device access are needed for
the tests. A container smoke run uses the production low-priority fallback
when FIFO scheduling/memory locking are unavailable. This is not an RT timing
qualification.

The tests cover production initialization, parser-based virtual-axis and PLC
creation, ExprTk execution, diagnostics, PVT result reservations, owner
teardown/recreation, and a live hardware-free cyclic PLC with synchronous
parameter callbacks. Separate tests exercise trajectory, parameter storage,
arrays, aliases, command/raw writes and POSIX services.

## Host contract

Create a process-lifetime `ecmcNativePort`, call `ecmcInit(&port)`, and configure
through the existing `ecmcCmdParser`. Call `ecmcNotifyIocRunning()` during
configuration, before starting the cyclic loop, to announce host readiness.
`setAppMode(1)` uses the existing runtime, including its startup gates and
scheduling fallback. `setAppMode(0)` requests the normal configuration
transition; it is not a library-unload or worker-join operation.

Configuration/teardown and direct native reads/writes require the existing
runtime/port exclusion. Subscribers execute synchronously in the publishing
thread, including the cyclic thread; they must not block or retain borrowed
storage beyond its owner's lifetime. Native explicit publication is not asyn's
client-specific sample-rate scheduling.

`executeNative` invokes existing typed command callbacks. `writeNative` permits
exact-size raw native-representation writes only for writable non-command
items, enforces configured integer bounds, and publishes synchronously. It
never silently bypasses a command or converts an asyn scalar representation.

`getArrayAccess()` creates a configuration-time shared descriptor over borrowed
storage. Variable-length publication updates its extent without copying,
allocating, or destroying descriptors in RT. Configuration rebinding and owner
removal invalidate retained descriptors. Static error strings use opt-in
read-only rebinding and retain their original addresses, without a text buffer.

Native diagnostic readers in `ecmcNativeDiagnostics.h` read the same atomic
state updated by the production setters. Scalars are individually consistent;
`ecmcNativeReadTiming` reports concurrent updates rather than returning an
accepted mixed snapshot. Log reads are non-RT. PVT readback uses
`ecmcNativeVisitPVTResult`, retaining the existing reservation while a host
visitor reads the original result buffers. The visitor must not retain pointers
or call mutation APIs.

## Qualification still required

A successful build and hardware-free tests do **not** establish EPICS/native
behavioral or timing parity. Real EtherCAT startup, SDO/device behavior,
distributed-clock synchronization, drive/motion safety, plugins on hardware,
worst-case scheduling/latency and loaded EPICS callback timing need validation
on the deployment system. No library unload/reinitialize contract is provided;
the logger and runtime retain the existing process-lifetime worker model.
EPICS IOC-shell/record services and asyn-specific transport configuration remain
EPICS frontend features, not emulated native services. Native consumers use the
production APIs and the explicitly documented native read/write interfaces.

## Native script runner (initial version)

Run `ecmc-native examples/plc.ecmc` using the executable in the full-core build directory (supply the example path relative to your working directory). One parser command per line; blank lines and full-line `#` comments are ignored. `@start` and `@stop` request runtime mode transitions. EOF stops the runtime and exits. Parser commands while running are deliberately rejected in this first version. This example creates a PLC but does not yet configure its expression. Interactive mode, persistent running, includes and macros are future work.

## Optional OPC UA adapter (initial development)

Configure the full core with `-DECMC_ENABLE_OPCUA=ON` after running `git submodule update --init open62541`. The default is pinned upstream v1.4.11. Alternatively use `-DECMC_OPCUA_USE_SYSTEM=ON` with an installed open62541 1.4 package. The optional library exposes explicitly selected integer scalar parameters as read-only OPC UA data-source nodes. It does not start a network listener. The host owns the server and port lifetimes. Reads use the existing port lock for a bounded scalar copy; UA allocation occurs after unlock. No callbacks are registered on the RT thread. Floating point, automatic discovery, server lifecycle, security and integration tests remain pending. The optional build is not yet qualified.

Experimental localhost server: build with OPC UA enabled and run `ecmc-native examples/opcua.ecmc --opcua` (adjust paths). The script must end in runtime mode. The host thread serves read-only scalar nodes on 127.0.0.1:4840 until SIGINT/SIGTERM, then shuts down OPC UA before requesting ECMC configuration mode. No remote access or security qualification yet. Discovery occurs once with configuration frozen after startup.

## Independent YAML configuration (experimental)

Install `libyaml-cpp-dev` on Debian/Ubuntu before building the native runner. The YAML dependency is confined to the executable, not the shared core or EPICS build.

```sh
ecmc-native examples/virtual.yaml --check
ecmc-native examples/virtual.yaml
ecmc-native examples/virtual.yaml --opcua
```

Check mode creates/configures core objects without starting RT; it is not a hardware-free guarantee for future physical configurations. Standalone YAML mode runs until SIGINT/SIGTERM. Version 1 currently supports virtual axes with explicit trajectory settings only. Existing script mode remains supported. The example is relative to this README directory.
