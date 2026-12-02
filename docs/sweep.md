# Sweep Engine

## States

The Sweep tab uses three states:

- `LCR_SWEEP_SETUP`
- `LCR_SWEEP_RUNNING`
- `LCR_SWEEP_RESULTS`

The UI and web snapshot publish the active state so TFT and browser render the same workflow.

## Configuration

`SweepSettings` includes:

- start frequency
- stop frequency
- linear/logarithmic mode
- linear step frequency
- logarithmic points per decade

The setup screen calculates the resulting measurement count before the sweep begins. Configuration validation prevents invalid start/stop/mode combinations.

RC3 supports up to `LCR_MAX_SWEEP_POINTS = 1200` retained points.

## Starting a sweep

`startLCRSweep()` validates the setup, initializes `SweepExecution`, clears/initializes retained result state, and moves the UI into RUNNING.

The hardware sweep uses the same `measureImpedance()` path as a single Measure acquisition, so autoranging, PGA behavior, calibration, and equivalent-model calculation remain consistent.

## Running

`updateLCRSweep()` advances acquisition without blocking the complete UI for the duration of the sweep. Each completed point is retained as a `SweepPoint` and published to the browser.

Progress includes:

- current point
- total points
- current frequency
- elapsed time

Cancel is available while running.

## Results

`finishLCRSweep()` transitions to RESULTS. The plot can display multiple quantities through `LCRSweepPlotType`, including impedance/model values retained in each point.

The plot code handles:

- automatic Y-range calculation;
- linear/log X placement according to sweep mode;
- grid and axis labels;
- a quantity-selection control strip;
- cursor inspection of retained points;
- Setup and Sweep actions after completion.

## Cursor

The Results cursor stores an active flag and retained-point index. TFT touches on the plot choose the nearest point; the browser receives the same cursor state so the selected point and readout stay synchronized.

## Web synchronization

Core 0 publishes sweep data through two channels:

- `LCRWebSweepProgress` for the active sweep;
- `LCRWebSweepResult` for retained result points.

The browser maintains its own array of received result points for local plotting, but Core 0 remains authoritative for sweep state, plot selection, and cursor state.
