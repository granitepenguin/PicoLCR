# TFT User Interface

## Common front panel

The LCR UI uses a logical 320x240 layout calculated into `LCRLayout`. Drawing and touch detection share the same rectangles so visible controls and active touch regions remain aligned.

Top-level tabs:

1. Measure
2. Sweep
3. Cal
4. Settings

The layout uses proportional constants for header/tab/footer height, selector spacing, plot margins, and measurement regions.

## Measure

Measure supports LIVE and HOLD states. The screen presents:

- primary impedance quantity;
- secondary equivalent-model quantity;
- resistance/reactance context;
- frequency, Rref, and PGA operating state;
- four soft keys for frequency/range/more/run-hold behavior.

The More menu provides current PGA, voltage PGA, and Scope navigation. Voltage PGA is disabled/greyed when automatic voltage-PGA selection owns that setting. Current PGA is manual-only in RC3.

## Selectors

A common selector framework is reused for:

- measurement/sweep frequency;
- Rref feedback range;
- More menu;
- current/voltage PGA;
- sweep mode;
- linear step;
- log density;
- sweep plot quantity.

Selectors share grid geometry, selected-state cyan highlighting, disabled-state rendering, and Exit/Cancel controls.

## Sweep

The Sweep tab changes presentation according to Setup, Running, and Results states. Running emphasizes progress and Cancel. Results provides a plot, plot-quantity selector, point cursor, Setup, and Sweep actions.

## Calibration

Calibration owns all non-tab touch coordinates while its normal screen is active because several controls extend beyond the generic content rectangle. During LOAD editing, NumberPad temporarily owns the complete display and touchscreen.

## NumberPad

`NumberPad.ino` is a reusable numeric editor independent of LCR semantics. The caller supplies:

- title
- units
- initial value
- minimum/maximum
- decimal precision
- decimal permission
- digit grouping

The initial value behaves as selected text: the first numeric entry replaces it. Backspace, Clear, Cancel, and OK operate on a private buffer; the caller receives a value only after validation and acceptance.

## Settings

Settings contains four rows:

- RRef Select Mode — Auto / Manual
- V-PGA Select Mode — Auto / Manual
- I-PGA Select Mode — Manual in RC3
- About — View

## About

The About page provides project/team credits, team mentor, GPLv3 identification, and the active network IP address. RC3 credits:

**Team**

- Pennelope Suazo
- Alexander Martin
- David Rock
- Traver Johnson
- Chris Wadsworth

**Team Mentor**

- John Clayton

The IP address is published by the networking core after Wi-Fi initialization and copied into a local buffer before TFT display.

## Touch dispatch

`handleLCRInputTouch()` dispatches in priority order:

1. active NumberPad;
2. top-level tabs;
3. modal selector/About states;
4. Calibration controls;
5. Settings controls;
6. Sweep running/results/setup controls;
7. Measure controls.

This prevents touches from falling through a modal screen into controls underneath it.

## Scope transition

Selecting Scope exits LCR, restores Scope ADC configuration, redraws the inherited Scope interface, and waits for the current touch to be released so the same physical press is not interpreted twice.
