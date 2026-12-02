# PicoLCR Developer Documentation

**Firmware baseline:** `demo-day-RC3`  
**Hardware reference:** `PicoLCR Breadboard Prototype — Rev G` (2026-11-26)

This documentation describes the PicoLCR firmware and breadboard prototype at the Demo Day RC3 baseline. The firmware source is authoritative for implemented behavior. Rev G is authoritative for the current breadboard wiring, pin ownership, verification status, and hardware caveats where it explicitly supersedes earlier revisions.

## Documentation map

- [Build environment](build-environment.md) — Arduino-Pico setup, required libraries, TFT_eSPI configuration, and clean-install checklist.
- [Architecture](architecture.md) — instrument modes, RP2040 core responsibilities, shared state, and major data flows.
- [Hardware interface](hardware-interface.md) — Rev G analog signal chain, GPIO allocation, buses, ADC ownership, and hardware verification status.
- [LCR measurement](lcr-measurement.md) — acquisition planning, Goertzel extraction, range/gain selection, impedance, and equivalent models.
- [Calibration](calibration.md) — V-PGA characterization, Open/Short/Load calibration, persistence, validation, and runtime correction.
- [Sweep](sweep.md) — sweep configuration, acquisition state machine, retained points, plots, and cursor behavior.
- [User interface](user-interface.md) — TFT tabs, selectors, NumberPad, Settings/About, touch dispatch, and Scope/LCR transitions.
- [Web interface](web-interface.md) — Core 1 networking, HTTP/WebSocket design, virtual front panel, synchronization, and capture isolation.
- [Source reference](source-reference.md) — project files and major functions grouped by subsystem.

## Source precedence

1. `demo-day-RC3` source controls statements about firmware behavior.
2. Rev G section G5 controls current breadboard netlist and Pico pin allocation.
3. Earlier Rev A–F sections are historical/diagnostic context unless Rev G explicitly retains them.
4. Items marked `TO VERIFY`, `EXPERIMENTAL`, or otherwise unresolved remain unresolved here.

## Project lineage

PicoLCR is derived from `RaspberryPiPicoWTFTOscilloscope` and is distributed under GPLv3. See the repository `LICENSE` and `NOTICE` files for licensing and attribution. Third-party components retain their own licensing terms.

## Retained primary hardware reference

A copy of the supplied Rev G document is included as [hardware-reference-rev-g.md](hardware-reference-rev-g.md). The shorter hardware-interface document is a developer-oriented summary; use the retained Rev G document for detailed continuity values, revision history, troubleshooting measurements, and status-qualified netlists.
