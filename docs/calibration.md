# Calibration

## Overview

RC3 calibration has two layers:

1. **Voltage-PGA characterization** — measures effective gain/phase behavior across supported frequency anchors and PGA pairs.
2. **Open/Short/Load (O/S/L) calibration** — captures standards and solves complex correction coefficients used by runtime impedance measurements.

Calibration is integrated into the normal measurement path and is exposed on both TFT and Web UIs.

## Frequency anchors

`LCR_FREQUENCY_CALIBRATION_COUNT` is 14. Calibration capture, PGA characterization, and progress displays use these retained frequency anchors.

## Voltage-PGA characterization

`runLCRPGACharacterizationTest()` characterizes voltage-PGA correction data while preventing the correction table from being recursively applied to itself. State includes:

- active flag
- validity flag
- completed-anchor progress
- correction table indexed by frequency/gain pair

The Calibration UI exposes Capture/Cancel behavior and progress. A valid characterization is a prerequisite for a fully ready O/S/L save.

## O/S/L capture

The three standards are represented independently by `LCRCalibrationStandardCapture` objects. Each retains per-frequency complex capture data and a capture state. This allows one standard to be recaptured without destroying valid data for the other standards.

The LOAD standard has a user-editable resistance. Changing that resistance invalidates the retained LOAD captures because they belong to the previous known resistance.

Capture workflow:

1. user connects the requested standard;
2. Capture starts at the first calibration anchor;
3. each usable frequency point is retained;
4. progress is published immediately to TFT/Web;
5. invalid or too-similar standards are rejected;
6. completed standard state becomes valid.

`validateLCRCalibrationStandardSeparation()` and related helpers protect against accidentally capturing the same physical condition for multiple standards.

## Three-term coefficient solve

`solveLCRCalibrationAnchor()` calculates the complex correction for an individual frequency anchor from the retained Open, Short, and Load measurements. `calculateLCRCalibration()` builds the runtime table after all prerequisites are satisfied.

Runtime lookup uses:

- measurement frequency
- voltage-PGA gain
- selected feedback/range preset

`getLCRCalibration()` selects/interpolates the appropriate correction and `applyLCRCalibration()` transforms the raw impedance phasor.

## Persistence

LCR calibration is stored separately from normal inherited settings beginning at EEPROM address 256.

RC3 persistence identifiers:

```text
magic   = 0x4C435243  ("LCRC")
version = 4
```

The payload retains enough information to restore PGA characterization, raw O/S/L captures, and calculated runtime calibration. Versioning intentionally invalidates incompatible older payload layouts.

Key functions:

- `hasValidLCRCalibration()`
- `loadLCRCalibration()`
- `saveLCRCalibration()`
- `calculateLCRCalibration()`
- `clearLCRCalibrationStandard()`

## UI behavior

The Calibration screen provides:

- voltage-PGA characterization Capture/status/progress;
- OPEN Capture/status/progress;
- SHORT Capture/status/progress;
- LOAD resistance editor plus Capture/status/progress;
- Save/Saved action when prerequisites are ready.

The LOAD editor uses the shared `NumberPad` component. The NumberPad owns the complete display/touchscreen while active; acceptance commits the new value, while Cancel preserves the previous value.

## Runtime behavior without valid calibration

Calibration is no longer hidden behind a compile-time `LCR_ENABLE_CALIBRATION` switch. Runtime calibration lookup supplies identity behavior when no valid correction applies, so the measurement pipeline remains structurally consistent.
