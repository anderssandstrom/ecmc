# PLC vector live IOC acceptance

Use a dedicated hardware-free ECMC simulation IOC (SIM=1, PLC_WRITE=1),
built with the plc_vectors branch. Do not load these fixtures in production.
The fixture has no axis or EtherCAT writes. Use two unused standalone PLC IDs
(the example uses 30 and 31). Before entering application mode, from this
directory or with absolute file paths, execute:

```
${SCRIPTEXEC} ${ecmccfg_DIR}loadPLCFile.cmd "FILE=./writer.plc,PLC_ID=30,SAMPLE_RATE_MS=10,START_AFTER_EPICS=1"
${SCRIPTEXEC} ${ecmccfg_DIR}loadPLCFile.cmd "FILE=./reader.plc,PLC_ID=31,SAMPLE_RATE_MS=10,START_AFTER_EPICS=1"
dbLoadRecords("./records.db", "P=${ECMC_PREFIX},PORT=${ECMC_ASYN_PORT},WRITER=30,READER=31")
```

Then finish normal simulation IOC startup. From another shell with PyEpics
and the appropriate Channel Access environment:

```sh
python3 tests/integration/plc_vectors/check.py --prefix SIMSLIT:
```

The runner refuses writes unless the simulation and fixture markers match.
It changes a scalar input, checks scalar echo, both three-element waveform
readbacks and the second PLC's shared-vector echo, and requires a matching
CA monitor event for every change. It restores the input on exit.
No plant or motion is needed for these assertions.

This is an opt-in live test, not part of the hardware-free CI. Direct array writes are also checked using the output records, including
PLC-owned element updates and restoration. Actual asyn client attach/detach,
reload and linked axis/PDO behavior are not yet covered by this fixture. The IOC database and test have not yet
been validated against a running IOC.
