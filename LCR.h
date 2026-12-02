/*
 * PicoLCR
 *
 * Copyright (C) 2026 David Rock
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, version 3.
 *
 * See LICENSE for the complete license terms.
 */

// LCR.h
// ====================================================================
// LCR Instrument Interface
//
// This header defines the public interface for the LCR / Impedance
// Analyzer instrument.
//
// It contains:
//
//    Measurement data structures
//    Instrument configuration structures
//    Backend selection
//    Public API
//
// ====================================================================

#pragma once

#include <Arduino.h>

// Describes the validity of a completed LCR measurement.
enum LCRMeasurementStatus
{
  LCR_MEASUREMENT_VALID,
  LCR_MEASUREMENT_OL,
  LCR_MEASUREMENT_ERROR
};


// Results from a single impedance measurement.
//
// This structure represents one measurement at a single frequency.
// It is used by both single-frequency Measure operation and the
// frequency Sweep measurement backend.
struct MeasurementPoint
{
   uint32_t frequency;           // Measurement frequency (Hz)
   LCRMeasurementStatus status;  // valid/OL/error

   float vrmsRef;                // RMS voltage across reference resistor
   float vrmsDut;                // RMS voltage across DUT

   float phaseDeg;               // DUT phase angle (degrees)

   // Fundamental complex impedance.
   float impedance;              // |Z| magnitude (Ohms)
   float resistance;             // R = Re(Z) (Ohms)
   float reactance;              // X = Im(Z) (Ohms), signed

   // Series-equivalent model.
   float seriesResistance;       // Rs (Ohms); ESR for a capacitor
   float seriesCapacitance;      // Cs (Farads)
   float seriesInductance;       // Ls (Henries)

   // Parallel-equivalent model.
   float parallelResistance;     // Rp (Ohms)
   float parallelCapacitance;    // Cp (Farads)
   float parallelInductance;     // Lp (Henries)

   // Loss quantities.
   float q;                      // Quality factor
   float dissipation;            // Dissipation factor D = 1/Q
};


// Describes the signal quality observed on one ADC channel during an
// impedance capture. These values are used by autoranging to select the
// highest useful gain while preserving ADC headroom.
struct LCRChannelQuality
{
  float amplitude;
  uint16_t minimum;
  uint16_t maximum;
  bool saturated;
  bool headroomLimited;
};


// Describes both measurement channels from one impedance capture.
struct LCRCaptureQuality
{
  LCRChannelQuality current;
  LCRChannelQuality voltage;
};


// Classifies whether one hardware acquisition contains enough trustworthy
// information to be retained for calibration or characterization.
//
// The specific channel requirements depend on what is being measured, so the
// caller can independently require useful current and voltage signals.
enum LCRCaptureUsability
{
  LCR_CAPTURE_USABLE,
  LCR_CAPTURE_CURRENT_TOO_LOW,
  LCR_CAPTURE_VOLTAGE_TOO_LOW,
  LCR_CAPTURE_CURRENT_SATURATED,
  LCR_CAPTURE_VOLTAGE_SATURATED
};


// Stores the measurement data retained for one frequency-sweep point.
// This is intentionally smaller than MeasurementPoint so large sweeps can
// be retained in RAM without storing intermediate acquisition values.
struct SweepPoint
{
   uint32_t frequency;
   bool valid;

   float impedance;
   float phaseDeg;

   float resistance;
   float reactance;

   float seriesResistance;
   float seriesCapacitance;
   float seriesInductance;

   float parallelResistance;
   float parallelCapacitance;
   float parallelInductance;

   float q;
   float dissipation;
};


// Stores the minimum and maximum values used to scale one Sweep plot axis.
struct SweepPlotRange
{
  float minimum;
  float maximum;
};

// Defines the common engineering scale used by a Sweep plot axis.
// All numeric labels on the axis use the same multiplier and unit so
// individual tick labels can remain compact.
struct SweepAxisScale
{
  float divisor;
  const char *unit;
};

// Identifies which retained Sweep measurement is displayed on the Results
// graph. Changing the plot type does not require another acquisition because
// each SweepPoint already stores all supported result quantities.
enum LCRSweepPlotType
{
  LCR_SWEEP_PLOT_IMPEDANCE,
  LCR_SWEEP_PLOT_PHASE,
  LCR_SWEEP_PLOT_RESISTANCE,
  LCR_SWEEP_PLOT_REACTANCE,

  LCR_SWEEP_PLOT_RS,
  LCR_SWEEP_PLOT_RP,
  LCR_SWEEP_PLOT_Q,
  LCR_SWEEP_PLOT_D,

  LCR_SWEEP_PLOT_CS,
  LCR_SWEEP_PLOT_CP,
  LCR_SWEEP_PLOT_LS,
  LCR_SWEEP_PLOT_LP
};

extern LCRSweepPlotType lcrSweepPlotType;

// Tracks the currently inspected Sweep result.
// The cursor index identifies one retained SweepPoint; cursorActive controls
// whether the Results graph and status strip display the selected point.
extern bool lcrSweepCursorActive;
extern uint16_t lcrSweepCursorIndex;

// Maximum number of measurement points retained for one frequency sweep.
// This accommodates the current full-range 100 Hz-step linear sweep while
// bounding RAM usage for sweep-result storage.
constexpr uint16_t LCR_MAX_SWEEP_POINTS = 1200;
extern SweepPoint lcrSweepPoints[LCR_MAX_SWEEP_POINTS];
extern uint16_t lcrSweepPointCount;

// Selectable gain states provided by each MAX4052 PGA network.
enum LCRPGAGain
{
  LCR_PGA_GAIN_1,
  LCR_PGA_GAIN_5,
  LCR_PGA_GAIN_25,
  LCR_PGA_GAIN_101,
  LCR_PGA_GAIN_COUNT
};

// Measurement configuration.
//
// Defines the parameters required to perform a single measurement.
// This structure will expand as additional features such as averaging,
// autoranging, and sweep support are added.
struct MeasurementSettings
{
  uint32_t frequency;           // Test frequency (Hz)
  float feedbackResistance;     // Active TIA feedback resistance Rf (Ohms)
  bool autoRange;               // Automatically select the TIA feedback range

  // Automatically select voltage-path PGA gain. Current PGA remains manually
  // selected because no current-PGA autoranging algorithm exists yet.
  bool autoVoltagePga;

  // Independently selectable voltage and current measurement-path PGA gains.
  LCRPGAGain voltagePgaGain;
  LCRPGAGain currentPgaGain;
};

// Stores the active measurement configuration for the LCR analyzer.
// These settings are shared by measurement acquisition and UI controls
// such as the frequency and reference-resistor selectors.
extern MeasurementSettings lcrSettings;

// Stores the most recently acquired LCR measurement.
// Keeping the latest result as instrument state allows HOLD measurements
// to be restored after temporary selector screens are closed.
extern MeasurementPoint lcrMeasurement;


// Identifies how measurement frequencies are distributed during a sweep.
// LINEAR uses a fixed frequency step; LOG uses a logarithmic distribution.
enum LCRSweepMode
{
  LCR_SWEEP_LINEAR,
  LCR_SWEEP_LOG
};

// Stores the configuration used to perform an LCR frequency sweep.
// Linear sweeps use stepFrequency; logarithmic sweeps use pointsPerDecade.
struct SweepSettings
{
  uint32_t startFrequency;
  uint32_t stopFrequency;

  LCRSweepMode mode;

  uint32_t stepFrequency;
  uint16_t pointsPerDecade;
};

// Stores the active sweep configuration used by the LCR analyzer.
extern SweepSettings lcrSweepSettings;


// Stores the runtime state of an active LCR frequency sweep.
// Configuration remains in SweepSettings while this structure tracks
// progress and timing through the currently executing sweep.
struct SweepExecution
{
  uint32_t totalPoints;
  uint32_t currentPoint;
  uint32_t currentFrequency;

  uint32_t startTime;
  uint32_t lastPointTime;

  bool active;
};

extern SweepExecution lcrSweepExecution;


// Holds a numeric measurement formatted for display.
// The value and engineering unit are kept separate so the renderer can
// use different font sizes while treating them as one measurement.
struct LCRFormattedValue
{
  char value[16];
  char unit[8];
};


// LCR Web display functions
//
//

// Snapshot of the latest completed LCR measurement shared with the web task.
// Core 0 publishes completed measurements while Core 1 reads them for
// WebSocket transmission without interacting with the acquisition hardware.
struct LCRWebMeasurement
{
  uint32_t sequence;

  uint32_t frequency;

  // Measurement result status: VALID, OL, or ERROR.
  uint8_t status;

  // TIA feedback resistance used to calculate this Kelvin measurement.
  float feedbackResistance;

  float voltagePgaGain;
  float currentPgaGain;

  float impedance;
  float phaseDeg;

  float resistance;
  float reactance;

  float seriesResistance;
  float seriesCapacitance;
  float seriesInductance;

  float parallelResistance;
  float parallelCapacitance;
  float parallelInductance;

  float q;
  float dissipation;

  uint8_t measureState;
};

extern volatile LCRWebMeasurement lcrWebMeasurement;


// Publish one completed LCR measurement to the web-interface snapshot.
// The sequence counter allows Core 1 to detect when new measurement data
// is available for transmission to connected browser clients.
void publishLCRWebMeasurement(const MeasurementPoint &measurement,
                              const MeasurementSettings &settings);

// Snapshot of active Sweep progress shared with the web task.
struct LCRWebSweepProgress
{
  uint32_t sequence;
  uint32_t currentPoint;
  uint32_t totalPoints;
  uint32_t currentFrequency;
  uint32_t elapsedMs;
};

extern volatile LCRWebSweepProgress lcrWebSweepProgress;

// Snapshot of one completed Sweep result shared with the web task.
// Results are published one point at a time to avoid large WebSocket messages.
struct LCRWebSweepResult
{
  uint32_t sequence;
  uint16_t index;
  uint16_t pointCount;

  uint32_t frequency;
  bool valid;

  float impedance;
  float phaseDeg;

  float resistance;
  float reactance;

  float seriesResistance;
  float seriesCapacitance;
  float seriesInductance;

  float parallelResistance;
  float parallelCapacitance;
  float parallelInductance;

  float q;
  float dissipation;

  // True until Core 1 consumes this published result point.
  volatile bool pending;
};

extern volatile LCRWebSweepResult lcrWebSweepResult;

// Publish one retained Sweep result point for the web interface.
void publishLCRWebSweepResult(uint16_t index);

// Publish the current Sweep progress for the web interface.
void publishLCRWebSweepProgress();

// Carries one pending browser touch from Core 1 to the LCR task on Core 0.
// Coordinates use the same logical 320x240 space as the physical touchscreen.
struct LCRWebTouch
{
  volatile uint16_t x;
  volatile uint16_t y;
  volatile bool pending;
};

extern LCRWebTouch lcrWebTouch;


// Process a pending browser touch on Core 0 through the normal LCR UI path.
void processLCRWebTouch();

// Carries a pending browser instrument-mode request from Core 1 to Core 0.
struct LCRWebModeRequest
{
  volatile uint8_t mode;
  volatile bool pending;
};

extern LCRWebModeRequest lcrWebModeRequest;

// Process a pending browser instrument-mode request on Core 0.
void processLCRWebModeRequest();

// Snapshot of LCR front-panel navigation state shared with the web task.
// Core 1 uses this state to render the same active tab and selector as the TFT.
struct LCRWebUIState
{
  uint32_t sequence;

  uint8_t tab;
  uint8_t uiState;
  uint8_t measureState;
  uint8_t sweepState;
  uint8_t frequencyTarget;

  uint32_t measureFrequency;

  // Active TIA feedback resistance represented by the Range controls.
  float feedbackResistance;

  // True when the analyzer automatically selects the TIA feedback range.
  bool autoRange;

  // Active voltage/current measurement PGA gains.
  uint8_t voltagePgaGain;
  uint8_t currentPgaGain;

  // True when the voltage PGA is automatically selected.
  // Current PGA remains manual-only.
  bool autoVoltagePga;

  // Identifies which PGA is being edited by the shared PGA selector.
  uint8_t pgaTarget;

  // Active IPv4 address displayed by the Settings About screen.
  char networkIPAddress[16];

  // Sweep Setup configuration.
  uint32_t sweepStartFrequency;
  uint32_t sweepStopFrequency;
  uint8_t sweepMode;
  uint32_t sweepStepFrequency;
  uint16_t sweepPointsPerDecade;
  uint32_t sweepMeasurementCount;

  //
  // Calibration-screen state.
  //

  // User-entered resistance of the physical LOAD calibration standard.
  float calibrationLoadResistance;

  // Voltage-PGA characterization status and completed frequency anchors.
  bool pgaCharacterizationActive;
  bool pgaCharacterizationValid;
  uint8_t pgaCharacterizationProgress;

  // Open/Short/Load capture state and completed frequency anchors.
  uint8_t calibrationOpenState;
  uint8_t calibrationOpenProgress;

  uint8_t calibrationShortState;
  uint8_t calibrationShortProgress;

  uint8_t calibrationLoadState;
  uint8_t calibrationLoadProgress;

  // True when calculated O/S/L coefficients are available for measurement.
  bool runtimeCalibrationValid;

  //
  // Active NumberPad presentation state.
  //
  // The NumberPad remains authoritative for editing and validation. These
  // fields only allow the browser to mirror its current display.
  bool numberPadActive;

  char numberPadTitle[32];
  char numberPadUnits[16];
  char numberPadValue[32];

  bool numberPadAllowDecimal;

  // Identifies the quantity currently selected for the Sweep Results plot.
  uint8_t sweepPlotType;

  // Identifies the Sweep Results point currently selected by the cursor.
  bool sweepCursorActive;
  uint16_t sweepCursorIndex;
};

extern volatile LCRWebUIState lcrWebUIState;

// Publish the current LCR front-panel state for browser synchronization.
void publishLCRWebUIState();

//
// LCR tab displays
//
// enumberation of all the major LCR tabs
enum LCRTab
{
  LCR_TAB_MEASURE,
  LCR_TAB_SWEEP,
  LCR_TAB_CALIBRATION,
  LCR_TAB_SETTINGS
};

extern LCRTab lcrTab;


// Identifies the operating state of the LCR Measure tab.
// LIVE continuously acquires measurements while HOLD preserves the
// most recently acquired measurement on the display.
enum LCRMeasureState
{
  LCR_MEASURE_LIVE,
  LCR_MEASURE_HOLD
};

extern LCRMeasureState lcrMeasureState;


// Identifies the current operating state of the Sweep tab.
// A sweep begins in SETUP, transitions through RUNNING, and automatically
// displays RESULTS when acquisition is complete.
enum LCRSweepState
{
  LCR_SWEEP_SETUP,
  LCR_SWEEP_RUNNING,
  LCR_SWEEP_RESULTS
};

extern LCRSweepState lcrSweepState;


// Identifies the current LCR user-interface state.
// NORMAL displays the active analyzer tab, while selector states temporarily
// replace the tab content with a modal control.
enum LCRUIState
{
  LCR_UI_NORMAL,
  LCR_UI_FREQ_SELECT,
  LCR_UI_REF_SELECT,
  LCR_UI_SWEEP_MODE_SELECT,
  LCR_UI_SWEEP_STEP_SELECT,
  LCR_UI_SWEEP_DENSITY_SELECT,
  LCR_UI_SWEEP_PLOT_SELECT,
  LCR_UI_MORE_SELECT,
  LCR_UI_PGA_SELECT,
  LCR_UI_ABOUT
};

extern LCRUIState lcrUIState;

// Identifies which measurement PGA is being edited by the common
// PGA gain selector.
enum LCRPGATarget
{
  LCR_PGA_TARGET_CURRENT,
  LCR_PGA_TARGET_VOLTAGE
};

extern LCRPGATarget lcrPGATarget;

// Identifies which frequency setting is currently being edited.
// The common frequency selector uses this target to update either the
// Measure frequency or one of the Sweep frequency limits.
enum LCRFrequencyTarget
{
  LCR_FREQ_MEASURE,
  LCR_FREQ_SWEEP_START,
  LCR_FREQ_SWEEP_STOP
};

extern LCRFrequencyTarget lcrFrequencyTarget;

// Identifies which screen opened the shared feedback-range selector.
enum LCRRangeTarget
{
  LCR_RANGE_MEASURE,
  LCR_RANGE_SWEEP
};

extern LCRRangeTarget lcrRangeTarget;

// Defines a rectangular region of the LCR user interface
// The same geometry is used for both drawing and touch detection
struct LCRRect
{
  int16_t x;
  int16_t y;
  int16_t w;
  int16_t h;
};

// Maximum number of preset buttons supported by an LCR selector.
// Actual button counts are derived from their preset data tables.
constexpr uint8_t LCR_MAX_SELECTOR_BUTTONS = 122;


// Defines the major screen regions used by the LCR analyzer
// Common regions are shared by every tab, while measurement-specific
// regions subdivide the content area for the Measure display
struct LCRLayout
{
  LCRRect header;

  LCRRect backButton;

  LCRRect tabs;
  LCRRect tabButtons[4];

  // Measurement tab
  LCRRect content;
  // Content subdivisions
  LCRRect primary;
  LCRRect secondary;
  LCRRect impedance;
  LCRRect context;

  // Sweep setup tab
  LCRRect sweepSetupRows[6];
  LCRRect sweepModePresets[2];
  LCRRect sweepButton;
  LCRRect sweepProgress;
  LCRRect sweepCancelButton;
  LCRRect sweepResultsSetupButton;
  LCRRect sweepResultsSweepButton;

  // Sweep Results plot area.

  // Sweep Results control/status strip.
  // This provides a large touch target for selecting the plotted quantity
  // while keeping the graph itself available for cursor interaction.
  LCRRect sweepPlotControl;

  // This rectangle contains the graph itself, excluding axis labels and footer.
  LCRRect sweepPlot;

  // Settings tab
  LCRRect settingsRows[4];
  LCRRect rangeModeButtons[2];
  // Auto/Manual controls for voltage-PGA selection.
  LCRRect voltagePgaModeButtons[2];

  LCRRect footer;

  // Submenus
  LCRRect measureSoftKeys[4];

  // Softkey screen info
  LCRRect selector;
  LCRRect frequencyPresets[LCR_MAX_SELECTOR_BUTTONS];

  // Touch regions for the selectable TIA feedback ranges.
  LCRRect feedbackPresets[LCR_MAX_SELECTOR_BUTTONS];

  // More-menu entries.
  LCRRect morePresets[LCR_MAX_SELECTOR_BUTTONS];

  // Shared PGA gain-selector entries.
  LCRRect pgaPresets[LCR_MAX_SELECTOR_BUTTONS];

  LCRRect sweepStepPresets[LCR_MAX_SELECTOR_BUTTONS];
  LCRRect sweepDensityPresets[LCR_MAX_SELECTOR_BUTTONS];
  LCRRect sweepPlotPresets[LCR_MAX_SELECTOR_BUTTONS];
  LCRRect selectorCancel;
};

extern LCRLayout lcrLayout;


//
// screen geometry functions
//

// Calculate the common screen regions shared by every LCR analyzer tab.
void calculateLCRLayout();

// Calculate regions specific to the Measure tab.
void calculateMeasureLayout();

// Calculate interactive row geometry for the Sweep Setup screen.
void calculateSweepLayout();

// Calculate geometry shared by modal selector screens.
void calculateSelectorLayout();

// Calculate button geometry for the frequency selector.
void calculateFrequencySelectorLayout();

// Calculate button geometry for the reference-resistor selector.
void calculateReferenceSelectorLayout();

// Calculate button geometry for the Sweep-mode selector.
void calculateSweepModeSelectorLayout();

// Calculate button geometry for the linear Sweep-step selector.
void calculateSweepStepSelectorLayout();

// Calculate button geometry for the logarithmic Sweep-density selector.
void calculateSweepDensitySelectorLayout();

// Calculate button geometry for the Sweep Results plot selector.
void calculateSweepPlotSelectorLayout();

// Number of frequency anchors used by runtime Open/Short/Load calibration.
//
// The frequency table in LCR.ino must contain exactly this many entries.
constexpr uint8_t LCR_FREQUENCY_CALIBRATION_COUNT = 14;


// Measurement backend.
//
// Simulation mode allows development of the GUI and workflow before
// measurement hardware is available.
enum LCRBackend
{
  LCR_BACKEND_SIMULATION,
  LCR_BACKEND_HARDWARE
};

extern LCRBackend lcrBackend;

// Summary statistics for one channel of an interleaved ADC capture.
struct LCRCaptureStats
{
  uint16_t minimum;
  uint16_t maximum;
  float mean;
  uint16_t peakToPeak;
};


// Describes the ADC sampling configuration for one LCR measurement point.
// The plan is calculated from excitation frequency before DMA acquisition.
struct LCRCapturePlan
{
  uint32_t frequency;
  float aggregateSampleRate;
  float channelSampleRate;
  float samplesPerCycle;
  float adcClockDiv;
  uint16_t samplesPerChannel;

  uint32_t captureTimeUs;
  float measuredAggregateRate;
  float measuredChannelRate;
  float measuredSamplesPerCycle;
};

// Complex single-frequency result returned by the Goertzel processor.
struct LCRPhasor
{
  float re;
  float im;
};

// Holds the corrected measurement phasors used to characterize calibration
// standards before the V/I impedance division is performed.
struct LCRCalibrationPhasors
{
  LCRPhasor current;
  LCRPhasor voltage;
};

// Complex correction that converts one normalized V-PGA measurement into the
// common voltage-channel reference response at one frequency anchor.
struct LCRPGACorrection
{
  LCRPhasor correction;
  bool valid;
};

// Voltage PGA correction mapping between gains for corrections
enum LCRPGACorrectionPair
{
  LCR_PGA_PAIR_1_TO_5,
  LCR_PGA_PAIR_5_TO_25,
  LCR_PGA_PAIR_25_TO_101,
  LCR_PGA_PAIR_COUNT
};

// Identifies the physical standard being measured during runtime
// Open/Short/Load calibration.
//
// The selected standard also determines which measurement channel provides
// the stable phase reference during coherent phasor averaging.
enum LCRCalibrationStandard
{
  LCR_CAL_STANDARD_OPEN,
  LCR_CAL_STANDARD_SHORT,
  LCR_CAL_STANDARD_LOAD
};

// Describes the runtime state of one calibration-standard capture.
//
// EMPTY means no usable measurement is stored. CAPTURING is displayed while
// the coherent acquisition is running. VALID means the completed measurement
// may be used by the Open/Short/Load calibration solver.
enum LCRCalibrationCaptureState
{
  LCR_CAL_CAPTURE_EMPTY,
  LCR_CAL_CAPTURE_CAPTURING,
  LCR_CAL_CAPTURE_VALID,
  LCR_CAL_CAPTURE_ERROR
};

// Stores one raw Open/Short/Load calibration measurement at a specific
// frequency anchor.
//
// valid is kept per point so an interrupted or failed multi-frequency capture
// can never be mistaken for a complete calibration-standard dataset.
struct LCRCalibrationCapturePoint
{
  uint32_t frequency;
  LCRPhasor measurement;
  bool valid;
};

// Stores the complete frequency-dependent capture for one physical
// Open/Short/Load calibration standard.
//
// completedPoints provides live UI progress during the relatively long
// multi-frequency acquisition. The overall state becomes VALID only when
// every frequency point succeeds.
struct LCRCalibrationStandardCapture
{
  LCRCalibrationCaptureState state;
  uint8_t completedPoints;

  LCRCalibrationCapturePoint
    points[LCR_FREQUENCY_CALIBRATION_COUNT];
};

// Three complex coefficients describing one Open/Short/Load calibration.
//
// The measured complex ratio M is related to the actual DUT impedance Z by:
//
//              A * Z + B
//       M = ----------------
//              C * Z + 1
//
// Solving this relationship for the corrected DUT impedance gives:
//
//              B - M
//       Z = ----------------
//              M * C - A
//
// A, B, and C are determined from measured OPEN, SHORT, and known LOAD
// standards. Keeping all three coefficients complex allows one calibration
// model to correct systematic magnitude and phase errors together.
struct LCRCalibrationCoefficients
{
  LCRPhasor a;
  LCRPhasor b;
  LCRPhasor c;
};


// Defines one frequency anchor for the three-term complex calibration.
//
// Each anchor contains the A/B/C coefficients measured for the assembled
// instrument at that frequency. Coefficients at intermediate measurement
// frequencies can later be interpolated between adjacent anchors.
//
// These values characterize the individual instrument. Breadboard-derived
// coefficients must not be used as production-board calibration constants.
struct LCRFrequencyCalibration
{
  uint32_t frequency;
  LCRCalibrationCoefficients coefficients;
};

// Identifies a valid LCR instrument-calibration block in persistent storage.
// The version allows future firmware to reject calibration data whose layout
// is incompatible with the format expected by that firmware.
constexpr uint32_t LCR_CALIBRATION_MAGIC = 0x4C435243UL; // "LCRC"

// Version 3 stores the complete runtime LCR instrument calibration:
// voltage-PGA corrections, three-term O/S/L coefficients, and LOAD value.
constexpr uint16_t LCR_CALIBRATION_VERSION = 4;

// Header stored at the beginning of the persistent LCR calibration region.
//
// payloadSize records how many bytes of calibration data follow the header.
// checksum will allow corrupted calibration data to be rejected rather than
// silently applying invalid corrections to impedance measurements.
struct LCRCalibrationHeader
{
  uint32_t magic;
  uint16_t version;
  uint16_t payloadSize;
  uint32_t checksum;
};

// Complete persistent LCR calibration payload.
//
// In addition to the derived PGA and O/S/L calibration, retain the raw
// Open/Short/Load captures so any individual standard can be recaptured and
// the calibration recalculated without repeating the other standards.
struct LCRCalibrationPayload
{
  float loadResistance;

  LCRPGACorrection
    pgaPairCorrections[LCR_FREQUENCY_CALIBRATION_COUNT]
                      [LCR_PGA_PAIR_COUNT];

  LCRFrequencyCalibration
    runtimeCalibration[LCR_FREQUENCY_CALIBRATION_COUNT];

  LCRCalibrationStandardCapture openCapture;
  LCRCalibrationStandardCapture shortCapture;
  LCRCalibrationStandardCapture loadCapture;
};

//
// Public API
//

// Dispatch one logical 320x240 touch coordinate through the LCR user interface.
void handleLCRInputTouch(uint16_t x, uint16_t y);

// Perform one impedance measurement using the currently selected backend.
MeasurementPoint measureImpedance(const MeasurementSettings &settings);

// Acquire one physical LCR measurement and return complex DUT impedance
// together with the ADC signal quality used for autoranging.
// calPhasors is optional. When supplied by a calibration diagnostic, it
// receives the fully corrected I_MEAS and V_MEAS phasors immediately before
// impedance division. Normal measurements pass no pointer and are unchanged.
bool measureLCRHardwareImpedance(
  uint32_t frequency,
  float feedbackResistance,
  LCRPhasor &impedance,
  LCRCaptureQuality &quality,
  LCRCalibrationPhasors *calPhasors = nullptr);

// Reserve the full Sweep display sprite before networking can fragment heap.
bool reserveLCRSweepSprite();

// Reserve the Measure display sprite before networking can fragment heap.
bool reserveLCRMeasureSprite();

// Initialize the LCR instrument.
void initializeLCR();

// Initialize the AD9833 excitation generator used by the hardware backend.
void initializeLCRGenerator();

// Initialize the raw ADC/DMA capture hardware used by the LCR backend.
void initializeLCRCapture();

// Acquire one raw interleaved ADC0/ADC1 diagnostic record.
bool captureLCRRawTest(uint32_t frequency, LCRCapturePlan &plan);

// Print a small portion of the raw diagnostic record to Serial.
void printLCRRawTest(const LCRCapturePlan &plan);

// Print a capture rate output diagnostic to Serial
void printLCRCaptureRate(const LCRCapturePlan &plan);

// Process the latest raw capture through Goertzel and ADC channel de-skew.
void printLCRGoertzelTest(const LCRCapturePlan &plan);

// Run the ADC channel-match diagnostic across the LCR frequency range.
void runLCRChannelMatchTest();

// Compare ADC0 and ADC1 when both receive the same physical signal.
void printLCRChannelMatchTest(uint32_t frequency);

LCRCapturePlan calculateLCRCapturePlan(uint32_t frequency);

// Active network address published by the networking core for display
// on the LCR About screen.
extern volatile char lcrNetworkIPAddress[16];

// LCR analog-front-end control.

// Select the voltage-measurement PGA gain.
void setLCRVoltagePGAGain(LCRPGAGain gain);

// Select the current-measurement PGA gain.
void setLCRCurrentPGAGain(LCRPGAGain gain);


// Set the physical LCR excitation generator frequency.
void setLCRGeneratorFrequency(uint32_t frequency);

// Set the AD9833 frequency directly during initial hardware testing.
void testLCRGeneratorFrequency(uint32_t frequency);

// Scope touch guard used when returning from another instrument mode.
extern bool scopeWaitForTouchRelease;

// Enter / leave LCR instrument mode.
void enterLCRMode();
void exitLCRMode();

// Main LCR task.
// Called once each pass through loop() while in LCR mode.
void updateLCR();

// Draw the static LCR instrument user interface.
void drawLCRScreen();

// Update the dynamic Measure-tab fields from the latest measurement
void updateLCRDisplay(const MeasurementPoint &m,
                      const MeasurementSettings &settings);

// Format raw SI measurements into human-readable engineering units.
LCRFormattedValue formatCapacitance(float farads);
LCRFormattedValue formatInductance(float henries);
LCRFormattedValue formatImpedance(float ohms);
LCRFormattedValue formatFrequency(uint32_t frequencyHz);
