# Persistent PLC variables and vectors

The existing PLC file VAR block supports aliases, constants and optional
configuration-time initialization of static and global variables. No new
keyword or ExprTk fork is required.

## Scalar initialization

```text
VAR
  gain : static.gain := 2.5;
  offset : global.offset := -10;
  counter : static.counter := 0;
  result : static.result;
END_VAR

counter += 1;
result := gain * counter + offset;
```

An explicit scalar initializer must be a finite numeric literal. It is
applied during PLC configuration, not on each scan. Existing aliases
without initializers retain their original meaning and implicit scalar
registration behavior. Existing executable assignments and firstscan
initialization remain valid; an assignment such as `static.gain := 2.5;`
in executable code is still evaluated cyclically.

Initialize a global scalar in one PLC only, before other PLCs reference
it. A subsequent initializer for an already registered global scalar is
rejected, rather than overwriting shared state. Other PLCs use an ordinary
alias such as `offset : global.offset;`. Static variables are private to
their PLC. Initialized values are not intended to reset on disable/re-enable
or to survive IOC restart.

## Vector declarations

Persistent fixed-size double vectors can be declared using VAR aliases.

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

A brace initializer can also infer the size, for example
`weights : static.weights := {1,2,3};` declares three elements.
The following equivalent leading declarations outside VAR are supported:

```text
static.weights := {1,2,3};
static.history[100];
global.samples[4] := {1,2,3,4};
static.history[0] := sum(static.weights);
```

Place direct declarations before executable statements. Prefer VAR aliases
for scalar-fill vector initialization, since `static.history[3] := 5;`
in executable code is an element assignment, not a declaration.

Indices are zero-based. The size is fixed at configuration time and must
be an integer from 1 to 1000000, expressed as a literal or a size alias.
Omitting the initializer zero-fills new storage; a finite scalar fills
every element, and a brace initializer must contain exactly N finite
numbers. No resizing is supported. Use indices within the declared bounds.

## Lifetime and sharing

Static vectors belong to one PLC task. Global vectors belong to the PLC
manager and are shared between tasks. Declare and initialize a global
vector once; subsequent PLC files may declare the same name and size
without an initializer, or reference the existing vector using a plain
alias. A second initializer or incompatible size is rejected:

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

## Backward compatibility and examples

Existing VAR constants, axis/EtherCAT aliases, uninitialized scalar aliases,
firstscan logic and native ExprTk `var` declarations do not require migration.
Configuration-time initialization is optional. Do not reuse the same
persistent name for both a scalar and a vector.

See the real PLC examples in the integration fixture:
[initialized writer](../tests/integration/plc_vectors/initialized_writer.plc),
[shared reader](../tests/integration/plc_vectors/initialized_reader.plc), and
[legacy initialization](../tests/integration/plc_vectors/legacy_aliases.plc).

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
