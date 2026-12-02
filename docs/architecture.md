# Architecture

## System overview

PicoLCR combines the inherited two-channel Pico W oscilloscope with an LCR/impedance analyzer. The top-level firmware selects between `MODE_SCOPE` and `MODE_LCR`; the active instrument owns the display, touch workflow, and ADC configuration appropriate to that mode.

The RP2040 system clock is brought to 192 MHz during startup for the high-rate LCR ADC path. The display and FT6206 touch controller are initialized before the LCR display sprites are reserved, reducing the chance that later networking allocations prevent the large sweep/measurement buffers from being created.

## Core responsibilities

### Core 0 — instrument and acquisition

The normal Arduino `setup()` / `loop()` path owns:

- Scope acquisition and rendering.
- LCR mode entry/exit and measurement scheduling.
- AD9833 excitation control.
- ADC/DMA acquisition for LCR.
- Goertzel/phasor processing.
- Rref/TIA feedback selection and PGA control.
- calibration, sweep execution, TFT rendering, and touch dispatch.
- delayed EEPROM settings/calibration operations.

When `instrumentMode == MODE_LCR`, the main loop calls `updateLCR()` and returns without executing Scope acquisition.

### Core 1 — networking and browser UI

`WebTask.ino` implements `setup1()` / `loop1()` and owns:

- Wi-Fi station/AP startup.
- HTTP server on port 80.
- WebSocket server on port 81.
- `/webui.js` delivery.
- Scope web controls inherited from GoOscillo.
- LCR virtual-front-panel rendering and touch forwarding.
- forwarding Core 0 measurement, UI, sweep-progress, and sweep-result snapshots.

During the timing-critical raw LCR ADC/DMA capture window, Core 1 temporarily stops servicing the networking application. `lcrCaptureWindowActive` is the cross-core isolation flag; normal networking resumes immediately after the raw capture.

## Cross-core synchronization

LCR web data uses shared snapshot structures declared in `LCR.h`. Core 0 writes all fields first and increments a `sequence` field last. Core 1 copies a snapshot only when the sequence changes, then checks the sequence again after the copy. If the value changed during the copy, the snapshot is rejected and retried later.

This pattern is used for:

- `LCRWebMeasurement`
- `LCRWebUIState`
- `LCRWebSweepProgress`
- `LCRWebSweepResult`

Browser touches and browser instrument-mode requests travel in the opposite direction through small shared request structures and are consumed by Core 0.

## Instrument-mode ownership

Scope and LCR intentionally share GP26/ADC0 and GP27/ADC1. Entering LCR mode transfers ADC ownership to the LCR capture engine; leaving LCR restores the Scope ADC configuration. Rev G treats this sharing as intentional rather than a pin conflict.

The TFT and FT6206 remain common user-interface hardware. LCR draws a dedicated 320x240 front panel while Scope restores the inherited oscilloscope display.

## LCR subsystem decomposition

`LCR.ino` contains several cooperating layers:

1. **Hardware configuration** — DDS, ADC clock, DMA, GPIO range/PGA controls.
2. **Acquisition** — capture-plan calculation and interleaved ADC/DMA records.
3. **DSP** — channel statistics and Goertzel phasors.
4. **Measurement model** — hardware corrections, impedance, equivalent models.
5. **Autoranging/autogain** — Rref/TIA and voltage-PGA selection.
6. **Calibration** — V-PGA characterization and O/S/L correction.
7. **Sweep engine** — point scheduling, retention, plotting, cursor inspection.
8. **TFT UI** — tabs, selectors, calibration, settings, About, NumberPad.
9. **Web publication** — shared snapshots consumed by Core 1.

## Persistent state

Normal inherited settings use the existing EEPROM area. LCR calibration occupies a separate region beginning at address 256 so ordinary Scope/settings saves do not overwrite calibration data. The RC3 calibration payload uses magic `LCRC` and calibration version 4.
