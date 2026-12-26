# Persistent PLC vectors

Persistent fixed-size double vectors are declared in the existing PLC file
VAR block. No new keyword or ExprTk fork is required.

```
VAR
  N : 4;
  history : static.history[N] := {1,2,3,4};
  shared : global.samples[N] := 0;
  scratch : static.scratch[N];
END_VAR

history[0] := history[0] + 1;
shared[0] := history[0];
scratch[0] := sum(history);
```

Indices are zero-based. The size is fixed at configuration time and must
be an integer from 1 to 1000000, expressed as a literal or a size alias.
Omitting the initializer zero-fills new storage; a finite scalar fills
every element, and a brace initializer must contain exactly N finite
numbers. No resizing is supported. Use indices within the declared bounds.

## Lifetime and sharing

Static vectors belong to one PLC task. Global vectors belong to the PLC
manager and are shared between tasks. Declare and initialize a global
vector once; subsequent PLC files may declare the same name and size
without an initializer:

```
VAR
  samples : global.samples[4];
END_VAR
static.total := sum(samples);
```

Values persist between scans, unlike a native expression-local declaration
whose initialization runs when the declaration is evaluated. Persistence
does not mean nonvolatile storage across IOC restart. Configure declarations
before runtime; live replacement of bound PLC expressions is not supported.
A failed configuration must be corrected before starting the IOC.

## EPICS/asyn

Vector parameters use asynFloat64Array, with double elements and fixed
capacity. Parameter names are plcs.plc<ID>.static.<name> and
plcs.global.<name>. Example input record:

```
record(waveform,"$(P)History") {
  field(DTYP,"asynFloat64ArrayIn")
  field(INP,"@asyn($(PORT),0,1)T_SMP_MS=20/TYPE=asynFloat64Array/plcs.plc0.static.history?")
  field(FTVL,"DOUBLE")
  field(NELM,"4")
  field(SCAN,"I/O Intr")
}
```

Array writes use an asynFloat64ArrayOut record (aao) with matching NELM
and FTVL, subject to IOC write configuration. A PLC may overwrite an
element on its next scan. Coordinate ownership of shared elements;
do not assume simultaneous PLC and EPICS writes form a transaction.

## Real-time considerations

Backing memory is allocated during configuration. Expression evaluation
uses that memory directly. No array refresh is requested for a vector
without an asyn client or data-updated callback. Global refresh is central
in the PLC manager. Linked scalar source reads and writes remain separate
from publication and preserve pre/post-expression order.

Vector operations such as sum still scale with vector length. Large
vectors and subscribed waveform PVs can increase execution time and
memory bandwidth. The declaration limit is not a recommended RT size.

Offline tests compare persistent and native vectors and count ordinary
C++ new/new[] allocations during warmed-up expression scans. They report
mean and observed maximum latency, not a hard worst-case bound. Direct
malloc, aligned allocations, full IOC cycle timing and actual asyn
transport are outside that measurement. See
[the live IOC fixture](../tests/integration/plc_vectors/README.md)
for opt-in Channel Access qualification.
