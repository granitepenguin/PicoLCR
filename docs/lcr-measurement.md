# LCR Measurement Pipeline

## Measurement entry point

All LCR callers use `measureImpedance(const MeasurementSettings&)`. The selected backend is either simulation or hardware; RC3 defaults to `LCR_BACKEND_HARDWARE`.

The hardware path is implemented by `hardwareMeasurement()` and ultimately `measureLCRHardwareImpedance()`.

## Excitation and capture planning

`setLCRGeneratorFrequency()` programs the AD9833 only when the requested frequency changes. `calculateLCRCapturePlan()` determines the ADC timing and record length for the requested excitation frequency.

Important RC3 acquisition characteristics:

- RP2040 system/ADC operation is configured around a 192 MHz system clock.
- the LCR capture buffer contains interleaved voltage/current samples.
- the ADC path uses DMA for deterministic capture.
- a minimum validated ADC conversion period is enforced because shorter programmed periods were observed to run slower than requested.
- Core 1 networking is isolated only during the raw capture window.

## DSP and phasors

The capture engine calculates basic channel statistics and extracts the fundamental using a Goertzel calculation. RC3 can apply a Hann window; the code tracks its coherent gain when converting the phasor to amplitude.

Key helpers include:

- `calculateLCRCaptureStats()`
- `calculateLCRGoertzel()`
- `lcrPhasorAmplitude()`
- `magnitudeLCRPhasor()`
- `phaseLCRPhasor()`
- complex multiply/divide/rotate/subtract helpers

The hardware measurement path compensates the measured ADC phasors for analog-path scale, phase, and selected PGA state before forming impedance.

## Range and gain selection

### Rref / current TIA range

`feedbackPresets[]` defines four synchronized range states. Each contains a nominal value, measured physical resistance, effective resistance, and MAX4582 channel.

The measurement engine can change range to keep the current channel usable without saturation. The selected state changes both excitation-side Rref and current-side feedback because the two MAX4582 devices share control lines in Rev G hardware.

### Voltage PGA

Voltage PGA states are nominally 1x, 5x, 25x, and 101x. Normal RC3 operation supports automatic voltage-PGA selection; a compile-time forced-gain diagnostic remains available for hardware characterization.

Current PGA remains manually selected in RC3.

## Raw impedance and calibration

After the hardware path produces a complex impedance phasor, RC3 saves a copy as `rawImpedance`, obtains frequency/gain/range-specific calibration coefficients with `getLCRCalibration()`, and applies `applyLCRCalibration()`.

Calibration is part of the normal measurement path. When valid runtime calibration is unavailable, the calibration lookup supplies a mathematically transparent identity correction rather than requiring a separate compile-time calibration enable switch.

## Fundamental result

The corrected complex impedance is stored as:

- `resistance = Re(Z)`
- `reactance = Im(Z)`
- `impedance = |Z|`
- `phaseDeg = angle(Z)`

The sign of reactance distinguishes capacitive and inductive behavior.

## Equivalent models

`calculateLCREquivalentModel()` derives explicit series and parallel representations from the complex impedance:

- series resistance `Rs`
- series capacitance `Cs`
- series inductance `Ls`
- parallel resistance `Rp`
- parallel capacitance `Cp`
- parallel inductance `Lp`
- quality factor `Q`
- dissipation factor `D`

The UI selects the meaningful capacitance/inductance quantities according to the sign and magnitude of reactance rather than treating ESR or capacitance as independent primary measurements.

## Measurement validity

`MeasurementPoint.status` distinguishes valid measurements, overload/open-loop conditions, and errors. Capture-quality helpers classify signal amplitude/headroom and reject unusable captures during autoranging, calibration, and characterization.

## Diagnostics

Compile-time diagnostics retained in RC3 include:

- `LCR_CAPTURE_DEBUG` — verbose ADC/DMA and measurement diagnostics.
- `LCR_FORCE_V_PGA` — fixed voltage-PGA gain for analog characterization.
- `LCR_RUN_CHANNEL_MATCH_TEST` — one-shot direct ADC channel-match diagnostic requiring deliberate rewiring.
- `LCR_CALIBRATION_DEBUG` — calibration capture/storage/coefficient diagnostics.
