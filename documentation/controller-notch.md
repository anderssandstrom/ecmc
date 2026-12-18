# Optional PID feedback notch

ECMC provides one optional second-order notch for a known, narrow mechanical
resonance. It is disabled by default. The filter is applied to the combined
P+I+D feedback correction; velocity feedforward is added afterwards and is not
filtered.

Configure all parameters atomically:

```text
Cfg.SetAxisCntrlNotch(axis, frequencyHz, Q, enable)
```

`frequencyHz` must be greater than zero and below the Nyquist frequency. `Q`
must be positive. Passing `enable=0` disables the filter; the frequency and Q
arguments are then ignored. Readback commands are
`GetAxisCntrlNotchFrequency(axis)`, `GetAxisCntrlNotchQ(axis)` and
`GetAxisCntrlNotchEnable(axis)`.

The implementation is a unity-DC-gain biquad. Enabling or resetting initializes
its delay state to the current feedback correction, avoiding a step for a
stationary axis. When the notch is disabled, the numerical controller path is
unchanged; the enabled-axis loop adds a configuration-generation check and an
enable check. Runtime reconfiguration uses a coherent lock-free handoff, so the
RT loop never observes a partly updated coefficient set.

Use the notch only after measuring a repeatable resonance. Recheck loop
stability, following error, output limits and the complete operating range on
hardware. A notch can reduce a narrow peak; it cannot repair loose mechanics,
sampling delay, saturation or an incorrectly tuned controller.
