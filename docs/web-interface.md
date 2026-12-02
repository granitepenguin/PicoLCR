# Web Interface

## Services

Core 1 runs the Pico W networking interface:

- HTTP server: port 80
- WebSocket server: port 81
- mDNS name: `picow`
- main HTML at `/`
- browser UI JavaScript at `/webui.js`

Wi-Fi can operate in station mode or the compile-time access-point mode. After connection, Core 1 publishes the active IPv4 address for the TFT/Web About display.

## Page structure

The browser contains two major UI containers:

- inherited Scope controls/canvas;
- LCR 320x240 logical virtual front panel.

The LCR canvas is rendered at higher physical resolution for browser crispness while touch coordinates are normalized back to the logical TFT coordinate system.

The large JavaScript resource is served separately from the HTML. This keeps the template smaller and isolates runtime `%PLACEHOLDER%` expansion to the HTML document.

## HTTP template streaming

The HTML page is streamed in chunks rather than assembled as one large heap `String`. Runtime placeholders provide inherited Scope settings such as rate, ranges, trigger state, offsets, and generator values.

A zero-length placeholder value must **not** be passed to `server.sendContent("")`, because that operation terminates the chunked HTTP response. RC3 guards empty substitutions and reserves the empty send for the intentional end-of-response terminator.

## WebSocket LCR messages

Core 1 broadcasts JSON message families for:

- `lcr_measure` — completed measurement values;
- `lcr_ui` — front-panel state, settings, calibration state, NumberPad state, network IP, plot/cursor state;
- `lcr_sweep` — running sweep progress;
- sweep-result point messages used to build the browser Results plot.

The browser sends `sync` after WebSocket connection/reconnection, forcing current snapshots to be resent.

## Virtual front-panel parity

The browser mirrors the TFT rather than implementing a separate instrument model. It renders:

- Measure and selectors;
- Sweep Setup/Running/Results;
- Calibration and NumberPad;
- Settings and About;
- disabled/selected control states;
- active plot/cursor state.

Canvas touches are forwarded to Core 0 as logical 320x240 coordinates and pass through the same `handleLCRInputTouch()` path used by the physical FT6206 touchscreen.

## Core 0 / Core 1 snapshot protocol

Core 0 publishes completed snapshots by updating data fields and incrementing sequence last. Core 1:

1. reads sequence;
2. ignores an already-consumed sequence;
3. copies fields into a local non-volatile snapshot;
4. verifies sequence did not change during copy;
5. broadcasts the local snapshot.

Fixed-size character arrays (NumberPad strings and network IP) are copied explicitly and forced NUL-terminated.

## Capture isolation

`lcrCaptureWindowActive` prevents Core 1 network/WebSocket work from disturbing the timing-critical ADC/DMA record. If a capture remains active unexpectedly long, Core 1 emits periodic diagnostics. This isolation is deliberately limited to raw acquisition; networking resumes for processing/UI time.

## Scope/LCR switching

Binary Scope/FFT frames restore the Scope web container when Scope data resumes. LCR UI/measurement messages select the LCR container. Browser mode requests are handed to Core 0 so the firmware, not JavaScript, remains authoritative for instrument ownership.
