#!/usr/bin/env python3
"""Run against a dedicated simulation IOC with the PLC vector fixture."""
import argparse
import queue
import time

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--prefix", required=True)
    parser.add_argument("--timeout", type=float, default=5)
    args = parser.parse_args()
    import epics
    pvs = {}
    def pv(suffix):
        if suffix not in pvs:
            obj = epics.PV(args.prefix + suffix, auto_monitor=True)
            pvs[suffix] = obj
            if not obj.wait_for_connection(timeout=args.timeout):
                raise RuntimeError("Cannot connect: " + suffix)
        return pvs[suffix]
    def get(suffix):
        value = pv(suffix).get(use_monitor=False, timeout=args.timeout)
        if value is None:
            raise RuntimeError("Read failed: " + suffix)
        return value
    def require(condition, message):
        if not condition:
            raise AssertionError(message)
    root = "PLCVectorTest:"
    try:
        require(get("MCU-Cfg-Sim-Mode") == 1, "Not a simulation IOC")
        require(get(root + "Schema") == 1, "Wrong fixture schema")
        source = pv(root + "Input")
        require(source.write_access, "Input is not writable")
        original = get(root + "Input")
        monitors = {}
        for name in ("Echo", "SharedEcho", "Static", "Global"):
            events = queue.Queue()
            monitors[name] = events
            pv(root + name).add_callback(lambda value=None, q=events, **kw: q.put(value))
        def matches(value, expected):
            if isinstance(expected, tuple):
                return value is not None and tuple(value) == expected
            return value == expected
        try:
            for value in (17.25, -9.5, 42.125):
                if value == original:
                    value += 0.5
                for events in monitors.values():
                    while True:
                        try:
                            events.get_nowait()
                        except queue.Empty:
                            break
                require(source.put(value, wait=True, timeout=args.timeout) == 1,
                        "Scalar write failed")
                expected = {"Echo": value, "SharedEcho": value + 1,
                            "Static": (1, value, 3), "Global": (4, value + 1, 6)}
                for name, target in expected.items():
                    deadline = time.monotonic() + args.timeout
                    while True:
                        remaining = deadline - time.monotonic()
                        require(remaining > 0, "No matching monitor: " + name)
                        try:
                            observed = monitors[name].get(timeout=remaining)
                        except queue.Empty:
                            raise AssertionError("No matching monitor: " + name)
                        if matches(observed, target):
                            break
                    require(matches(get(root + name), target), "Readback mismatch: " + name)
                print("PASS scalar, static array, shared global array and CA monitors:", value)
            # The PLC owns element 1; array writes must reach the other
            # elements without breaking the continuously updated element.
            for name, payload, expected, restore in (
                ("Static", (11, 99, -13), (11, value, -13), (1, value, 3)),
                ("Global", (-21, 99, 23), (-21, value + 1, 23), (4, value + 1, 6)),
            ):
                output = pv(root + name + "Write")
                require(output.write_access, name + " array not writable")
                try:
                    require(output.put(list(payload), wait=True, timeout=args.timeout) == 1,
                            name + " array write failed")
                    deadline = time.monotonic() + args.timeout
                    while not matches(get(root + name), expected):
                        require(time.monotonic() < deadline, name + " array write readback mismatch")
                        time.sleep(.05)
                    print("PASS direct array write:", name)
                finally:
                    require(output.put(list(restore), wait=True, timeout=args.timeout) == 1,
                            name + " array restore failed")
        finally:
            require(source.put(original, wait=True, timeout=args.timeout) == 1,
                    "Could not restore input")
    finally:
        for obj in pvs.values():
            obj.clear_callbacks()
            obj.disconnect()

if __name__ == "__main__":
    main()
