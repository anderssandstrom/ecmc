# Control-system-independent ECMC — current handover

Updated 2027-01-02.

- Branch: `control-system-independent` in both `anderssandstrom/ecmc` and `anderssandstrom/ecmccfg`. Preserve the existing EPICS workflows and full RC2 history. Keep this handover and the [architecture overview](CONTROL_SYSTEM_INDEPENDENCE.md) current after meaningful changes.
- Latest verified ECMC revision: `7f24c3a`, full EPICS/native/OPC UA builds [passed](https://github.com/anderssandstrom/ecmc/actions/runs/53214283438); [hardware-free](https://github.com/anderssandstrom/ecmc/actions/runs/53214283445) 107/108 passed, test_plc_libraries.py failed on a 120-second standalone compilation timeout, not a PLC assertion. Test unchanged.
- Latest verified ecmccfg revision: `394c21d`, offline conversion, legacy Jinja and hardware-free workflows all passed. Native and EPICS shared hardware-profile headers are identical.
- This revision updates the ecmccfg CI pin to `394c21dfbc0b2f80d18d9ad7f516763bdc972c99` and adds actual-catalog integration for both native and OPC UA full builds (new CI pending): EL7062/EL7062_CSP CSV/CSP plans at 1/2 kHz, reset consent, both PDO channels, DC/endpoint timing, queued/immediate SDOs, watchdog, U32 sum checks, canonical channel guards, mixed eight-terminal catalog (50 PDOs, six U64), existing EL7211-9014 CSP example, physical rejection before hardware access. No production or RT code changes. No local execution; GitHub CI only.
- Next: generic motor profiles/policies and axis/channel bindings for multiple channels, broader conversion of the existing hardware database (audit counts scripts, not terminals), parameterized FAN/DC variants without production Python, the rest of the generic native configuration lifecycle, hardware/RT qualification. Do not remove physical startup guards yet. Keep IOCSH, Python/Jinja, ECB, EPICS RT semantics and native/OPC UA shared core intact.
- User workflow: direct GitHub connector only, no local execution or Work Mode; avoid CI polling. Verify actual CI before claiming success.

## Development history

## Declarative DC, endpoint timing and startup sum checks — 2027-01-02

ECMC b471499 full builds 53212814276 and hardware-free 53212814282 passed. ecmccfg 055032c offline conversion 53213613098 passed; audit now 168/876 scripts (not terminals). Remaining Jinja 53213613115 and hardware-free 53213613093 running at last check. Largest rejection groups include missing standalone identity 175, unsupported epicsEnvSet 158, unresolved macro 106, macro/shell expressions 103 and file checks 41; DC timing and multi-channel motor support remain important.

Native catalog startup.dc accepts optional sync0CycleNs, sync0ShiftNs, sync1CycleNs and sync1ShiftNs; values are signed constants, cycleNs/halfCycleNs or typed {base, offsetNs} (no arbitrary evaluation). Existing assignActivate-only schema retains its prior cycle/half-cycle/zero/zero plan. Validate integral period, half-cycle where requested, signed decimal command range and nonnegative cycle values. startup.timing describes input/output timing source, cycle/event override and update divisor. startup.u32SumChecks registers the existing core activation check for two typed U32 addresses; offline planner also rejects known queued values exceeding individual/combined limits, leaves unknown values to core readback. The command sequence remains normalized rather than exact IOCSH interleaving. Physical execution remains guarded; no core RT, EPICS or Python runtime changes. Added offline tests for 1/2 kHz, odd integral period, invalid/overflow timing, per-channel current and combined limits, unresolved values and old CSP plan. New CI pending; no local build.

Next extend ecmccfg resolver for restricted symbolic timing arithmetic, applySlaveDCconfig helper, timing source/override and startup sum-check extraction; generate EL7062 and variants from canonical scripts, keep offlineOnly and qualify startup ordering before physical execution. Continue improving broad audit failure categories without terminal-specific C++ code. Complete generic channel-to-axis configuration.

## Generic channel-specific motor SDO planning — 2027-01-01

User reaffirms control-system independence with full EPICS hardware/functionality compatibility; native/OPC UA need not use IOCSH configuration. ECMC 6351c2d passed CI per user. Companion ecmccfg c5d05cc offline conversion run 53211986024 passed (15 tests; 154/876 hardware .cmd files converted; the denominator includes helpers/partial scripts, not a terminal count); Jinja 53211985896 passed, hardware-free 53211985943 still running at last check.

Native catalog supports requiredSdoChannels and motorSettingsByChannel (one-based 1..256); system YAML supports motorProfiles map by channel. Existing requiresSdoSettings, motorSettings and motorProfile retain channel-1 behavior. Validate required typed addresses and policies per channel, reject conflicting channel writes, emit independent need/done markers, and require complete channel bindings in --validate-motors. Incomplete offline plans preserve unmet guards. Physical execution remains blocked; physical-axis binding still selects channel 1, so channel-specific drive-axis links and reusable channel-offset motor profiles remain to be implemented. Regression covers both channels, missing/invalid bindings, cross-channel writes and legacy planning. New CI pending; no local build, EPICS/RT changes or hardware qualification.

Next: update converter to emit multi-channel guard data, generalize DC/timing/startup checks (including EL7062 current limits) and generate actual EL7062 catalog from canonical scripts, then qualify generic axis/channel configuration. Preserve existing legacy workflows and no production Python.

## Extended PDO catalog and offline-only guard — 2027-01-01

Verified previous ECMC 516404e full builds 53152195222 and hardware-free 53152195204 passed; ecmccfg 02be12c offline config 53152053658, Jinja 53152053748 and hardware-free 53152053709 passed. The native reader and offline planner now accept the remaining shared core PDO datatypes (B2–B4, U8/S8, F32/F64 and signed-to-unsigned offset types). Both catalog schemas accept offlineOnly, and hardware preflight rejects any selected offline-only profile before runtime initialization. Newly accepted PDO types also remain blocked from physical execution pending qualification. Tests cover generated command strings, type lookup, offline guard and unchanged legacy execution allowlist. New commit CI pending; no local build or hardware qualification. No RT/EPICS changes or new runtime dependencies.

Pending ecmccfg converter/audit changes and eight generated profiles from the previous local session are not committed and cannot be recovered via GitHub alone. Next publish those changes, run the catalog-wide audit in CI, then broaden SDO/DC/startup and axis/channel planning. User requires GitHub connector only, no local execution.

## Generic native hardware planning — 2027-01-01

User explicitly requires generated hardware YAML (PDOs/SDOs etc.) derived from existing ecmccfg hardware scripts; no per-terminal C++ implementation. ecmccfg eae8828 passed all three workflows 53150743061, 53150743154, 53150743133. New companion 02be12c implements generic engineering-only script discovery/conversion of startup data and EL7041 motor validation policy. ECMC consumes YAML motor rules (required typed SDOs, minimum, comparison with another SDO, reset permission), supports U8/U16/U32 motor values, and removes EL7041/EL7211 part-number checks from bus and shared-axis-profile planning. Supported axis classes remain stepper CSV and DS402 CSP, channel 1 and current PDO widths; no hardware execution enabled. CI pins the new companion revision for coordinated validation (companion new CI not yet verified) and checks actual EL7041 motor and EL7211 startup plans, plus arbitrary synthetic hardware name regression. Prior ECMC a5c0e67 hardware-free 53150994104 passed; full 53150994047 still running at last check. New CI pending. Next broaden canonical conversion across families, extend generic axis classes and channel selection, qualify safety and actual physical startup. No EPICS or RT changes.

## Native offline terminal startup planner — 2027-01-01

ecmccfg eae8828 publishes typed EL7211-9014 startup data and legacy parity test; CI pending. ECMC now parses typed immediate/queued startup SDOs, DC (sync0 period and half-period, sync1 disabled), watchdog and startup delay; topology opts in to required resets and can specify master sampleRateHz (default 1000). Guard still rejects any startup-bearing terminal before hardware access. No motor completion or physical qualification. Tests cover exact sequence, 1/2 kHz timing, malformed data, reset consent and execution rejection. Planner groups watchdog before queued SDOs (legacy peak-current SDO was queued just before watchdog); no execution qualification claimed. Existing d3140f2 CI pin is retained until new ecmccfg CI passes. Prior faaf3a5 full 53150183593 and hardware-free 53150183654 were still running at last check. This increment unverified in CI. Next pin eae8828 after green CI and check real catalog startup plan, verify mandatory nameplate/motor completion and physical bench behavior.

## Published CSP integration — 2027-01-01

ECMC 7494643 passed full builds 53145975014 and hardware-free 53145975021. ecmccfg d3140f2 passed Jinja 53149007910, hardware-free 53149007982 and offline native configuration 53149007958. The shared hardware profile headers are identical. This increment pins d3140f2 and replaces the synthetic positive CSP fixture with the published catalog and example; the derived negative tests remain. New ECMC CI pending. No runtime or EPICS changes; no physical startup qualification. Next qualify mandatory SDOs, distributed clocks, watchdog, reset handling and startup delay against canonical EL7211-9014 scripts, then continue physical validation.

## Offline CSP planning — 2027-01-01

EL7211-9014_CSP_ALL uses axis.mode CSP, drive.type 1, whole DS402 control/status words and S32 position output. Shared EL72xx profile provides encoder and drive defaults. Explicit limit inputs required. Tests use synthetic PDOs with the pinned shared profile. The companion hardware catalog and deployment example are still unpublished. Physical execution remains guarded.

Previous ECMC a56ef24 passed full builds 53140992925 and hardware-free 53140992894. Local resolver tests passed both CSV/CSP and mismatches. New integration CI unverified. Next verify CI and qualify the mandatory initialization sequence before hardware use.

## CSP drive validation — 2027-01-01

84cff4f passed full builds 53139191957 (EPICS, native 15/15, OPC UA) and hardware-free 53139191780. All three ecmccfg workflows passed at 6635bcc.

New native production-core test validates an unpowered real-axis object with in-memory control/status words, U64 CSP setpoint, F64 primary encoder and U64 secondary encoder. Expect CSP validation to pass with encoder 2 and reject encoder 1 with ERROR_DRV_INVALID_DRV_MODE. This increment awaits CI. No hardware or RT execution. The native EL7041 planner still maps CSV. Next qualify native CSP profile planning separately before physical startup.

## Shared encoder mask correction — 2027-01-01

Core masks use integer operations through 64 bits, including shifted contiguous masks. Native planning lifts the temporary 53-bit restriction. Absolute fields are limited to 62 bits because getAbsRangeRaw returns signed 2^bits. The full-width register retains existing disabled turn counting. Double positions still have limited precision. Rebuild consumers of the encoder class because the cached wrap span changes its size.

Isolated Clang UBSan tests of the changed methods passed all 2,080 contiguous masks, both wrap directions, invalid widths and legacy thresholds. Native core and catalog tests expanded. Prior 08d78ef workflows 53138716814 and 53138716556 were running at last check. Latest CI unverified. Next check full builds and hardware-free tests, then qualify CSP drive binding. Physical startup stays guarded.

## CSP and encoder validation — 2027-01-01

b101ba9 passed full builds 53125459318 (EPICS, native, OPC UA) and hardware-free 53125459354. Companion ecmccfg 4c0a39c passed all three workflows. This increment awaits CI.

Test CSP selection on a real-axis object before RT without activating hardware. Native planning now rejects cyclic startup references and encoder widths above 53 because the core builds the mask in double. 64-bit PDOs remain usable with narrower encoders. No EPICS or RT changes. Local isolated C++ checks covered 216 three-encoder reference combinations and widths 1–64. Next verify CI, review core wide-mask handling separately and qualify drive binding and physical startup. No hardware qualification claimed.

## Encoder regression coverage — 2027-01-01

Added offline CLI checks with unmodified PSI enc3.yaml and enc4.yaml from the pinned ecmccfg checkout. A synthetic EL7041 base axis replaces the original startup script and legacy .enc entry. Separate production core smoke checks selected encoder settings, primary selection and configuration restoration on a virtual axis without starting RT. No physical execution.

c79b694 native (15/15), OPC UA and hardware-free passed. EPICS still running at last check (53124383917). New tests unverified in CI. Next verify these tests, CSP drive selection and hardware startup. Preserve existing EPICS, ECB and Python workflows.

## Flat additional encoder entries — 2027-01-01

Under axes[].encoders[], settings such as numerator, primary and homing can now sit alongside device and channel. Existing file and encoder mappings remain supported. Use one form per entry. The shared C++ parser and profile resolver handle all three. No runtime or EPICS changes.

Added command parity and invalid input tests. Local YAML fixture equivalence passed. Prior 01f118a full builds 53124021774 still running at last check. New C++ CI unverified. Next check native catalog, OPC UA and EPICS, then qualify unchanged legacy examples and runtime behavior. Physical startup remains guarded.

## Named additional encoders — 2027-01-01

Native --plan-axis-parameters accepts device and optional one-based channel on embedded or external additional encoder entries. The C++ loader uses the shared encoder profile and preserves explicit YAML fields. Supply denominator when absent from the profile. Position must belong to the selected terminal. This is offline planning only. No IOCSH or RT changes.

85a2ee2 hardware-free CI passed. Native and OPC UA failed compiling duplicate test declarations in 53123218234. Fixed those declarations and YAML indentation here. Standalone C++ EL5042 channel 2 mapping and invalid channel 3 passed locally. New full CI pending. Next verify native catalog tests, legacy fixtures and runtime behavior. Physical startup remains guarded.

## Additional encoder homing — 2027-01-01

- Added shared parsing and command planning for additional encoder homing, using the existing selected-encoder commands. Reference and selection options remain supported. Added a mixed YAML homing fixture.
- Previous c224c55 CI was in progress when checked (full builds 53123061474, hardware-free 53123061470). This increment is unverified.
- Remaining work includes profile defaults, unchanged legacy multi_encoder fixture parity, runtime regression, physical startup and hardware qualification. No RT changes.

## Multiple encoder checkpoint — 2027-01-01

- bfca53f: hardware-free CI 53121424383 passed. Full builds 53121424355: EPICS passed, native and OPC UA failed in native_hardware_catalog with "Unsupported native PDO type".
- This change accepts core 32/64-bit PDO types in the catalog, adds scoped var and both macro spellings, and covers mixed encoder YAML, primary/CSP selection and encoder references. Checks the core encoder count limit. New CI is unverified.
- 64-bit EtherCAT access depends on platform macros. Physical startup and hardware qualification remain guarded. Additional encoder homing beyond reference settings, profile defaults and runtime tests remain open. No RT changes.
- Preserve existing EPICS, Python/Jinja and ECB paths. Next verify CI and compare unchanged multi_encoder examples against legacy output.

## Current checkpoint — 2026-12-31

- ECMC two-parent RC2 merge ab50c7d: EPICS, native, OPC UA and hardware-free regression CI all passed. Both repositories are zero commits behind their respective RC2 branches.
- ECMC follow-up through fe02639: resolve explicit drive/encoder/sensor PDO overrides before validating defaults, remove unused encoder control/status requirements, add positive and negative regression coverage. Follow-up CI 52981823992 / 52981824054 not yet qualified.
- Native production configuration must use a generic C++ interpreter and typed parsing of the existing ecmccfg axis YAML schema, not IOCSH emulation or mandatory ECB/Jinja rendering. Existing ECB and Python/Jinja EPICS paths remain supported; reuse canonical hardware profile resolution and compare against legacy rendering as a test oracle.
- Next: consolidate hardware profile expansion, generalize beyond EL7041, support additional encoders and internal links, qualify physical startup and compare RT performance. Physical execution remains guarded. No hardware qualification claimed.

## RC2 history merge — 2026-12-31

- Merged complete `v11.2.5_RC2` history at `f0318220db18696ee0fb823fdc2a2669c5133362` into native head `2be920eb3726f9663041b4e44510eed6b434cf0d` with a two-parent Git merge (PR #9). No squash or cherry-pick.
- Resolved five overlapping PLC vector files retaining backend-neutral types, native array marking/removal, static storage lifetime fixes and backend-independent registration errors. EPICS cleanup remains `invalidateDataBindings()`.
- Retained RC2 PLC vector functionality, subscriber-gated refresh/access-list optimizations, all regression tests, live fixtures and benchmarks. Integrated all six asyn array-read element-count fixes unchanged from RC2. No new cyclic locks, allocations or copies introduced by conflict resolution.
- `anderssandstrom/ecmccfg`: verified RC2 `6963436bbb94c6d9acf020b580b1fa12e1b39a63` is the merge base/ancestor of `control-system-independent` (`70085ff6eee3918b6be5ebb1a8d5ea3fa1360b4c`); behind count zero.
- Validation at merge publication: local hardware-free regression running; production EPICS/native/OPC UA builds must be verified by the full-build workflow on this merge. Local shell cannot reach GitHub or the Podman socket, so publication uses the GitHub Git-data API with both original parents.
- Feature development remains paused until merge CI passes. Do not treat older CI entries below as qualification of this merge.

# Architecture decision — 2026-12-30 (takes precedence over earlier decisions)

User requires unchanged existing ecmccfg axis YAML to work exactly as with EPICS, including defaults, hardware profile resolution, multiple encoders, homing, PLC/internal links and legacy syntax. Native system/topology YAML may differ; do not extend an independent axis dialect as the production path. Reuse existing ECB and canonical hardware profile processing; preserve Python/Jinja and IOCSH behavior. No new Python production dependency or RT overhead. Existing typed native axis parser is experimental until equivalence is demonstrated. Next: inventory existing ECB/native rendering and profile expansion, select unchanged physical and virtual axis fixtures, compare ordered core commands with EPICS, and qualify execution via generic C++ interpreter. Avoid adding individual schema keys before this review. Last verified green ecmc checkpoint e7b3d33; later homing and sensor commits through d783b04 not yet qualified. Physical startup remains guarded.

---

## Latest native configuration increment (2026-12-29)

- Terminal names optional; master-zero numeric slave references supported alongside symbolic names. YAML count expands unnamed identical terminals in physical order, bounded to 65536 slaves. Numeric names reserved.
- Physical axes reference device directly; default stepper mapping selected by hardware type, not a user-selected axis profile.
- Offline CLI: `ecmc-native system.yaml --plan-axis-parameters hardware/native/beckhoff hardware/native/axes`. Partial fragment only, not a complete startup script. Physical execution rejected before runtime initialization.
- Tests added for named/numeric equivalence, count expansion and invalid references. Latest checked CI at c2c8d35: hardware-free run 52630879472 in progress, full builds 52630879466 pending; previous runs cancelled. No new pass claimed.
- Next: verify CI, add CLI end-to-end fixture using real catalog, complete axis creation and explicit safety/monitoring/homing settings, validate whole configuration before hardware effects. Preserve legacy EPICS and Python/Jinja/ECB workflows; native startup C/C++ only. No RT changes.

## Native motor planning increment (2026-12-29)
ECMC now has nativeMotorProfile.h strict U16 YAML parser and catalog loader, optional slave motorProfile binding, --validate-motors hardware motors and --plan-bus hardware [motors]. EL7041 offline plan checks 0x8010 subindices 1,2,3,4,6 and emits EcAddSdo before EcApplyConfig. No SDO done marker or physical execution enabled. Exact plan and rejection regression added in aec4743. ECMC CI at 26f9b34: full builds 52624587416 pending, hardware-free 52624587468 in progress; newer test commit not yet verified. ecmccfg CI at b2c768b all three passed (52613415991, 52613415950, 52613415947). Next verify latest CI and test discovery, CLI tests, motor electrical constraints and full device initialization including SDO completion semantics; then physical axis. No RT or EPICS changes; no Python startup.

## Motor profile increment (2026-12-29)
EL7041 conversion CI passed ecmccfg 52612812984; EcAddEntryComplete signed overload verified in ecmcCmdParser.c. ecmccfg 14773a1 adds hardware/native/motors/EL7041-Leadshine-57HS09-series.yaml, separate from hardware database, typed U16 SDO entries copied from canonical motor script; 98f0c42 adds exact parity test. New motor test CI pending. No C++ motor profile loader or SDO execution yet; physical preflight remains blocked. Next C++ strict profile parser, explicit slave profile binding, validate compatible hardware and mandatory SDO coverage, then execution/lifecycle and physical axis. No reset by default, no Python startup. ECMC full builds 52612804645 pending at last check.

## EL7041 offline conversion (2026-12-29)
ecmccfg b127014 adds conversion-only allowlist and legacy reset metadata; existing executable command resolver still rejects EL7041. 7590a19 adds 16-bit legacy signed/unsigned mapping conversion, explicit RT flag and mandatory SDO metadata; a7a7e30 adds individual EL7041 YAML with 10 PDOs and legacy alias, 110933e adds parity test. YAML assembled from canonical snippets, generator execution/CI pending. Legacy reset is not executed; native physical configure remains blocked by mandatory SDO preflight. Next verify CI and legacy EcAddEntryComplete overload semantics, then design typed motor/SDO profiles and physical axis bindings. No Python startup or RT changes.

## Motion PDO and SDO preflight increment (2026-12-29)
ecmc 76f6e4b/f888d73 add B1/U16/S16 and updateInRealtime (default true; false emits trailing 0, verified parser semantics); 6d33aaf tests mixed typed PDOs. Signal declarations still B1 only. da6fdef/10b44ad/dd66532 add requiresSdoSettings metadata, offline plan emits existing NeedSDOSettings(pos,1,1), physical configure rejects before initialization until motor/SDO profiles implemented; 3e4e37d adds CLI regression. No SDO writes or reset implemented. CI pending, preceding runs 52611682905/52611682888 in progress/pending at check. Next verify CI, extend offline conversion for EcAddEntryComplete signed overload, explicit RT flag and reset/SDO metadata, then EL7041 YAML and parity. No RT loop or EPICS changes; no Python startup.

## Mixed PDO mapping increment (2026-12-29)
ecmc d59cf52 models per-entry direction/SM and optional/multiple aliases, parses individual grouped YAML directly; legacy flat parser populates same per-entry fields. 784befb and 57287e4 update planner/index; 0ecaf1e adds mixed SM2 output/SM3 input and alias tests. B1 only remains intentionally; next verify CI, add signed/unsigned types and SDO safety before EL7041. No physical qualification. No Python startup, EPICS or RT changes. CI pending.

## Hardware directory loading (2026-12-29)
ecmc 507e0ff adds C++17 filesystem directory loading of immediate .yaml/.yml files, sorted, rejects empty directory and duplicate hardware types; existing single-file catalog remains supported. df8b157 adds CLI offline plan and duplicate rejection regression. Directory is nonrecursive; use hardware/native/beckhoff, not parent containing legacy catalog. CI pending; preceding reader full build 52610076913 was pending at last check. Next verify CI, extend per-entry SM/direction/type and alias model, mandatory SDO safety, EL7041 and physical axis links. No RT/EPICS changes or Python startup dependency.

## C++ individual hardware reader increment (2026-12-29)
ecmccfg CI all passed at a6c31d7: offline 52609028173, Jinja 52609028098, regression 52609028114. ecmc 5c40639 adds transitional parseIndividualHardware and loadCatalog single-file dispatch; strict adapter supports zero/one SM and exactly one alias per entry, existing B1 model; rejects unsupported grouped features. 54f2e71 tests equivalent bus plan for two individual fixture descriptions merged in memory. CI pending. CLI still accepts one catalog path, not directory or multiple individual files; next add directory loading and duplicate detection, then per-entry SM/direction/types and SDO safety. No RT or EPICS changes; no Python startup.

## Individual hardware YAML increment (2026-12-29)
ecmccfg c5c705e adds generator hexadecimal roundtrip and grouped schema parity test; 4077fac and 9b4347f add individual EK1100/EL2008 YAML under hardware/native/beckhoff from canonical mappings; a7dd4d1 compares checked-in files with actual generator output in CI. Files assembled from verified mappings, not locally executed generator. CI pending. Existing flat catalog retained and native C++ reader not yet migrated. Next verify CI, adapt C++ reader to grouped individual files, then extend motion terminal conversion and SDO safety. Python offline only; native startup C/C++.

## Final language boundary clarification (2026-12-29; supersedes previous language decision)
User explicitly allows Python for offline conversion, engineering tools, ecmc_cfg_tool, ESI import and tests. Anything in the new native/OPC UA startup path must be C or C++: YAML loading, profile resolution, validation, configuration execution, hardware initialization and runtime. No required Python preprocessing or subprocess during startup. Keep existing engineering-only Python generator/resolver; no C++ rewrite required. Existing EPICS Python/Jinja and ECB workflows remain supported for backward compatibility. Next continue generator parity tests, individual YAML generation, C++ catalog reader adaptation, EL7041 and physical axis support. No implementation change in this clarification.

## Superseding language decision (2026-12-29)
User explicitly prefers C++ for long-term maintainability, including new engineering-time hardware import/generation tools, not merely production runtime. Stop extending new Python resolver/generator prototypes; replace with C++ using shared yaml-cpp model, then retire prototypes after parity coverage. Future ESI import in C++. Preserve existing EPICS Python/Jinja and ECB workflows unchanged. Current C++ runtime/parser work remains valid. ecmccfg offline CI 52607604497 failed at 283db6c because EL7041 was prematurely added to supported profiles; b923551 removes it from allowlist, verification pending. No C++ importer implementation yet. Next implement C++ conversion and tests, generate individual YAML, migrate catalog reader, then motion terminals and physical axis links.

## Hardware database direction (2026-12-29)
Agreed: generate individual declarative hardware YAML descriptions from existing canonical ecmccfg hardware snippets first; ESI XML import/cross-validation later. Standard YAML sequences, slave type identifies hardware, profile reserved for reusable settings, optional slave id must match physical position. Engineering-only generator tools/native-config/generate_hardware_yaml.py in ecmccfg commits a213294 and 90ba057 emits syncManagers with direction and entries, aliases, hexadecimal numeric identifiers. Currently only EK1100/EL2008 resolver supported; generator not executed or CI verified, no generated individual files yet. Native C++ catalog still uses earlier schema; adapt reader/planner/index and add parity tests before extending EL7041 (mixed directions, SM2/3, U16/S16, optional entry flags, mandatory SDO settings, reset policy). Preserve canonical EPICS scripts, Python/Jinja and ECB; no Python/XML production dependency or RT overhead. Last verified ecmc full builds 52591279714 and regression 52591279723 passed at 0f414f6; physical bench unqualified. Next verify generator, add fixtures and generated files, extend catalog and motion terminal support, then physical axis links. Do not claim hardware qualification from CI.
 
## Verified native YAML schema decision
Standard YAML sequences retained. Slave `type` replaces experimental `profile`; optional `id` must equal zero-based physical list position. Reserve profile for reusable configuration. Existing EPICS/Python/Jinja/ECB unchanged. Signal CLI preflight tests committed 9f1c451. Full builds 52591279714 and hardware-free regression 52591279723 passed at 0f414f6. Next inspect canonical motion terminal configuration and implement one physical axis vertical slice; physical bench not yet qualified.

## Native symbolic signal declarations
System YAML supports optional signals sequence (name/device/entry/direction/type), validates unique names and B1 direction/type, resolves complete table before bus planning or physical configuration. No runtime consumers yet; physical mode clears validated declarations before virtual-axis configure. Commits 25657f3, 22edfa6, c6f6905, bc182e7. Previous full CI 52587412505 pending, hardware-free 52587412580 in progress; new CI unverified. Next add end-to-end signal validation tests and actual axis/PLC binding consumers.

## Symbolic PDO resolution
Added startup-only PDO index mapping device + canonical entry or alias to typed address and ECMC path, with direction/type checks. Tests cover alias, canonical name, relocation, unknown entry and mismatches (8a656e3, 51e4728). Not yet wired to axis/PLC YAML or actual link creation; CI not checked this increment. Next check full CI and integrate typed links into native axis configuration.

## Explicit physical bus configuration prototype
Verified ecmcCmdParser.c requires literal 0x fields for vendor/product/PDO/index/subindex. Fixed planner and expected command strings (12fb951, 3ee5c79). Added explicit --configure-bus catalog.yaml mode (05ef04d), validates YAML/catalog/plan before runtime initialization, executes commands fail-fast and configures virtual axes without starting RT. Normal YAML with physical topology still rejected; --plan-bus remains hardware-free. Hardware-free CI 52585644250 passed before these changes, full 52585644235 in progress. New CI and actual hardware unverified; next verify core startup and hardware on isolated test bench, add failure-path tests and symbolic PDO links. No EPICS changes.

## Native bus dry-run CLI
Runner accepts system.yaml --plan-bus catalog.yaml, loads and validates both documents, prints complete bus plan before initializing runtime or accessing hardware. CTest covers successful plan and unknown profile with no partial output. Commits 5856367, aa4bc90, ea61a65. Prior full CI 52584956705 pending and hardware-free 52584956725 in progress; new CI unverified. Physical execution remains disabled. Next confirm CI and verify actual parser numeric formats before adding explicit physical execution path.

## Native bus command planning
Added side-effect-free planBus for master 0 with mandatory slave verification, coupler creation, PDO mapping/aliases, wiring checks and final apply. Strict entry identifiers prevent command injection. Exact command ordering test added to catalog smoke (b8d8a31, cc6c23e). ecmccfg offline parity CI 52584643367 passed. ECMC full 52584634084 pending, hardware-free 52584633957 in progress when checked. New tests unverified. Physical execution still disabled; next verify parser numeric format compatibility and virtual lifecycle CI, then connect catalog and plan to runner with explicit hardware opt-in.

## Catalog parity and native CI repair
Added engineering-only catalog-to-canonical-script command parity tests for EK1100/EL2008 at positions 0,1,17 (ecmccfg 7f0bee5, 1978efe). ECMC full CI 52578697270: EPICS passed, native and OPC UA failed solely native_yaml_lifecycle due missing virtual monitor link (0x14c02); hardware-free 52578697274 passed. Applied virtual-only PLC monitor overrides and external encoder source in native configuration (35d25de), matching existing OPC UA fixture setup; retest required, standalone simulated feedback behavior still needs qualification. Physical bus execution remains disabled. Next confirm CI and catalog parity, then implement bus execution.

## Native hardware catalog loader
Added typed YAML catalog parser with strict keys, numeric bounds, PDO name/alias uniqueness, B1-only initial support and topology profile lookup. Standalone CTest uses inline EK1100/EL2008 fixture. Commits 54103a5, da016ba, c98e3f3. Previous full CI 52578473289 pending, hardware-free 52578473477 in progress. New tests unverified. Catalog not yet wired into runner; physical execution remains rejected. Next parity against actual ecmccfg catalog and legacy commands, then execution.

## Native topology YAML and catalog increment
ECMC parses optional ethercat.masters/slaves with named profiles, validates topology, rejects physical startup explicitly until execution exists (ca8ad98, d86bd4e, 9297a9a). ecmccfg adds experimental hardware/native/profiles.yaml with EK1100 and EL2008 declarative mappings copied from existing scripts (71f951e). No legacy changes. Catalog parity test and loader still needed; avoid maintaining duplicate mappings long-term. Next verify actual core APIs and master bounds, implement catalog validation and mapping parity, then bus execution with verification. CI not checked for these commits.

## Named EtherCAT topology prototype
Pure C++ startup model Master/Slave, global unique device names, ordered positions, multi-master address index and missing reference rejection. Independent of YAML, EPICS, hardware and RT. CTest covers insertion shifting addresses, duplicate names/master IDs and missing references. Commits a327a22, d44d3b5, dd55413. Prior hardware-free CI 52576375137 passed; full build 52576375042 in progress. New CI pending. No physical bus execution or YAML integration yet; next connect schema and design reusable native hardware profile catalog with actual core master bounds and hardware verification before applying bus. No EPICS changes.

## Native YAML OPC UA motion qualification
Existing comprehensive TCP motion/PLC/storage test now accepts native YAML axis creation in addition to legacy ECB and direct commands. Added separate CTest native_opcua_yaml_motion, preserving previous tests. Test still injects simulated feedback/limits, PLC and storage fixtures and overrides motion command parameters; not yet full YAML-only system or runner process qualification. Commits 379d072, 299f92b. Prior CI 52576200769 pending, 52576200687 in progress; new CI unverified. Next named EtherCAT model and native hardware profiles, after full build verification. No RT changes.

## Standalone lifecycle qualification increment
Added CTest process integration for YAML startup, SIGTERM and SIGINT, bounded shutdown and exit status; documented local yaml-cpp dependency and CLI. Commits f64e715, 277f6a9, 1a95cb8. Previous full CI 52576027674 pending and hardware-free 52576027729 in progress when checked. New tests not yet executed. Next verify native builds, qualify YAML OPC UA motion and design named EtherCAT device model. No RT or EPICS changes.

## Native lifecycle and validation increment
YAML runner now stays alive until SIGINT/SIGTERM, supports .yaml/.yml and --check (configures core without starting RT). Legacy script lifecycle unchanged. CTest positive check and negative schema/version/duplicate/trajectory tests added. Commits afdbdef, 01959ab, 83c6f2f. Previous full CI 52575375057 pending and hardware-free 52575375200 in progress when checked; new CI unverified. Next qualify actual YAML runtime lifecycle and OPC UA motion, document yaml-cpp dependency for local builds. No RT changes.

## Native YAML loader increment
Version 1 YAML schema for virtual axes with explicit trajectory parameters, strict unknown/duplicate key checks and typed validation. Native runner recognizes .yaml, configures before RT and starts runtime; without OPC UA it currently stops immediately (smoke behavior). yaml-cpp linked only to runner, installed in native/OPC UA CI. Example and CTest added. Commits 8b272a7, 0389b36, 5d274d1, 8ef9f9b, 084c3ae. CI pending, not locally built. Next: verify CI, add negative YAML tests and persistent standalone lifecycle, document local dependency, qualify OPC UA motion and extend model. Existing script mode and EPICS untouched.

## Native model validation increment
Axis IDs now checked against ECMC_MAX_AXES and existing core axis objects before any mutation. Core smoke tests cover out-of-range and existing IDs without creating earlier axes in invalid batches. Commits 66fd432 and 4cf15a9. Previous hardware-free CI 52573865067 passed; full build 52573865104 was pending when checked. New CI not verified. Next: native YAML loader and runner integration; select dependency only for native executable, not shared core. No EPICS or RT changes.

## Typed native system prototype
Added startup-only C++ System/VirtualAxis model in tools/native-runtime/core/nativeSystemConfig.h; validates duplicate IDs and finite positive trajectory values before execution, reuses trusted command adapter without IOC shell. Production core smoke test now exercises invalid and valid configurations. Commits d5a2af1 and 3cb6328; CI pending. No file format or loader selected yet. Core failures can leave partial startup configuration; caller must abort startup. Next verify CI, validate upper axis ID bound and existing IDs, then add serialization and native runner integration. No EPICS or RT code changes.

# Architecture direction — 2026-12-29 (supersedes offline IOC fragment conversion roadmap)

User explicitly clarified that native ECMC and OPC UA configuration may be entirely different from EPICS configuration. Design for simplicity, flexibility and native needs; reuse existing definitions or components only where beneficial. Existing EPICS IOC shell, ECB and Python/Jinja workflows must remain supported and working. Do not require native configuration to render or interpret IOC shell fragments. Avoid duplicated PDO mappings where practical. Preserve shared ECMC core and RT behavior. No production Python dependency. Evaluate a native system model with named device references, profiles, explicit overrides, deterministic object creation and validation before RT. Schema and loader implementation are not yet selected. Existing offline prototype remains experimental; do not extend IOC emulation as the main direction. Next: review native core configuration API and hardware profile reuse, design minimal native system configuration and qualify one virtual axis and one physical bus. No runtime code changes in this decision.

# Architecture decision — 2026-12-29 (supersedes earlier configuration roadmap)

User approved moving from IOC shell emulation to ahead-of-startup configuration generation. Keep native core, OPC UA, shared functional tests and trusted C++ command execution. Stop extending IOC shell emulation (nested SCRIPTEXEC, IOC macro scope, etc.) as a production runtime requirement. Retain existing experimental interpreter for qualification until replacement is proven.

Target: system YAML + existing axis YAML + shared hardware definitions + PLC files -> offline configuration generator -> validated, ordered, resolved ECMC commands and deployment assets -> native runtime. No unresolved macros, shell commands, EPICS records or Python dependency in native production runtime. Configuration generation may run on an engineering host. Preserve existing Python axis YAML/Jinja parser AND ECB renderer, shared compatible Jinja syntax, unchanged ECB, legacy EPICS startup and rendering parity CI. Do not duplicate hardware mappings or modify RC2/main.

Next: inventory actual hardware snippets and shared dependencies (EK1100, EL2008/EX2008, EL7041 variants, slaveVerify, ecmccomp). Compare reusable offline extraction/normalization against canonical declarative hardware definitions with legacy adapters. Do not select a new schema or rewrite hardware definitions until this review. Prototype one master, EK1100, EL2008 and one axis, then SIMSLIT. Qualify existing native/OPC UA CI in parallel. No RT changes.

Earlier entries below are historical; this decision takes precedence.

---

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

## Production language constraint (2026-12-29)
User explicitly requires no new Python in production. Preserve existing Python YAML/Jinja parsing as-is. ECB remains the production renderer. The new Python native_commands.py is a development/test prototype only; do not extend it as a production engine. Implement the shared configuration execution layer in C++ (exact placement/API to be decided), usable from native runtime and EPICS, reusing existing ECMC expression evaluation and command parser wherever possible. Keep EPICS record loading separate. Next: review existing C++ IOC helpers and identify reusable code before porting functionality.

- Native runner now uses existing trusted local motorHandleOneArg for single startup commands, retaining restricted parser for legacy semicolon batches. Network API unchanged; runtime commands still rejected. CI pending. Next extract a shared C++ execution adapter with explicit query results and locate existing expression/conditional helpers (not in inspected core parser).

- Shared C++ startup execution adapter added in devEcmcSup/com/ecmcConfigExecution.h; returns status and response separately, rejects malformed single-command inputs and parser error responses. Native runner uses it. EPICS entry point not yet connected; CI pending. No new Python or RT changes.

- Added C++ configuration expression helper using existing pinned exprtkWrap (no new expression engine, no file IO or PLC functions). Added native CTest arithmetic/comparison/error coverage. Not yet wired to macro interpreter; string pattern and IOC formatting parity pending. CI pending.

- Added C++ local macro context, default/nested/calculated substitutions via existing ExprTk, bounded expansion and CTest coverage. Not yet connected to startup statements or script inclusion; process environment import/export policy pending. CI pending.

- Sequential C++ interpreter supports epicsEnvSet/Unset and quoted ecmcConfig/OrDie, stores successful query response for subsequent macro expansion, rejects unsupported statements. Native runner dispatches these statements while preserving raw commands. Mock executor CTest added. Both command wrappers currently fail fast; exact IOC error/return semantics and conditional/calculation statements pending. CI pending.

- Added sequential ecmcEpicsEnvSetCalc using ExprTk and bounded formatting (%d, %f, %g, omitted). Other format specifiers explicitly rejected until legacy parity checked. Native runner dispatch and regression tests added. CI pending.

- Located original evalExprTK and formatting in ecmcAsynPortDriver.cpp. Extracted shared RESULT-based evaluator and numeric formatting helper used by EPICS and native interpreter. Restores default %d and nearest-integer rounding, width/precision/hex/prefix support. Explicitly rejects unsafe printf conversions and unsupported integer length modifiers; rejects nonfinite results. Existing EPICS registration unchanged. CI pending, full legacy parity not yet qualified.

- Native interpreter supports original ecmcIf/EndIf flag semantics (empty or #-), custom names and ternary nonzero truth using shared ExprTk evaluator. Skips inactive current conditional flags before resolving undefined macros. Native runner dispatches prefixed statements. Existing EPICS conditional wrappers unchanged; nested custom flag handling and general comment-prefix expansion still need qualification. CI pending.

- Added legacy $(VAR) substitutions (including mixed nested names and defaults) and epicsEnvShow(name) against local macro context, with regression cases. No process environment changes. Native virtual-axis execution still pending; CI pending.

- Added real ECB-to-native configuration integration CI step, pinned ECB and ecmccfg revisions. Minimal virtual-axis YAML rendered without command filtering, passed to native runner with sample-rate macro. First stage config execution only (no @start); hardware links use existing simulated ONE path, may require additional setup. CI pending; do not claim runtime qualification.

- CI 52505264945: native core/CTest passed, OPC UA full build passed; real ECB configuration failed line 12 empty health link, 0x20033. Updated pinned ecmccfg to 7e6d175 (native-only optional health guard), fixture uses built-in simulated slave -1 ONE rather than physical slave 0, runner prints failing statement. Re-run pending; EPICS full build still running at time of observation.

- ecmccfg 6bc088a passed hardware-free/ECB parity (52506611932) and legacy Jinja comparison (52506611939). Pin updated to this qualified revision. ECB unchanged. Native end-to-end execution still pending.

- Native interpreter accepts unquoted calculation expressions using existing argument splitter, and $(FLAG) conditional prefixes in interpreter and runner. Regression cases added; CI pending. No changes to ECB or RT.

- Native configuration logging emits severity/message to host output, and active ecmcExit aborts startup with nonzero status (deliberate native difference from legacy IOC exit success). Tests cover warning with comma, malformed log, exit and skipped exit. No RT logging changes. CI pending.

- CI 52508626291 OPC UA passed, native CTest passed, actual ECB axis configuration advanced to line 55 then failed because runner compared 18 characters against 19-character ecmcEpicsEnvSetCalc prefix, routing calculation to raw parser (131131). Fixed using rfind prefix check; regression CI 52508626092 passed. EPICS still building. Re-run pending.

- CI 52510014996 native CTest and OPC UA passed, hardware-free 52510014997 passed. ECB axis execution advanced to line 58, failed 0x20033 on inner double-quote delimiters in generated LinkEcEntryToObject. Native interpreter now removes balanced double-quote delimiters like IOC shell concatenation; regression covers actual generated link and unbalanced quotes. General escaped literal quote semantics not yet qualified. CI pending.

- Qualification of 6292b6a: all jobs passed (52511024281 EPICS/native/OPC UA, 52511024338 GCC). Actual unfiltered ECB virtual axis config executes successfully. Next increment appends @start/@stop to integration fixture, with 30-second timeout, to verify RT lifecycle. No motion assertions yet; CI pending.

- Native RT lifecycle qualification passed (52513196147 native job). Added optional generated-axis input to existing OPC UA TCP smoke, reusing all existing motion assertions and simulated PLC feedback/limit overrides. OPC UA CI now renders actual ECB configuration and runs same test executable against it. Fixture still overrides motion tuning/feedback for deterministic tests; this is not yet full YAML-only motion qualification. CI pending.

- Hardware review: addSlave.cmd requires nested SCRIPTEXEC, scoped arguments, ecmcFileExist, naming scripts, conditional ternary flags and explicit EPICS record boundary. EK1100/EL2008 hardware snippets use whitespace-separated epicsEnvSet arguments. Added compatibility for that syntax with regression tests; existing comma form retained. Next: script scope semantics and file resolution. No hardware files or ECB changed. CI pending.

- Explicit compatibility requirement: retain existing Python axis YAML/Jinja renderer and ECB, shared schemas/templates/hardware profiles, parity CI, legacy EPICS output. No new Python production runtime. Native interpreter now skips leading ternary-generated comment flags (including '#- ' and chained flags) before expanding inactive statements, required by addSlave.cmd. Regression added; CI pending.

## 2026-12-30 axis configuration checkpoint

Unified ordered axis model with optional hardware-only configuration; shared trajectory, soft limits, lag/target/velocity/velocity difference/stall/deadband monitoring and timeMs conversion. Physical execution remains guarded. At c9e053b hardware-free regression and EPICS full build passed; native and OPC UA full builds failed compiling coreSmoke.cpp because old aggregate axis initializers no longer match AxisEntry. This follow-up updates those initializers and adds timing conversion tests; CI pending. Verify sample-rate initialization, YAML execution and all CI before homing and physical startup. No intended RT changes. Preserve existing IOCSH, Python/ECB paths and canonical hardware profiles.
