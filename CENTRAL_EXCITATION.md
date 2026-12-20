# Central commissioning excitation

Opt in before ecmccfg startup with `ECMC_EXCITE_ENABLE=1`. The core startup
command is `Cfg.SetExcEnable(1)`. No manager PVs are created by default.
Use matching ECMC, ECMCCFG and configuration GUI versions (v11.2.5_RC2 or
later versions supporting this interface).

There is one generator and one set of configuration/status storage per IOC.
Only the selected trajectory borrows the generator. Axis protection, native
trajectory integration, interlocks and controlled stops remain on the axis.
The existing main asyn-port lock serializes commands and cyclic processing;
no additional thread, RT allocation or per-axis publication is introduced.
The disabled manager has one early return per IOC cycle. Existing trajectory
and motion admission guards now check a nullable shared-manager pointer.

`<IOC>:MCU-Excite-` records map to `mcu.exc.*` parameters. Select `Axis`, then
write the limits and waveform. Selection clears the previous axis's envelope.
`Mode`: 0 sine, 1 quintic smooth move/hold/return, 2 enveloped linear chirp,
3 reference step. Smooth move/chirp require a positive RampTime and
Duration > 2*RampTime. Reference step ignores RampTime and uses a baseline,
step plateau and return observation interval. It suppresses velocity
feed-forward and uses measured velocity/acceleration limits and controller
output checks rather than reference-edge derivative limits. See the matching
ecmccfg `docs/central-excitation.md` for commissioning constraints.
Execute, Validate and Stop take the expected axis ID (not boolean 1 except
for axis 1). Mismatched IDs are rejected atomically. Zero is a no-op.
This prevents selection/command races from moving or stopping another axis.
Configuration and selection are locked from acquisition through preparation,
excitation and controlled stopping. Invalid/failed preflight returns an error.
Auto-enable requires a finite configured timeout greater than zero.

Central lifecycle sampling uses `mcu.exc.state`; motion/feedback sampler
sources remain `axN.traj.setpos`, `axN.enc.actpos`, etc. The old experimental
per-axis PVs and PLC excitation aliases are removed. `SetAxisExcEnable`
remains a startup eligibility switch; old per-axis limit writes fail closed.
Normal configurations, PVT and sequencers do not require central opt-in.

The departing cyclic thread cancels owned excitation before releasing its
serialization lock. This is controller shutdown, not a running controlled
stop; normal operator Stop retains the native deceleration path. Axis teardown
detaches shared pointers. No hardware safety certification is implied by
these commissioning checks.

Validation includes the production generator and trapezoidal trajectory under
ASan/UBSan, production manager callbacks with hardware doubles, real-header
compilation of axis integration, and the existing motion regressions. Hardware
and a complete EPICS IOC build are separate validation gates.
