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

// LCR.ino
//
// LCR Instrument
//
// This module implements the LCR / Impedance Analyzer instrument.
//
// Responsibilities:
//
//   Instrument initialization
//   Measurement backend selection
//   Measurement acquisition
//   Display updates
//   Instrument state management

#include "AD9833_Driver.h"
#include <hardware/adc.h>
#include <hardware/clocks.h>
#include <hardware/dma.h>

// ====================================================================
// LCR USER / HARDWARE CONFIGURATION
//
// Values in this section may need adjustment for hardware revisions,
// breadboard calibration, or measurement tuning.
// ====================================================================

// LCR excitation-generator hardware.
// The AD9833 uses SPI0 independently from the TFT display bus.
static const uint8_t AD9833_FSYNC_PIN = 3;  // GP3, physical pin 5
static const uint8_t AD9833_SCK_PIN   = 6;  // GP6, physical pin 9
static const uint8_t AD9833_DATA_PIN  = 7;  // GP7, physical pin 10

// MAX4582 TIA feedback-range control.
// These assignments match the PicoLCR production schematic.
static const uint8_t LCR_RANGE_SEL_A_PIN = 8;  // GP8, physical pin 11
static const uint8_t LCR_RANGE_SEL_B_PIN = 9;  // GP9, physical pin 12

// MAX4052 voltage/current PGA gain control.
// Each PGA has independent A/B address lines so the V_MEAS and I_MEAS
// channels can eventually be ranged independently.
static const uint8_t LCR_PGA_V_A_PIN = 18;  // GP18, physical pin 24
static const uint8_t LCR_PGA_V_B_PIN = 19;  // GP19, physical pin 25
static const uint8_t LCR_PGA_I_A_PIN = 20;  // GP20, physical pin 26
static const uint8_t LCR_PGA_I_B_PIN = 21;  // GP21, physical pin 27

// Raw dual-channel ADC capture used while integrating the LCR hardware.
// Samples alternate ADC0/ADC1 in one DMA-filled buffer.
static const uint8_t LCR_ADC_TOTAL_PIN = 26;  // GP26, physical pin 31
static const uint8_t LCR_ADC_DUT_PIN   = 27;  // GP27, physical pin 32
static const uint8_t LCR_ADC_CH_TOTAL  = 0;
static const uint8_t LCR_ADC_CH_DUT    = 1;

// ADC conditioning corrections.
//
// GP26 / I_MEAS:
//   V_ADC(ac) ~= -0.354 * V_PGA_I(ac)
//
// GP27 / V_MEAS:
//   V_ADC(ac) ~= -0.703 * V_PGA_V(ac)
//
// These restore each captured phasor to the corresponding PGA output.
constexpr float LCR_I_MEAS_CORRECTION = -2.826f;
constexpr float LCR_V_MEAS_CORRECTION = -1.422f;

// Analog front-end transfer parameters.
//
// OPA-OLD D:
//   DUT-LOW -> 21.9k -> TIA summing node.
//
// OPA-V A:
//   Measured resistor network gives approximately 0.982 differential gain.
constexpr float LCR_TIA_INPUT_RESISTANCE = 21900.0f;
constexpr float LCR_VOLTAGE_DIFF_GAIN = 0.982f;

// Autorange thresholds for normalized I_MEAS peak amplitude.
//
// Measurements below the lower threshold should move toward a larger TIA
// feedback resistance. Measurements above the upper threshold should move
// toward a smaller feedback resistance.
constexpr float LCR_AUTORANGE_LOW = 300.0f;

// Prefer a lower TIA range once the current signal is comfortably strong.
// This preserves ADC headroom and avoids using more analog gain than needed.
constexpr float LCR_AUTORANGE_TARGET_HIGH = 900.0f;

// Maximum raw I_MEAS phasor amplitude considered safe during TIA
// autoranging. Leave headroom below the nominal 12-bit ADC peak range.
constexpr float LCR_AUTORANGE_HIGH = 1800.0f;

// Minimum voltage-channel amplitude considered large enough to keep the
// current PGA gain. Below this level, autoranging tries the next higher gain
// to improve measurement stability and signal-to-noise ratio.
constexpr float LCR_V_AUTORANGE_LOW = 100.0f;

// Minimum current-channel amplitude considered a measurable DUT at the
// highest available TIA feedback range. Signals below this level are
// indistinguishable from an open circuit.
constexpr float LCR_OL_CURRENT_MIN = 10.0f;

// Minimum raw phasor amplitude accepted when a calibration operation requires
// meaningful information from the corresponding ADC channel.
//
// These are intentionally lower than the preferred autoranging targets.
// Calibration may average many captures, but signals below these limits are
// too close to the ADC/noise floor to contribute trustworthy phase data.
constexpr float LCR_CAL_CURRENT_MIN = 5.0f;
constexpr float LCR_CAL_VOLTAGE_MIN = 5.0f;

// Minimum raw ADC distance from either rail considered safe for increasing
// analog gain. Hard saturation remains 0/4095; this margin prevents the
// autoranger from deliberately operating immediately adjacent to a rail.
constexpr uint16_t LCR_ADC_HEADROOM_COUNTS = 200;

// Number of voltage-PGA gain states available to automatic gain selection.
//
// All four V-PGA ranges may be used. Autoranging evaluates the actual ADC
// amplitude and rail headroom at each measurement point, stepping down when
// the selected gain has insufficient headroom and stepping up when additional
// gain is useful.
//
// PGA characterization supplies the frequency-dependent complex correction
// needed to normalize measurements made with different voltage-PGA gains.
constexpr uint8_t LCR_V_PGA_AUTORANGE_GAIN_COUNT = 4;

// Component classification threshold used by both Measure and Sweep results.
// Phase angles within +/- this value are treated as predominantly resistive.
constexpr float LCR_COMPONENT_PHASE_THRESHOLD_DEG = 10.0f;

// Default Measure configuration.
constexpr uint32_t LCR_DEFAULT_MEASURE_FREQUENCY_HZ = 1000;
constexpr float LCR_DEFAULT_FEEDBACK_RESISTANCE_OHMS = 1023.71f;
constexpr bool LCR_DEFAULT_AUTORANGE = true;

// Default Sweep configuration.
constexpr uint32_t LCR_DEFAULT_SWEEP_START_HZ = 100;
constexpr uint32_t LCR_DEFAULT_SWEEP_STOP_HZ = 110000;
constexpr LCRSweepMode LCR_DEFAULT_SWEEP_MODE = LCR_SWEEP_LOG;
constexpr uint32_t LCR_DEFAULT_SWEEP_STEP_HZ = 1000;
constexpr uint16_t LCR_DEFAULT_SWEEP_POINTS_PER_DECADE = 10;

// Initial LCR acquisition parameters derived from the POC Normal profile.
static const uint16_t LCR_TARGET_SAMPLES_PER_CYCLE = 50;
static const uint16_t LCR_TARGET_CYCLES = 16;
static const uint16_t LCR_CAPTURE_MIN_SAMPLES = 512;
static const uint16_t LCR_CAPTURE_MAX_SAMPLES = 4000;
static const uint16_t LCR_MAX_POINT_MS = 20;

// Avoid sampling the excitation too close to the per-channel Nyquist
// frequency. Near 2 samples/cycle the round-robin Goertzel measurement
// develops a large deterministic artifact.
static const float LCR_NYQUIST_AVOID_SPC_LOW  = 1.90f;
static const float LCR_NYQUIST_AVOID_SPC_HIGH = 2.10f;

// When the normal plan lands in the avoidance region, deliberately move the
// tone farther above Nyquist by targeting 1.60 samples/cycle/channel.
static const float LCR_NYQUIST_SAFE_SPC = 1.60f;

// ====================================================================


// ====================================================================
// TIA Range Calibration
// ====================================================================

// Defines one selectable TIA feedback-resistance preset.
// The value represents the physical Rf installed or selected in the
// current-measurement feedback path.
struct FeedbackPreset
{
  const char *label;
  float nominalResistance;
  float physicalResistance;
  float effectiveResistance;
  uint8_t muxChannel;
};

// Defines the selectable TIA feedback ranges used by the Kelvin
// measurement frontend. Effective resistance values include calibration
// of the complete selected feedback path.
//
// Characterized resistance values for the current breadboard prototype.
// Production hardware should use values derived from the production
// component network and/or stored calibration data.
const FeedbackPreset feedbackPresets[] = {
  { "100 Ohm",  100.0f,    102.3f,   100.75f,  0 },
  { "1 kOhm",   1000.0f,   1001.0f,  1024.05f, 1 },
  { "10 kOhm",  10000.0f,  10120.0f, 10081.92f, 2 },
  { "100 kOhm", 100000.0f, 97900.0f, 99217.90f, 3 }
};

constexpr uint8_t FEEDBACK_PRESET_COUNT =
  sizeof(feedbackPresets) / sizeof(feedbackPresets[0]);

// LCR instrument calibration occupies a dedicated EEPROM region separate
// from normal user settings. The legacy Scope/settings block begins at
// EEPROM_START and currently occupies addresses 0-27.
//
// Keeping calibration separate prevents ordinary settings changes or resets
// from modifying instrument-specific calibration data.
constexpr int LCR_CAL_EEPROM_START = 256;

// ====================================================================


// ====================================================================
// Debug config options
// ====================================================================

// Enable verbose LCR ADC/DMA diagnostics.
// Set to 1 while debugging acquisition problems; 0 for normal operation.
#define LCR_CAPTURE_DEBUG 0

// Enable diagnostic output for the calibration system. This definition is
// kept in LCR.h because calibration diagnostics are used by both LCR.ino and
// the primary sketch during startup.
#define LCR_CALIBRATION_DEBUG 0

// Force a fixed voltage-PGA gain for analog hardware characterization.
// Set to 0 for normal automatic V-PGA operation.
#define LCR_FORCE_V_PGA 0

#if LCR_FORCE_V_PGA
constexpr LCRPGAGain LCR_FORCED_V_PGA_GAIN = LCR_PGA_GAIN_1;
#endif

// Run the one-shot ADC channel-match diagnostic when entering LCR mode.
// Both ADC measurement inputs must receive the same physical signal.
// To do this, it requires physically rewiring as below
// 
// normal OPA/current path ──X── GP26
// normal OPA/voltage path ──X── GP27
// 
// AD9833 OUT ─────────────── GP26
//                            |
//                            +──────── GP27
#define LCR_RUN_CHANNEL_MATCH_TEST 0

// ====================================================================



// Palette indexes used by 4-bit LCR sprites.
// These indexes map the existing UI colors into the sprite's 16-color table.
enum LCRSpriteColor
{
  LCR_SPRITE_BLACK = 0,
  LCR_SPRITE_WHITE,
  LCR_SPRITE_DARKGREY,
  LCR_SPRITE_LIGHTGREY,
  LCR_SPRITE_CYAN,
  LCR_SPRITE_GREEN,
  LCR_SPRITE_YELLOW,
  LCR_SPRITE_RED
};

// RGB565 palette shared by the 4-bit LCR display sprites.
const uint16_t lcrSpritePalette[16] = {
  TFT_BLACK,
  TFT_WHITE,
  TFT_DARKGREY,
  TFT_LIGHTGREY,
  TFT_CYAN,
  TFT_GREEN,
  TFT_YELLOW,
  TFT_RED,
  TFT_BLACK,
  TFT_BLACK,
  TFT_BLACK,
  TFT_BLACK,
  TFT_BLACK,
  TFT_BLACK,
  TFT_BLACK,
  TFT_BLACK
};


int lcrAdcDmaChannel = -1;
static bool lcrCaptureFailureDumped = false;

// flag for capture isolation
volatile bool lcrCaptureWindowActive = false;

static const uint16_t LCR_CAPTURE_BUFFER_SAMPLES =
  LCR_CAPTURE_MAX_SAMPLES * 2;

uint16_t lcrCaptureBuffer[LCR_CAPTURE_BUFFER_SAMPLES];

// Goertzel processing configuration carried over from the current POC.
static const float LCR_PHASOR_CONJ = 1.0f;
static const float LCR_HANN_COHERENT_GAIN = 0.5f;
static const bool LCR_USE_HANN_WINDOW = true;

// Minimum validated programmed ADC conversion period in clk_adc cycles.
// Shorter programmed periods silently ran slower during POC testing.
static const uint16_t LCR_ADC_MIN_PERIOD_CYCLES = 192;

// LCR uses the full 192 MHz system clock as clk_adc for higher-rate capture.
static const uint32_t LCR_ADC_CLK_DIV = 1;

// AD9833 excitation source for the LCR measurement hardware.
AD9833_Driver lcrDDS(AD9833_FSYNC_PIN);

// Runtime ADC clock used to calculate exact conversion timing and channel skew.
uint32_t lcrAdcClockHz = 0;
float lcrAdcMaxAggregateRate = 0.0f;

// Tracks the frequency currently programmed into the physical generator.
// Repeated measurements at the same frequency do not need to reprogram the DDS.
uint32_t lcrGeneratorFrequency = 0;

// screen locations for various output displays
constexpr int LABEL_X = 20;
constexpr int VALUE_X = 120;
constexpr int FREQ_Y  = 40;
constexpr int Z_Y     = 60;
constexpr int PHASE_Y = 80;
constexpr int R_Y     = 100;
constexpr int X_Y     = 120;

// Prevent PGA correction from being applied while the correction table itself
// is being characterized.
bool lcrPgaCharacterizationActive = false;

// True after the complete voltage-PGA characterization has successfully
// generated the correction table used by runtime measurement and O/S/L.
bool lcrPgaCharacterizationValid = false;

// Number of frequency anchors completed by the active V-PGA characterization.
uint8_t lcrPgaCharacterizationProgress = 0;

//
// LCR UI layout tuning
//
// These values control proportional spacing and sizing throughout the
// responsive LCR interface. Values are percentages of the applicable
// screen or layout region so the UI can adapt to different resolutions.
//

constexpr int16_t LCR_HEADER_HEIGHT_PERCENT = 10;
constexpr int16_t LCR_BACK_BUTTON_WIDTH_PERCENT = 22;
constexpr int16_t LCR_TAB_HEIGHT_PERCENT = 14;
constexpr int16_t LCR_FOOTER_HEIGHT_PERCENT = 12;

constexpr int16_t LCR_PRIMARY_HEIGHT_PERCENT = 37;
constexpr int16_t LCR_SECONDARY_HEIGHT_PERCENT = 25;
constexpr int16_t LCR_IMPEDANCE_HEIGHT_PERCENT = 20;

constexpr int16_t LCR_SELECTOR_MARGIN_PERCENT = 6;
constexpr int16_t LCR_SELECTOR_GAP_X_PERCENT = 4;
constexpr int16_t LCR_SELECTOR_GAP_Y_PERCENT = 6;

constexpr int16_t LCR_SELECTOR_TOP_PERCENT = 22;
constexpr int16_t LCR_SELECTOR_BOTTOM_GAP_PERCENT = 6;

constexpr int16_t LCR_SELECTOR_BUTTON_HEIGHT_PERCENT = 13;

constexpr int16_t LCR_SELECTOR_CANCEL_WIDTH_PERCENT = 35;
constexpr int16_t LCR_SELECTOR_CANCEL_HEIGHT_PERCENT = 16;
constexpr int16_t LCR_SELECTOR_CANCEL_BOTTOM_PERCENT = 5;

// Height of the Sweep Results plot-control strip as a percentage of the
// content region. The strip remains large enough to be an obvious touch target.
constexpr int16_t LCR_SWEEP_PLOT_CONTROL_PERCENT = 15;
// Sweep Results plot margins within the common content region.
// Space outside the plot rectangle is reserved for axis labels.
constexpr int16_t LCR_SWEEP_PLOT_LEFT_PERCENT   = 16;
constexpr int16_t LCR_SWEEP_PLOT_RIGHT_PERCENT  = 5;
constexpr int16_t LCR_SWEEP_PLOT_TOP_PERCENT    = 8;
constexpr int16_t LCR_SWEEP_PLOT_BOTTOM_PERCENT = 12;

// delay to give some breathing room for touch interface so it doesn't
// feel sluggish to use
constexpr uint32_t LCR_MEASURE_INTERVAL_MS = 100;

// Artificial interval between simulated Sweep measurements.
// This makes progress and Cancel behavior observable during development.
// Real hardware acquisition will determine its own measurement timing.
constexpr uint32_t LCR_SIM_SWEEP_POINT_INTERVAL_MS = 25;

// Controls the maximum refresh rate of dynamic LCR display values.
// Measurement acquisition may occur faster, but TFT updates are limited
// to reduce flicker and unnecessary SPI traffic.
constexpr uint32_t LCR_DISPLAY_INTERVAL_MS = 150;

// Stores the currently selected LCR analyzer tab
// Measure is always the default tab when entering the instrument
LCRTab lcrTab = LCR_TAB_MEASURE;

// Pick whether we are simulating our using real hardware
//LCRBackend lcrBackend = LCR_BACKEND_SIMULATION;
LCRBackend lcrBackend = LCR_BACKEND_HARDWARE;

// Indicates that the dynamic LCR display must be redrawn immediately.
// This is set whenever the analyzer is entered or its screen changes.
bool lcrDisplayDirty = true;

// Stores the calculated screen regions used by the LCR interface
LCRLayout lcrLayout;

// Stores the current operating state of the Measure tab.
// New LCR analyzer sessions begin in continuous LIVE measurement mode.
LCRMeasureState lcrMeasureState = LCR_MEASURE_LIVE;

// Stores the current Sweep-tab operating state.
// Entering the analyzer initializes Sweep in its configuration state.
LCRSweepState lcrSweepState = LCR_SWEEP_SETUP;

// Stores the quantity currently displayed on the Sweep Results graph.
// Impedance magnitude is the default Results view after startup.
LCRSweepPlotType lcrSweepPlotType = LCR_SWEEP_PLOT_IMPEDANCE;

// Stores the current Sweep Results inspection cursor.
// No point is selected when a new Results view is first displayed.
bool lcrSweepCursorActive = false;
uint16_t lcrSweepCursorIndex = 0;

// Identifies which setting will receive the next frequency selection.
// Measure frequency is the default target when entering the analyzer.
LCRFrequencyTarget lcrFrequencyTarget = LCR_FREQ_MEASURE;

// Measure is the default origin for the shared feedback-range selector.
LCRRangeTarget lcrRangeTarget = LCR_RANGE_MEASURE;

// Stores the current LCR user-interface state.
// The analyzer normally displays the active tab unless a selector is open.
LCRUIState lcrUIState = LCR_UI_NORMAL;

// The common PGA selector defaults to the current-measurement path.
LCRPGATarget lcrPGATarget = LCR_PGA_TARGET_CURRENT;

// Stores the active measurement configuration used by the LCR analyzer.
// UI controls modify these values and the measurement backend reads them
// whenever a new impedance measurement is requested.
MeasurementSettings lcrSettings = {
  LCR_DEFAULT_MEASURE_FREQUENCY_HZ,
  LCR_DEFAULT_FEEDBACK_RESISTANCE_OHMS,
  LCR_DEFAULT_AUTORANGE,
  true,            // Automatically select Voltage PGA gain
  LCR_PGA_GAIN_1,  // Voltage PGA gain
  LCR_PGA_GAIN_1   // Current PGA gain
};


// Stores the most recently acquired LCR measurement.
// LIVE updates this value continuously while HOLD preserves it for display.
MeasurementPoint lcrMeasurement = {};

// Stores the active LCR sweep configuration.
// Defaults provide a useful full-range log sweep while allowing the
// Sweep Setup screen to modify these values later.
SweepSettings lcrSweepSettings = {
  LCR_DEFAULT_SWEEP_START_HZ,
  LCR_DEFAULT_SWEEP_STOP_HZ,
  LCR_DEFAULT_SWEEP_MODE,
  LCR_DEFAULT_SWEEP_STEP_HZ,
  LCR_DEFAULT_SWEEP_POINTS_PER_DECADE
};

// Stores the results of the most recently completed or active sweep.
// The point count identifies how many entries currently contain valid data.
SweepPoint lcrSweepPoints[LCR_MAX_SWEEP_POINTS];

// Prevent the Scope touch used to enter LCR mode from also activating
// a control on the newly displayed LCR screen.
bool lcrWaitForTouchRelease = false;

uint16_t lcrSweepPointCount = 0;

// Index of the next completed Sweep point awaiting web publication.
uint16_t lcrWebSweepResultIndex = 0;

// True while completed Sweep results are being streamed to Core 1.
bool lcrWebSweepResultsActive = false;

// Tracks measurement details for sending to the web interface
volatile LCRWebMeasurement lcrWebMeasurement = {};

// Stores one pending browser touch until the LCR task on Core 0 consumes it.
LCRWebTouch lcrWebTouch = {};

LCRWebModeRequest lcrWebModeRequest = {};

// Stores the latest LCR navigation state for the browser front panel.
volatile LCRWebUIState lcrWebUIState = {};

// Stores the latest active Sweep progress for the web interface.
volatile LCRWebSweepProgress lcrWebSweepProgress = {};

// Holds the latest completed Sweep point published for Core 1.
volatile LCRWebSweepResult lcrWebSweepResult = {};

// Actual resistance of the user's LOAD calibration standard in ohms.
//
// This value is entered at runtime rather than assuming a nominal 10 kOhm
// standard. The calibration solver will use this as the known impedance of
// the LOAD standard.
float lcrCalibrationLoadResistance = 10000.0f;

// Runtime O/S/L calibration validity is defined with the calibration
// coefficient storage later in this file.
extern bool lcrRuntimeCalibrationValid;

// Runtime Open/Short/Load captures begin empty. Each becomes VALID only after
// its complete coherent acquisition succeeds.
LCRCalibrationStandardCapture lcrCalibrationOpen = { };

LCRCalibrationStandardCapture lcrCalibrationShort = { };

LCRCalibrationStandardCapture lcrCalibrationLoad = { };

// Feedback range used for runtime calibration.
//
// Begin with the 10 kOhm range used during development characterization.
// This is runtime state rather than a compile-time diagnostic selection.
int8_t lcrCalibrationFeedbackPreset = 2;

// True while the Calibration tab is using NumberPad to edit the LOAD
// standard. This distinguishes NumberPad completion from normal Cal-tab use.
bool lcrCalibrationEditingLoad = false;

// Frequency-dependent complex corrections for each V-PGA gain.
//
// Gain 1x is the base reference. Higher gains are characterized against an
// overlapping lower-gain measurement of the same DUT.
LCRPGACorrection lcrVoltagePgaCorrection
  [LCR_FREQUENCY_CALIBRATION_COUNT][LCR_PGA_GAIN_COUNT];

// Stores the frequency-dependent complex correction between each pair of
// adjacent V-PGA gains. Characterization populates an entry only when both
// gains produce usable measurements at that frequency anchor.
LCRPGACorrection lcrVoltagePgaPairCorrection
  [LCR_FREQUENCY_CALIBRATION_COUNT][LCR_PGA_PAIR_COUNT];

// Active IPv4 address supplied by Core 1 after network initialization.
volatile char lcrNetworkIPAddress[16] = "";

// Open the reusable NumberPad to edit the LOAD calibration resistance.
//
// A fresh configuration is constructed from the current LOAD value so
// Cancel preserves that value while OK can replace it.
void openLCRCalibrationLoadEditor()
{
  NumberPadConfig config = {
    "LOAD Resistance",
    "Ohm",
    lcrCalibrationLoadResistance,
    1.0f,
    10000000.0f,
    2,
    true,
    true
  };

  lcrCalibrationEditingLoad = true;
  openNumberPad(config);
}

// Publish one completed LCR measurement for the web interface.
//
// Core 0 calls this only after measurement processing is complete. The
// sequence number is updated last so Core 1 can use a changed sequence as
// the indication that the remaining snapshot fields contain new data.
void publishLCRWebMeasurement(const MeasurementPoint &measurement,
                              const MeasurementSettings &settings)
{
  lcrWebMeasurement.frequency = measurement.frequency;

  lcrWebMeasurement.status = static_cast<uint8_t>(measurement.status);

  // Publish the active TIA feedback resistance used for this measurement.
  lcrWebMeasurement.feedbackResistance = settings.feedbackResistance;

  lcrWebMeasurement.voltagePgaGain = getLCRPGAGainValue(settings.voltagePgaGain);
  lcrWebMeasurement.currentPgaGain = getLCRPGAGainValue(settings.currentPgaGain);

  lcrWebMeasurement.impedance = measurement.impedance;
  lcrWebMeasurement.phaseDeg = measurement.phaseDeg;
  lcrWebMeasurement.resistance = measurement.resistance;
  lcrWebMeasurement.reactance = measurement.reactance;

  lcrWebMeasurement.seriesResistance = measurement.seriesResistance;
  lcrWebMeasurement.seriesCapacitance = measurement.seriesCapacitance;
  lcrWebMeasurement.seriesInductance = measurement.seriesInductance;

  lcrWebMeasurement.parallelResistance = measurement.parallelResistance;
  lcrWebMeasurement.parallelCapacitance = measurement.parallelCapacitance;
  lcrWebMeasurement.parallelInductance = measurement.parallelInductance;

  lcrWebMeasurement.q = measurement.q;
  lcrWebMeasurement.dissipation = measurement.dissipation;

  lcrWebMeasurement.measureState = static_cast<uint8_t>(lcrMeasureState);

  //
  // Publish the completed snapshot last.
  //
  lcrWebMeasurement.sequence++;
}

// Publish the current LCR navigation and selector state for the web front
// panel. The sequence is updated last so Core 1 can detect a new snapshot.
void publishLCRWebUIState()
{
  lcrWebUIState.tab = static_cast<uint8_t>(lcrTab);
  lcrWebUIState.uiState = static_cast<uint8_t>(lcrUIState);
  lcrWebUIState.measureState = static_cast<uint8_t>(lcrMeasureState);
  lcrWebUIState.sweepState = static_cast<uint8_t>(lcrSweepState);
  lcrWebUIState.frequencyTarget = static_cast<uint8_t>(lcrFrequencyTarget);

  lcrWebUIState.measureFrequency = lcrSettings.frequency;

  // Publish the active TIA feedback resistance for the browser UI.
  lcrWebUIState.feedbackResistance = lcrSettings.feedbackResistance;

  // Publish whether Range is controlled automatically or manually.
  lcrWebUIState.autoRange = lcrSettings.autoRange;

  // Publish both independent PGA gain selections.
  lcrWebUIState.voltagePgaGain =
    static_cast<uint8_t>(lcrSettings.voltagePgaGain);

  lcrWebUIState.currentPgaGain =
    static_cast<uint8_t>(lcrSettings.currentPgaGain);

  // Publish whether voltage-PGA selection is automatic or manual.
  lcrWebUIState.autoVoltagePga =
    lcrSettings.autoVoltagePga;

  lcrWebUIState.pgaTarget =
    static_cast<uint8_t>(lcrPGATarget);

  //
  // Publish network information for the About screen.
  //

  for (uint8_t i = 0;
       i < sizeof(lcrWebUIState.networkIPAddress);
       i++) {

    lcrWebUIState.networkIPAddress[i] =
      lcrNetworkIPAddress[i];

    if (lcrNetworkIPAddress[i] == '\0')
      break;
  }

  lcrWebUIState.networkIPAddress[
    sizeof(lcrWebUIState.networkIPAddress) - 1
  ] = '\0';

  lcrWebUIState.sweepStartFrequency = lcrSweepSettings.startFrequency;
  lcrWebUIState.sweepStopFrequency = lcrSweepSettings.stopFrequency;
  lcrWebUIState.sweepMode = static_cast<uint8_t>(lcrSweepSettings.mode);
  lcrWebUIState.sweepStepFrequency = lcrSweepSettings.stepFrequency;
  lcrWebUIState.sweepPointsPerDecade = lcrSweepSettings.pointsPerDecade;

  // Keep the browser Results plot synchronized with the TFT selection.
  lcrWebUIState.sweepPlotType = static_cast<uint8_t>(lcrSweepPlotType);

  // Keep the browser Results cursor synchronized with the TFT.
  lcrWebUIState.sweepCursorActive = lcrSweepCursorActive;
  lcrWebUIState.sweepCursorIndex = lcrSweepCursorIndex;

  if (lcrSweepSettings.mode == LCR_SWEEP_LINEAR) {
    lcrWebUIState.sweepMeasurementCount =
      calculateLinearSweepPointCount(lcrSweepSettings);
  } else {
    lcrWebUIState.sweepMeasurementCount =
      calculateLogSweepPointCount(lcrSweepSettings);
  }

  //
  // Publish Calibration-screen state.
  //

  lcrWebUIState.calibrationLoadResistance =
    lcrCalibrationLoadResistance;

  lcrWebUIState.pgaCharacterizationActive =
    lcrPgaCharacterizationActive;

  lcrWebUIState.pgaCharacterizationValid =
    lcrPgaCharacterizationValid;

  lcrWebUIState.pgaCharacterizationProgress =
    lcrPgaCharacterizationProgress;

  lcrWebUIState.calibrationOpenState =
    static_cast<uint8_t>(lcrCalibrationOpen.state);

  lcrWebUIState.calibrationOpenProgress =
    lcrCalibrationOpen.completedPoints;

  lcrWebUIState.calibrationShortState =
    static_cast<uint8_t>(lcrCalibrationShort.state);

  lcrWebUIState.calibrationShortProgress =
    lcrCalibrationShort.completedPoints;

  lcrWebUIState.calibrationLoadState =
    static_cast<uint8_t>(lcrCalibrationLoad.state);

  lcrWebUIState.calibrationLoadProgress =
    lcrCalibrationLoad.completedPoints;

  lcrWebUIState.runtimeCalibrationValid =
    lcrRuntimeCalibrationValid;

  //
  // Publish active NumberPad presentation state.
  //

  NumberPadDisplayState numberPadState;
  getNumberPadDisplayState(numberPadState);

  lcrWebUIState.numberPadActive =
    numberPadState.active;

  for (uint8_t i = 0;
       i < sizeof(lcrWebUIState.numberPadTitle);
       i++) {
    lcrWebUIState.numberPadTitle[i] =
      numberPadState.title[i];
  }

  for (uint8_t i = 0;
       i < sizeof(lcrWebUIState.numberPadUnits);
       i++) {
    lcrWebUIState.numberPadUnits[i] =
      numberPadState.units[i];
  }

  for (uint8_t i = 0;
       i < sizeof(lcrWebUIState.numberPadValue);
       i++) {
    lcrWebUIState.numberPadValue[i] =
      numberPadState.value[i];
  }

  lcrWebUIState.numberPadAllowDecimal =
    numberPadState.allowDecimal;

  //
  // Publish the completed snapshot last.
  //
  lcrWebUIState.sequence++;
}


// Publish active Sweep progress for the web front panel.
// The sequence is updated last so Core 1 sees a completed snapshot.
void publishLCRWebSweepProgress()
{
  lcrWebSweepProgress.currentPoint = lcrSweepExecution.currentPoint;
  lcrWebSweepProgress.totalPoints = lcrSweepExecution.totalPoints;
  lcrWebSweepProgress.currentFrequency = lcrSweepExecution.currentFrequency;
  lcrWebSweepProgress.elapsedMs = millis() - lcrSweepExecution.startTime;

  lcrWebSweepProgress.sequence++;
}


// Publish one retained Sweep result point for Core 1.
// The sequence is updated last so the reader sees a complete snapshot.
void publishLCRWebSweepResult(uint16_t index)
{
  if (index >= lcrSweepPointCount)
    return;

  const SweepPoint &point = lcrSweepPoints[index];

  lcrWebSweepResult.index = index;
  lcrWebSweepResult.pointCount = lcrSweepPointCount;
  lcrWebSweepResult.frequency = point.frequency;
  lcrWebSweepResult.valid = point.valid;
  lcrWebSweepResult.impedance = point.impedance;
  lcrWebSweepResult.phaseDeg = point.phaseDeg;
  lcrWebSweepResult.resistance = point.resistance;
  lcrWebSweepResult.reactance = point.reactance;
  lcrWebSweepResult.seriesResistance = point.seriesResistance;
  lcrWebSweepResult.seriesCapacitance = point.seriesCapacitance;
  lcrWebSweepResult.seriesInductance = point.seriesInductance;

  lcrWebSweepResult.parallelResistance = point.parallelResistance;
  lcrWebSweepResult.parallelCapacitance = point.parallelCapacitance;
  lcrWebSweepResult.parallelInductance = point.parallelInductance;

  lcrWebSweepResult.q = point.q;
  lcrWebSweepResult.dissipation = point.dissipation;

  // Mark the completed point available before publishing its sequence.
  lcrWebSweepResult.pending = true;
  lcrWebSweepResult.sequence++;
}


// Publish completed Sweep results one point at a time.
// A new point is not published until Core 1 consumes the previous snapshot.
void updateLCRWebSweepResults()
{
  if (!lcrWebSweepResultsActive)
    return;

  if (lcrWebSweepResult.pending)
    return;

  // Stop after every retained point has been published.
  if (lcrWebSweepResultIndex >= lcrSweepPointCount) {
    lcrWebSweepResultsActive = false;
    return;
  }

  publishLCRWebSweepResult(lcrWebSweepResultIndex);
  lcrWebSweepResultIndex++;
}


// Tracks progress through the currently active frequency sweep.
// Timing fields support non-blocking acquisition and progress estimation.
SweepExecution lcrSweepExecution = {
  0,      // Total points
  0,      // Current point
  0,      // Current frequency
  0,      // Sweep start time
  0,      // Last point acquisition time
  false   // Active
};


// Off-screen drawing buffer used for dynamic LCR measurement fields.
// Rendering into RAM first allows the completed field to be transferred
// to the TFT at once, reducing visible erase/redraw flicker.
TFT_eSprite lcrValueSprite = TFT_eSprite(&display);

// Dynamic Sweep progress information is rendered through a sprite because
// direct TFT erase/redraw produces visible flicker during an active sweep.
// The completed progress area is composed in RAM and transferred at once.
TFT_eSprite lcrSweepSprite = TFT_eSprite(&display);

// Defines one selectable frequency preset.
// The label is used by the UI and the value is stored internally in Hz.
struct FrequencyPreset
{
  const char *label;
  uint32_t value;
};

// Defines all frequency presets available from the Measure screen.
// Adding or removing an entry automatically changes the selector button
// count, layout, drawing, and touch handling.
const FrequencyPreset frequencyPresets[] = {
  { "100 Hz",  100 },
  { "1 kHz",   1000 },
  { "5 kHz",   5000 },
  { "10 kHz",  10000 },
  { "20 kHz",  20000 },
  { "50 kHz",  50000 },
  { "100 kHz", 100000 },
  { "110 kHz", 110000 }
};

constexpr uint8_t FREQUENCY_PRESET_COUNT =
  sizeof(frequencyPresets) / sizeof(frequencyPresets[0]);


// Defines one selectable linear Sweep step.
// The label is displayed by the UI while the value is stored in Hz.
struct SweepStepPreset
{
  const char *label;
  uint32_t value;
};

// Defines all available linear Sweep step sizes.
// Adding or removing entries automatically changes selector layout,
// drawing, and touch handling.
const SweepStepPreset sweepStepPresets[] = {
  { "100 Hz", 100 },
  { "1 kHz", 1000 },
  { "10 kHz", 10000 }
};

constexpr uint8_t SWEEP_STEP_PRESET_COUNT =
  sizeof(sweepStepPresets) / sizeof(sweepStepPresets[0]);


// Defines one selectable logarithmic Sweep measurement density.
struct SweepDensityPreset
{
  const char *label;
  uint16_t value;
};

// Defines all available logarithmic Sweep densities in points per decade.
const SweepDensityPreset sweepDensityPresets[] = {
  { "10", 10 },
  { "20", 20 },
  { "50", 50 }
};

constexpr uint8_t SWEEP_DENSITY_PRESET_COUNT =
  sizeof(sweepDensityPresets) / sizeof(sweepDensityPresets[0]);

// Defines one selectable Sweep Results plot quantity.
struct SweepPlotPreset
{
  const char *label;
  LCRSweepPlotType type;
};

// Available quantities that can be displayed from retained Sweep results.
// Adding another stored quantity later only requires extending this table
// and teaching the plot-value helpers how to retrieve and scale it.
// Available Sweep plots are ordered to match the 4-column selector grid.
const SweepPlotPreset sweepPlotPresets[] = {
  { "|Z|",   LCR_SWEEP_PLOT_IMPEDANCE  },
  { "Phase", LCR_SWEEP_PLOT_PHASE      },
  { "R",     LCR_SWEEP_PLOT_RESISTANCE },
  { "X",     LCR_SWEEP_PLOT_REACTANCE  },

  { "Rs",    LCR_SWEEP_PLOT_RS         },
  { "Rp",    LCR_SWEEP_PLOT_RP         },
  { "Q",     LCR_SWEEP_PLOT_Q          },
  { "D",     LCR_SWEEP_PLOT_D          },

  { "Cs",    LCR_SWEEP_PLOT_CS         },
  { "Cp",    LCR_SWEEP_PLOT_CP         },
  { "Ls",    LCR_SWEEP_PLOT_LS         },
  { "Lp",    LCR_SWEEP_PLOT_LP         }
};

constexpr uint8_t SWEEP_PLOT_PRESET_COUNT =
  sizeof(sweepPlotPresets) /
  sizeof(sweepPlotPresets[0]);

// Convert a complete impedance measurement into the compact representation
// retained by the Sweep engine. Acquisition-specific values that are not
// required for Sweep plots are intentionally discarded.
SweepPoint makeSweepPoint(const MeasurementPoint &measurement)
{
  SweepPoint point;

  point.frequency = measurement.frequency;
  point.valid = measurement.status == LCR_MEASUREMENT_VALID;
  point.impedance = measurement.impedance;
  point.phaseDeg = measurement.phaseDeg;
  point.resistance = measurement.resistance;
  point.reactance = measurement.reactance;
  point.seriesResistance = measurement.seriesResistance;
  point.seriesCapacitance = measurement.seriesCapacitance;
  point.seriesInductance = measurement.seriesInductance;

  point.parallelResistance = measurement.parallelResistance;
  point.parallelCapacitance = measurement.parallelCapacitance;
  point.parallelInductance = measurement.parallelInductance;

  point.q = measurement.q;
  point.dissipation = measurement.dissipation;

  return point;
}


// Return the stored Sweep value for the currently selected plot quantity.
float getLCRSweepPlotValue(const SweepPoint &point)
{
  switch (lcrSweepPlotType) {
    case LCR_SWEEP_PLOT_PHASE:
      return point.phaseDeg;

    case LCR_SWEEP_PLOT_RESISTANCE:
      return point.resistance;

    case LCR_SWEEP_PLOT_REACTANCE:
      return point.reactance;

    case LCR_SWEEP_PLOT_RS:
      return point.seriesResistance;

    case LCR_SWEEP_PLOT_RP:
      return point.parallelResistance;

    case LCR_SWEEP_PLOT_Q:
      return point.q;

    case LCR_SWEEP_PLOT_D:
      return point.dissipation;

    case LCR_SWEEP_PLOT_CS:
      return point.seriesCapacitance;

    case LCR_SWEEP_PLOT_CP:
      return point.parallelCapacitance;

    case LCR_SWEEP_PLOT_LS:
      return point.seriesInductance;

    case LCR_SWEEP_PLOT_LP:
      return point.parallelInductance;

    case LCR_SWEEP_PLOT_IMPEDANCE:
    default:
      return point.impedance;
  }
}


// Find the minimum and maximum values for the currently selected Sweep plot.
// A zero-height range is expanded so constant measurements still produce
// a usable vertical scale.
SweepPlotRange findLCRSweepPlotRange()
{
  SweepPlotRange range = { 0.0f, 1.0f };

  if (lcrSweepPointCount == 0)
    return range;

  bool haveValidPoint = false;

  for (uint16_t i = 0; i < lcrSweepPointCount; i++) {
    if (!lcrSweepPoints[i].valid)
      continue;

    float value = getLCRSweepPlotValue(lcrSweepPoints[i]);

    if (!haveValidPoint) {
      range.minimum = value;
      range.maximum = value;
      haveValidPoint = true;
      continue;
    }

    if (value < range.minimum)
      range.minimum = value;

    if (value > range.maximum)
      range.maximum = value;
  }

  // If the entire sweep failed, leave the safe default range of 0..1.
  if (!haveValidPoint)
    return range;

  float span = range.maximum - range.minimum;

  if (span <= 0.0f) {
    float padding = fabsf(range.maximum) * 0.05f;

    if (padding < 0.01f)
      padding = 0.01f;

    range.minimum -= padding;
    range.maximum += padding;
  }

  return range;
}


// Expand a Sweep plot range slightly beyond the measured values.
// Padding prevents the highest and lowest samples from being drawn directly
// against the graph border while preserving signed quantities such as X.
SweepPlotRange padLCRSweepPlotRange(SweepPlotRange range)
{
  float span = range.maximum - range.minimum;

  if (span <= 0.0f)
    return range;

  float padding = span * 0.08f;

  range.minimum -= padding;
  range.maximum += padding;

  // Only phase, R, and X can meaningfully cross zero in the current model.
  if ((lcrSweepPlotType == LCR_SWEEP_PLOT_IMPEDANCE ||
       lcrSweepPlotType == LCR_SWEEP_PLOT_RS ||
       lcrSweepPlotType == LCR_SWEEP_PLOT_RP ||
       lcrSweepPlotType == LCR_SWEEP_PLOT_Q ||
       lcrSweepPlotType == LCR_SWEEP_PLOT_D ||
       lcrSweepPlotType == LCR_SWEEP_PLOT_CS ||
       lcrSweepPlotType == LCR_SWEEP_PLOT_CP ||
       lcrSweepPlotType == LCR_SWEEP_PLOT_LS ||
       lcrSweepPlotType == LCR_SWEEP_PLOT_LP) &&
      range.minimum < 0.0f) {

    range.minimum = 0.0f;
  }

  return range;
}


// Select the engineering scale and unit appropriate for the active Sweep plot.
// Resistance-like quantities use Ohm engineering prefixes, while Phase and Q
// use their natural units without additional scaling.
SweepAxisScale getLCRSweepAxisScale(const SweepPlotRange &range)
{
  switch (lcrSweepPlotType) {
    case LCR_SWEEP_PLOT_CS:
    case LCR_SWEEP_PLOT_CP: {
      float largest =
        max(fabsf(range.minimum), fabsf(range.maximum));

      if (largest < 1.0e-9f)
        return { 1.0e-12f, "pF" };

      if (largest < 1.0e-6f)
        return { 1.0e-9f, "nF" };

      if (largest < 1.0e-3f)
        return { 1.0e-6f, "uF" };

      return { 1.0f, "F" };
    }

    case LCR_SWEEP_PLOT_LS:
    case LCR_SWEEP_PLOT_LP: {
      float largest =
        max(fabsf(range.minimum), fabsf(range.maximum));

      if (largest < 1.0e-6f)
        return { 1.0e-9f, "nH" };

      if (largest < 1.0e-3f)
        return { 1.0e-6f, "uH" };

      if (largest < 1.0f)
        return { 1.0e-3f, "mH" };

      return { 1.0f, "H" };
    }

    case LCR_SWEEP_PLOT_PHASE:
      return { 1.0f, "deg" };

    case LCR_SWEEP_PLOT_Q:
    case LCR_SWEEP_PLOT_D:
      return { 1.0f, "" };

    case LCR_SWEEP_PLOT_IMPEDANCE:
    case LCR_SWEEP_PLOT_RESISTANCE:
    case LCR_SWEEP_PLOT_REACTANCE:
    case LCR_SWEEP_PLOT_RS:
    case LCR_SWEEP_PLOT_RP:
    default:
      break;
  }

  float largest = max(fabsf(range.minimum), fabsf(range.maximum));

  if (largest >= 1000000.0f)
    return { 1000000.0f, "MOhm" };

  if (largest >= 1000.0f)
    return { 1000.0f, "kOhm" };

  return { 1.0f, "Ohm" };
}


// Format one Sweep-axis numeric value compactly.
// Precision decreases as the displayed number becomes larger so labels
// remain short enough for the limited graph margin.
void formatLCRSweepAxisNumber(char *buffer,
                              size_t bufferSize,
                              float value)
{
  float magnitude = fabsf(value);

  if (magnitude >= 100.0f) {
    snprintf(
      buffer,
      bufferSize,
      "%.0f",
      value
    );
  } else if (magnitude >= 10.0f) {
    snprintf(
      buffer,
      bufferSize,
      "%.1f",
      value
    );
  } else {
    snprintf(
      buffer,
      bufferSize,
      "%.2f",
      value
    );
  }
}


// Format the selected Sweep cursor value using the engineering scale currently
// displayed on the Y axis.
void formatLCRSweepCursorValue(char *buffer, size_t bufferSize,
                               float value, const SweepAxisScale &scale)
{
  char number[16];

  formatLCRSweepAxisNumber(number, sizeof(number), value / scale.divisor);

  if (strlen(scale.unit) > 0)
    snprintf(buffer, bufferSize, "%s%s", number, scale.unit);
  else
    snprintf(buffer, bufferSize, "%s", number);
}


// Convert a Sweep frequency into an X coordinate within the Results plot.
// Linear sweeps use linear frequency spacing, while logarithmic sweeps use
// logarithmic spacing so the displayed axis matches the acquisition mode.
int16_t calculateLCRSweepPlotX(uint32_t frequency)
{
  const LCRRect &plot = lcrLayout.sweepPlot;
  uint32_t start = lcrSweepSettings.startFrequency;
  uint32_t stop = lcrSweepSettings.stopFrequency;

  if (stop <= start)
    return plot.x;

  float position;

  if (lcrSweepSettings.mode == LCR_SWEEP_LOG) {

    if (frequency == 0 || start == 0)
      return plot.x;

    float logStart = log10f(static_cast<float>(start));
    float logStop = log10f(static_cast<float>(stop));
    float logFrequency = log10f(static_cast<float>(frequency));

    position = (logFrequency - logStart) / (logStop - logStart);
  } else {
    position =
      static_cast<float>(frequency - start) /
      static_cast<float>(stop - start);
  }

  position = constrain(position, 0.0f, 1.0f);

  return
    plot.x +
    static_cast<int16_t>(
      position * (plot.w - 1)
    );
}


// Find the retained SweepPoint whose plotted X coordinate is closest to the
// requested screen position. This automatically follows Linear or Log spacing
// because it uses the same X-coordinate calculation as the displayed trace.
uint16_t findNearestLCRSweepPoint(int16_t touchX)
{
  if (lcrSweepPointCount == 0)
    return 0;

  uint16_t nearestIndex = 0;
  int32_t nearestDistance = INT32_MAX;

  for (uint16_t i = 0; i < lcrSweepPointCount; i++) {
    int16_t pointX = calculateLCRSweepPlotX(lcrSweepPoints[i].frequency);
    int32_t distance = abs(static_cast<int32_t>(touchX) - pointX);

    if (distance < nearestDistance) {
      nearestDistance = distance;
      nearestIndex = i;
    }
  }

  return nearestIndex;
}


// Convert the selected Sweep value into a Y coordinate within the Results
// plot. Higher values appear toward the top of the TFT coordinate system.
int16_t calculateLCRSweepPlotY(float value, const SweepPlotRange &range)
{
  const LCRRect &plot = lcrLayout.sweepPlot;
  float span = range.maximum - range.minimum;

  if (span <= 0.0f)
    return plot.y + plot.h / 2;

  float position = (value - range.minimum) / span;
  position = constrain(position, 0.0f, 1.0f);

  return plot.y + plot.h - 1 -
         static_cast<int16_t>(position * (plot.h - 1));
}


// Return the short display label associated with the currently selected
// Sweep Results quantity.
const char *getLCRSweepPlotLabel()
{
  for (uint8_t i = 0;
       i < SWEEP_PLOT_PRESET_COUNT;
       i++) {
    if (sweepPlotPresets[i].type == lcrSweepPlotType) {
      return sweepPlotPresets[i].label;
    }
  }

  return "|Z|";
}


// Return the drawing and touch region for one Calibration-screen control.
//
// Capture is also used for recapture. This keeps every calibration operation
// in one consistent button column and leaves Save isolated at the lower left.
LCRRect getLCRCalibrationButton(uint8_t index)
{
  const LCRRect &c = lcrLayout.content;
  constexpr int16_t CAL_Y_OFFSET = 4;

  constexpr int16_t CAPTURE_X = 220;
  constexpr int16_t CAPTURE_W = 92;

  constexpr int16_t BUTTON_H = 25;

  int16_t x;
  int16_t y;
  int16_t w;

  switch (index) {
    case 0:  // LOAD standard resistance value
      x = c.x + 48;
      y = c.y + CAL_Y_OFFSET + 134;
      w = 90;
      break;

    case 1:  // V-PGA Characterize Capture
      x = c.x + CAPTURE_X;
      y = c.y + CAL_Y_OFFSET + 2;
      w = CAPTURE_W;
      break;

    case 2:  // OPEN Capture
      x = c.x + CAPTURE_X;
      y = c.y + CAL_Y_OFFSET + 59;
      w = CAPTURE_W;
      break;

    case 3:  // SHORT Capture
      x = c.x + CAPTURE_X;
      y = c.y + CAL_Y_OFFSET + 97;
      w = CAPTURE_W;
      break;

    case 4:  // LOAD Capture
      x = c.x + CAPTURE_X;
      y = c.y + CAL_Y_OFFSET + 135;
      w = CAPTURE_W;
      break;

    default: // Save
      x = c.x + 8;
      y = c.y + CAL_Y_OFFSET + 178;
      w = 92;
      break;
  }

  LCRRect rect = {
    x,
    y,
    w,
    BUTTON_H
  };

  return rect;
}


// Draw the Sweep Results plot-control/status strip.
// Without a cursor it identifies the selected plot quantity. When a point is
// selected it also displays that point's frequency and measured plot value.
void drawLCRSweepPlotControl()
{
  const LCRRect &control = lcrLayout.sweepPlotControl;

  display.fillRect(control.x, control.y, control.w, control.h, BGCOLOR);
  display.drawRect(control.x, control.y, control.w, control.h, GRIDCOLOR);

  display.setTextSize(1);
  display.setTextColor(TXTCOLOR, BGCOLOR);

  char label[64];

  if (lcrSweepCursorActive &&
      lcrSweepCursorIndex < lcrSweepPointCount) {

    const SweepPoint &point = lcrSweepPoints[lcrSweepCursorIndex];

    SweepPlotRange range = findLCRSweepPlotRange();
    range = padLCRSweepPlotRange(range);

    SweepAxisScale scale = getLCRSweepAxisScale(range);

    LCRFormattedValue frequency = formatFrequency(point.frequency);

    char value[20];

    if (point.valid) {
      formatLCRSweepCursorValue(
        value,
        sizeof(value),
        getLCRSweepPlotValue(point),
        scale
      );
    }
    else {
      snprintf(
        value,
        sizeof(value),
        "NO DATA"
      );
    }

    snprintf(
      label,
      sizeof(label),
      "%s   %s%s   %s",
      getLCRSweepPlotLabel(),
      frequency.value,
      frequency.unit,
      value
    );
  } else {
    snprintf(label, sizeof(label), "Plot: %s", getLCRSweepPlotLabel());
  }

  display.setCursor( control.x + 8, control.y + (control.h - 8) / 2);

  display.print(label);

  // Down-arrow indicator shows that this strip remains selectable even when
  // cursor information is being displayed.
  const int16_t arrowX = control.x + control.w - 12;
  const int16_t arrowY = control.y + control.h / 2 - 1;

  display.drawLine( arrowX - 3, arrowY - 2, arrowX, arrowY + 1, TXTCOLOR);
  display.drawLine( arrowX, arrowY + 1, arrowX + 3, arrowY - 2, TXTCOLOR);
}


// Draw compact labels around the Sweep impedance plot.
// The Y axis uses one common engineering scale so numeric labels remain
// short while the axis title identifies their shared impedance unit.
void drawLCRSweepPlotLabels(const SweepPlotRange &range)
{
  const LCRRect &plot = lcrLayout.sweepPlot;
  char label[24];

  display.setTextSize(1);
  display.setTextColor(TXTCOLOR, BGCOLOR);

  //
  // Determine the common Y-axis engineering scale.
  //
  SweepAxisScale scale = getLCRSweepAxisScale(range);

  //
  // Y-axis unit.
  //
  if (strlen(scale.unit) > 0) {
    snprintf(label, sizeof(label), "(%s)", scale.unit);
    display.setCursor(plot.x, plot.y - 10);
    display.print(label);
  }

  //
  // Maximum Y value.
  //
  formatLCRSweepAxisNumber(
    label,
    sizeof(label),
    range.maximum / scale.divisor
  );

  int16_t labelWidth = strlen(label) * 6;

  display.setCursor( plot.x - labelWidth - 3, plot.y);

  display.print(label);

  //
  // Midpoint Y value.
  //

  float midpoint = (range.minimum + range.maximum) / 2.0f;

  formatLCRSweepAxisNumber(
    label,
    sizeof(label),
    midpoint / scale.divisor
  );

  labelWidth = strlen(label) * 6;

  display.setCursor( plot.x - labelWidth - 3, plot.y + plot.h / 2 - 4);

  display.print(label);

  //
  // Minimum Y value.
  //

  formatLCRSweepAxisNumber(
    label,
    sizeof(label),
    range.minimum / scale.divisor
  );

  labelWidth = strlen(label) * 6;

  display.setCursor(
    plot.x - labelWidth - 3,
    plot.y + plot.h - 8
  );

  display.print(label);

  //
  // X-axis frequency labels.
  //
  // Logarithmic sweeps use conventional major-decade labels.
  // Linear sweeps retain the existing start / midpoint / stop labels.
  //
  if (lcrSweepSettings.mode == LCR_SWEEP_LOG) {

    uint32_t start = lcrSweepSettings.startFrequency;
    uint32_t stop  = lcrSweepSettings.stopFrequency;

    if (start == 0 || stop <= start)
      return;

    //
    // Find the first power of ten at or above the Sweep start.
    //
    uint32_t decade = 1;

    while (decade < start &&
           decade <= UINT32_MAX / 10) {
      decade *= 10;
    }

    //
    // Label every major decade contained within the Sweep.
    //
    while (decade <= stop) {

      char frequencyLabel[12];

      if (decade >= 1000000UL) {
        snprintf(
          frequencyLabel,
          sizeof(frequencyLabel),
          "%luM",
          decade / 1000000UL
        );
      }
      else if (decade >= 1000UL) {
        snprintf(
          frequencyLabel,
          sizeof(frequencyLabel),
          "%luk",
          decade / 1000UL
        );
      }
      else {
        snprintf(
          frequencyLabel,
          sizeof(frequencyLabel),
          "%lu",
          decade
        );
      }

      int16_t x =
        calculateLCRSweepPlotX(decade);

      int16_t width =
        strlen(frequencyLabel) * 6;

      //
      // Center each label under its decade grid line, but keep the text
      // inside the available screen area.
      //
      int16_t labelX = x - width / 2;

      labelX = constrain(
        labelX,
        plot.x,
        plot.x + plot.w - width
      );

      display.setCursor(
        labelX,
        plot.y + plot.h + 4
      );

      display.print(frequencyLabel);

      if (decade > UINT32_MAX / 10)
        break;

      decade *= 10;
    }

    return;
  }

  //
  // Linear Sweep labels.
  //

  // Start frequency.
  LCRFormattedValue startFrequency =
    formatFrequency(lcrSweepSettings.startFrequency);

  snprintf(
    label,
    sizeof(label),
    "%s%s",
    startFrequency.value,
    startFrequency.unit
  );

  display.setCursor(
    plot.x,
    plot.y + plot.h + 4
  );

  display.print(label);


  // Midpoint frequency.
  uint32_t midpointFrequency =
    lcrSweepSettings.startFrequency +
    (lcrSweepSettings.stopFrequency -
     lcrSweepSettings.startFrequency) / 2;

  LCRFormattedValue middleFrequency =
    formatFrequency(midpointFrequency);

  snprintf(
    label,
    sizeof(label),
    "%s%s",
    middleFrequency.value,
    middleFrequency.unit
  );

  labelWidth = strlen(label) * 6;

  display.setCursor(
    plot.x + (plot.w - labelWidth) / 2,
    plot.y + plot.h + 4
  );

  display.print(label);


  // Stop frequency.
  LCRFormattedValue stopFrequency =
    formatFrequency(lcrSweepSettings.stopFrequency);

  snprintf(
    label,
    sizeof(label),
    "%s%s",
    stopFrequency.value,
    stopFrequency.unit
  );

  labelWidth = strlen(label) * 6;

  display.setCursor(
    plot.x + plot.w - labelWidth,
    plot.y + plot.h + 4
  );

  display.print(label);

}


// Draw conventional logarithmic frequency grid lines.
//
// Major decade divisions use the normal grid color. Minor divisions at
// 2..9 times each decade are drawn with a dimmer color so the plot reads
// naturally as a semilog-X graph without overwhelming the measurement trace.
void drawLCRSweepLogGrid()
{
  if (lcrSweepSettings.mode != LCR_SWEEP_LOG)
    return;

  const LCRRect &plot = lcrLayout.sweepPlot;

  uint32_t start = lcrSweepSettings.startFrequency;
  uint32_t stop  = lcrSweepSettings.stopFrequency;

  if (start == 0 || stop <= start)
    return;

  //
  // Dimmer version of GRIDCOLOR for minor logarithmic divisions.
  //
  uint16_t minorGridColor =
    display.color565(40, 40, 40);

  //
  // Find the power of ten at or below the Sweep start.
  //
  uint32_t decade = 1;

  while (decade <= start / 10)
    decade *= 10;

  //
  // Process each decade intersecting the Sweep range.
  //
  while (decade <= stop) {

    //
    // Minor divisions: 2, 3, ... 9 times the current decade.
    //
    for (uint8_t multiplier = 2;
         multiplier <= 9;
         multiplier++) {

      uint32_t frequency =
        decade * multiplier;

      if (frequency <= start ||
          frequency >= stop) {
        continue;
      }

      int16_t x =
        calculateLCRSweepPlotX(frequency);

      display.drawFastVLine(
        x,
        plot.y + 1,
        plot.h - 2,
        minorGridColor
      );
    }

    //
    // Major decade division.
    //
    if (decade > start &&
        decade < stop) {

      int16_t x =
        calculateLCRSweepPlotX(decade);

      display.drawFastVLine(
        x,
        plot.y + 1,
        plot.h - 2,
        GRIDCOLOR
      );
    }

    if (decade > UINT32_MAX / 10)
      break;

    decade *= 10;
  }
}


// Draw the retained Sweep impedance-magnitude results as a connected trace.
// Plot scaling is derived automatically from the acquired data, while the
// X-axis spacing follows the Linear or Log mode used for the Sweep.
void drawLCRSweepPlot()
{
  const LCRRect &plot = lcrLayout.sweepPlot;

  //
  // Plot boundary
  //

  display.drawRect(
    plot.x,
    plot.y,
    plot.w,
    plot.h,
    GRIDCOLOR
  );

  // Draw a single horizontal midpoint reference through the plot.
  // Keeping the grid minimal provides a useful visual scale without
  // overwhelming the trace on the small display.
  const int16_t midpointY = plot.y + plot.h / 2;

  display.drawFastHLine(
    plot.x + 1,
    midpointY,
    plot.w - 2,
    GRIDCOLOR
  );

  //
  // X-axis grid.
  //
  // Linear plots retain the single midpoint reference.
  // Log plots instead show major frequency decades.
  //
  if (lcrSweepSettings.mode == LCR_SWEEP_LOG) {

    drawLCRSweepLogGrid();

  } else {

    const int16_t midpointX =
      plot.x + plot.w / 2;

    display.drawFastVLine(
      midpointX,
      plot.y + 1,
      plot.h - 2,
      GRIDCOLOR
    );
  }

  if (lcrSweepPointCount == 0)
    return;

  //
  // Determine the displayed impedance range.
  //

  SweepPlotRange range = findLCRSweepPlotRange();
  range = padLCRSweepPlotRange(range);

  // Draw axis and quantity labels using the same range as the trace.
  drawLCRSweepPlotLabels(range);

  //
  // Draw the trace.
  //
  // Invalid measurements are never connected into the normal trace. A red
  // marker identifies the requested frequency where acquisition failed.
  //

  bool havePreviousValidPoint = false;
  int16_t previousX = 0;
  int16_t previousY = 0;

  for (uint16_t i = 0;
       i < lcrSweepPointCount;
       i++) {

    const SweepPoint &point = lcrSweepPoints[i];

    int16_t x = calculateLCRSweepPlotX(point.frequency);

    //
    // Failed acquisition: mark the frequency in red and break the trace.
    //
    if (!point.valid) {
      display.drawFastVLine(
        x,
        plot.y + plot.h - 5,
        4,
        TFT_RED
      );

      havePreviousValidPoint = false;
      continue;
    }

    //
    // Valid measurement.
    //
    int16_t y =
      calculateLCRSweepPlotY(
        getLCRSweepPlotValue(point),
        range
      );

    // Always make an individual valid measurement visible.
    display.drawPixel(
      x,
      y,
      HIGHCOLOR
    );

    // Connect only consecutive valid measurements.
    if (havePreviousValidPoint) {
      display.drawLine(
        previousX,
        previousY,
        x,
        y,
        HIGHCOLOR
      );
    }

    previousX = x;
    previousY = y;
    havePreviousValidPoint = true;
  }

  //
  // Results inspection cursor
  //

  if (lcrSweepCursorActive &&
      lcrSweepCursorIndex < lcrSweepPointCount) {

    int16_t cursorX = calculateLCRSweepPlotX(
      lcrSweepPoints[lcrSweepCursorIndex].frequency
    );

    display.drawFastVLine(
      cursorX,
      plot.y + 1,
      plot.h - 2,
      TXTCOLOR
    );
  }
}


// Acquire and store one measurement at the requested Sweep frequency.
// The common measurement interface keeps Sweep acquisition independent
// of whether the simulation or physical hardware backend is selected.
bool acquireLCRSweepPoint(uint32_t frequency)
{
  if (lcrSweepPointCount >= LCR_MAX_SWEEP_POINTS)
    return false;

  MeasurementSettings settings = lcrSettings;
  settings.frequency = frequency;

  MeasurementPoint measurement = measureImpedance(settings);

  if (measurement.frequency != frequency)
    return false;

  lcrSweepPoints[lcrSweepPointCount] = makeSweepPoint(measurement);
  lcrSweepPointCount++;

  return true;
}


// Initialize a new frequency sweep from the current Sweep configuration.
// Existing results are discarded only after validation succeeds, and timing
// state is initialized for non-blocking acquisition and progress reporting.
bool startLCRSweep()
{
  if (!isLCRSweepConfigurationValid(
        lcrSweepSettings)) {

    return false;
  }

  uint32_t totalPoints = calculateSweepPointCount( lcrSweepSettings);

  if (totalPoints == 0 ||
      totalPoints > LCR_MAX_SWEEP_POINTS) {

    return false;
  }

  //
  // The Sweep sprite is reserved during startup so beginning a Sweep never
  // requires a large allocation while networking is active.
  //
  if (!lcrSweepSprite.created()) {
    Debug.println("ERROR: LCR Sweep sprite was not reserved");
    return false;
  }

  lcrSweepPointCount = 0;
  lcrSweepCursorActive = false;
  lcrSweepCursorIndex = 0;
  lcrSweepExecution.totalPoints = totalPoints;
  lcrSweepExecution.currentPoint = 0;
  lcrSweepExecution.currentFrequency = lcrSweepSettings.startFrequency;
  lcrSweepExecution.startTime = millis();

  // Allow the first point to be acquired immediately.
  lcrSweepExecution.lastPointTime = millis() - LCR_SIM_SWEEP_POINT_INTERVAL_MS;
  lcrSweepExecution.active = true;
  lcrSweepState = LCR_SWEEP_RUNNING;
  lcrUIState = LCR_UI_NORMAL;

  drawLCRScreen();

  return true;
}


// Select the most useful initial Results plot from the completed Sweep.
//
// Classification uses the average phase of the retained Sweep points so a
// noisy individual frequency does not determine the DUT type. The same
// +/-10 degree threshold used by the Measure display separates predominantly
// resistive, capacitive, and inductive behavior.
LCRSweepPlotType getLCRPrimarySweepPlotType()
{
  if (lcrSweepPointCount == 0)
    return LCR_SWEEP_PLOT_IMPEDANCE;

  float phaseSum = 0.0f;
  uint16_t validCount = 0;

  for (uint16_t i = 0; i < lcrSweepPointCount; i++) {

    //
    // If your current SweepPoint has a validity flag, keep this check.
    //
    if (!lcrSweepPoints[i].valid)
      continue;

    phaseSum += lcrSweepPoints[i].phaseDeg;
    validCount++;
  }

  if (validCount == 0)
    return LCR_SWEEP_PLOT_IMPEDANCE;

  float averagePhase =
    phaseSum / static_cast<float>(validCount);

  // Default reactive DUTs to their series-equivalent Sweep representation.
  if (averagePhase < -LCR_COMPONENT_PHASE_THRESHOLD_DEG)
    return LCR_SWEEP_PLOT_CS;

  if (averagePhase > LCR_COMPONENT_PHASE_THRESHOLD_DEG)
    return LCR_SWEEP_PLOT_LS;

  return LCR_SWEEP_PLOT_IMPEDANCE;
}


// Complete the active frequency sweep and transition to the Results state.
// All successfully acquired SweepPoint entries remain available for
// plotting and cursor inspection.
void finishLCRSweep()
{
  lcrSweepExecution.active = false;

  //
  // Choose the most useful initial Results quantity for the measured DUT.
  //
  lcrSweepPlotType = getLCRPrimarySweepPlotType();
  lcrSweepState = LCR_SWEEP_RESULTS;
  lcrUIState = LCR_UI_NORMAL;

  // Notify the browser that Sweep acquisition has entered Results.
  publishLCRWebUIState();

  // Begin streaming the retained Sweep points to the web task.
  lcrWebSweepResultIndex = 0;
  lcrWebSweepResultsActive = lcrSweepPointCount > 0;

  drawLCRScreen();
}


// Cancel an active Sweep and return to the Setup state.
// Partial Sweep results are discarded so they cannot be mistaken for a
// completed result set.
void cancelLCRSweep()
{
  lcrSweepExecution.active = false;

  lcrSweepExecution.totalPoints = 0;
  lcrSweepExecution.currentPoint = 0;
  lcrSweepExecution.currentFrequency = 0;
  lcrSweepPointCount = 0;
  lcrSweepState = LCR_SWEEP_SETUP;
  lcrUIState = LCR_UI_NORMAL;

  // Notify the browser that the cancelled Sweep returned to Setup.
  publishLCRWebUIState();

  drawLCRScreen();
}


// Advance an active Sweep by at most one measurement point per call.
// Simulation is intentionally rate-limited so progress and Cancel behavior
// can be tested. The Running display is refreshed after every acquired point.
void updateLCRSweep()
{
  if (!lcrSweepExecution.active)
    return;

  if (lcrSweepExecution.currentPoint >= lcrSweepExecution.totalPoints) {
    finishLCRSweep();
    return;
  }

  uint32_t now = millis();

  // Slow simulated acquisition enough to make progress visible.
  if (lcrBackend == LCR_BACKEND_SIMULATION) {
    if (now - lcrSweepExecution.lastPointTime <
        LCR_SIM_SWEEP_POINT_INTERVAL_MS) {

      return;
    }
  }

  lcrSweepExecution.lastPointTime = now;

  // Calculate the frequency for the point currently being acquired.
  uint32_t frequency =
    calculateSweepFrequency(
      lcrSweepSettings,
      lcrSweepExecution.currentPoint
    );

  lcrSweepExecution.currentFrequency = frequency;

  // Acquire and store one Sweep point. Retry transient capture failures before
  // skipping the frequency and continuing with the remainder of the sweep.
  bool pointAcquired = false;

  for (uint8_t attempt = 1; attempt <= 3; attempt++) {
    if (acquireLCRSweepPoint(frequency)) {
      pointAcquired = true;
      break;
    }

    Debug.print("LCR sweep retry ");
    Debug.print(attempt);
    Debug.print("/3 at ");
    Debug.print(frequency);
    Debug.println(" Hz");

    delay(5);
  }

  if (!pointAcquired) {
    Debug.print("LCR sweep invalid ");
    Debug.print(frequency);
    Debug.println(" Hz after 3 failed attempts");

    if (lcrSweepPointCount < LCR_MAX_SWEEP_POINTS) {
      SweepPoint &point = lcrSweepPoints[lcrSweepPointCount];

      point = {};
      point.frequency = frequency;
      point.valid = false;

      lcrSweepPointCount++;
    }
  }

  // Advance to the next requested frequency whether this point succeeded or not.
  lcrSweepExecution.currentPoint++;

  publishLCRWebSweepProgress();

  // Update the Running display while the Sweep is still active.
  updateLCRSweepRunningDisplay();

  // Transition to Results after the final point has been displayed.
  if (lcrSweepExecution.currentPoint >= lcrSweepExecution.totalPoints) {
    finishLCRSweep();
    return;
  }
}


void calculateLCREquivalentModel(MeasurementPoint &measurement)
{
   const float epsilon = 1.0e-12f;

   // Clear all derived equivalent-model values before calculating them.
   measurement.seriesResistance = measurement.resistance;
   measurement.seriesCapacitance = 0.0f;
   measurement.seriesInductance = 0.0f;

   measurement.parallelResistance = 0.0f;
   measurement.parallelCapacitance = 0.0f;
   measurement.parallelInductance = 0.0f;

   measurement.q = 0.0f;
   measurement.dissipation = 0.0f;

   if (measurement.frequency == 0)
      return;

   float omega =
      2.0f * PI * static_cast<float>(measurement.frequency);

   //
   // Series-equivalent model.
   //
   // Z = Rs + jXs
   //
   // Capacitive reactance is negative.
   // Inductive reactance is positive.
   //
   if (measurement.reactance < -epsilon) {
      measurement.seriesCapacitance =
         -1.0f / (omega * measurement.reactance);
   }
   else if (measurement.reactance > epsilon) {
      measurement.seriesInductance =
         measurement.reactance / omega;
   }

   //
   // Parallel-equivalent model.
   //
   // Convert impedance to admittance:
   //
   //        1       R - jX
   // Y = ------- = --------
   //      R + jX    R^2+X^2
   //
   // Y = G + jB
   //
   float impedanceSquared =
      measurement.resistance * measurement.resistance +
      measurement.reactance * measurement.reactance;

   if (impedanceSquared > epsilon) {

      float conductance =
         measurement.resistance / impedanceSquared;

      float susceptance =
         -measurement.reactance / impedanceSquared;

      if (fabsf(conductance) > epsilon) {
         measurement.parallelResistance =
            1.0f / conductance;
      }

      if (susceptance > epsilon) {
         measurement.parallelCapacitance =
            susceptance / omega;
      }
      else if (susceptance < -epsilon) {
         measurement.parallelInductance =
            -1.0f / (omega * susceptance);
      }
   }

   //
   // Loss quantities.
   //
   // Q = |X| / Rs
   // D = 1/Q = Rs / |X|
   //
   if (fabsf(measurement.resistance) > epsilon) {
      measurement.q =
         fabsf(measurement.reactance /
               measurement.resistance);
   }

   if (fabsf(measurement.reactance) > epsilon) {
      measurement.dissipation =
         fabsf(measurement.resistance /
               measurement.reactance);
   }
}

// measurement objects
MeasurementPoint simulatedMeasurement(const MeasurementSettings &settings);
MeasurementPoint hardwareMeasurement(const MeasurementSettings &settings);



// Generate simulated measurement data for GUI and workflow development
// when measurement hardware is not available.
MeasurementPoint simulatedMeasurement(const MeasurementSettings &settings)
{
  MeasurementPoint m;
  m.status = LCR_MEASUREMENT_VALID;
  static float phase = -45.0f;
  m.frequency = settings.frequency;
  m.impedance = 1000.0f + 200.0f * sin(millis() / 800.0f);
  m.phaseDeg = phase;
  m.resistance = m.impedance * cos(radians(phase));
  m.reactance = m.impedance * sin(radians(phase));
  calculateLCREquivalentModel(m);

  // Sweep the simulated capacitance across the nF/uF boundary so automatic
  // engineering-unit selection can be verified without measurement hardware.
  float simulationPosition = (sin(millis() / 2500.0f) + 1.0f) / 2.0f;

  return m;
}


// Prototype breadboard frequency-calibration anchors.
//
// IMPORTANT:
// These coefficients characterize the present breadboard implementation only.
// They must not be treated as universal PicoLCR constants. A production PCB
// must be independently characterized and supplied with its own calibration
// dataset.
//
// Unity values are used initially so interpolation and lookup can be validated
// without changing the existing measurement result.
const LCRFrequencyCalibration lcrFrequencyCalibration[] = {
  {    100, 1.0f, 0.0f },
  {   1000, 1.0f, 0.0f },
  {   5000, 1.0f, 0.0f },
  {  10000, 1.0f, 0.0f },
  {  20000, 1.0f, 0.0f },
  {  30000, 1.0f, 0.0f },
  {  40000, 1.0f, 0.0f },
  {  50000, 1.0f, 0.0f },
  {  60000, 1.0f, 0.0f },
  {  70000, 1.0f, 0.0f },
  {  80000, 1.0f, 0.0f },
  {  90000, 1.0f, 0.0f },
  { 100000, 1.0f, 0.0f },
  { 110000, 1.0f, 0.0f }
};

// These coefficients are calculated from the current Open/Short/Load
// captures and are restored from persistent calibration storage at startup.
//
// These coefficients intentionally remain volatile for now. Persistence will
// be added only after the complete calibration path has been validated.
LCRFrequencyCalibration
  lcrRuntimeCalibration[LCR_FREQUENCY_CALIBRATION_COUNT];

bool lcrRuntimeCalibrationValid = false;

// Keep the runtime capture-array size synchronized with the authoritative
// frequency-calibration anchor table.
static_assert(
  sizeof(lcrFrequencyCalibration) /
    sizeof(lcrFrequencyCalibration[0]) ==
    LCR_FREQUENCY_CALIBRATION_COUNT,
  "LCR calibration frequency count mismatch"
);


// Calculate a deterministic checksum over one persistent calibration payload.
//
// This detects erased, incomplete, or corrupted calibration data. It is not
// intended to provide cryptographic integrity.
uint32_t checksumLCRCalibration(
  const LCRCalibrationPayload &payload)
{
  const uint8_t *data =
    reinterpret_cast<const uint8_t *>(&payload);

  uint32_t checksum = 2166136261UL;

  for (size_t i = 0; i < sizeof(payload); i++) {
    checksum ^= data[i];
    checksum *= 16777619UL;
  }

  return checksum;
}


// Check whether persistent storage contains a complete LCR calibration block
// compatible with this firmware.
bool hasValidLCRCalibration()
{
#ifdef EEPROM_START
  int p = LCR_CAL_EEPROM_START;

  LCRCalibrationHeader header;
  EEPROM.get(p, header);

  if (header.magic != LCR_CALIBRATION_MAGIC)
    return false;

  if (header.version != LCR_CALIBRATION_VERSION)
    return false;

  if (header.payloadSize != sizeof(LCRCalibrationPayload))
    return false;

  p += sizeof(header);

  LCRCalibrationPayload payload;
  EEPROM.get(p, payload);

  return header.checksum == checksumLCRCalibration(payload);
#else
  return false;
#endif
}


// Load the last complete persistent LCR calibration into the runtime tables.
bool loadLCRCalibration()
{
#ifdef EEPROM_START
  int p = LCR_CAL_EEPROM_START;

  LCRCalibrationHeader header;
  EEPROM.get(p, header);

  if (header.magic != LCR_CALIBRATION_MAGIC ||
      header.version != LCR_CALIBRATION_VERSION ||
      header.payloadSize != sizeof(LCRCalibrationPayload)) {
    return false;
  }

  p += sizeof(header);

  LCRCalibrationPayload payload;
  EEPROM.get(p, payload);

  if (header.checksum != checksumLCRCalibration(payload))
    return false;

  lcrCalibrationLoadResistance = payload.loadResistance;

  memcpy(
    lcrVoltagePgaPairCorrection,
    payload.pgaPairCorrections,
    sizeof(lcrVoltagePgaPairCorrection)
  );

  memcpy(
    lcrRuntimeCalibration,
    payload.runtimeCalibration,
    sizeof(lcrRuntimeCalibration)
  );

  lcrCalibrationOpen = payload.openCapture;
  lcrCalibrationShort = payload.shortCapture;
  lcrCalibrationLoad = payload.loadCapture;

  lcrPgaCharacterizationValid = true;
  lcrPgaCharacterizationProgress =
    LCR_FREQUENCY_CALIBRATION_COUNT;

  lcrRuntimeCalibrationValid = true;

#if LCR_CALIBRATION_DEBUG
  Debug.println("LCR calibration storage: loaded");
#endif

  return true;
#else
  return false;
#endif
}


// Persist the complete, already validated LCR instrument calibration.
//
// The payload is written before the identifying header. A calibration is
// therefore recognized on the next boot only when its complete payload and
// matching checksum are present.
bool saveLCRCalibration()
{
#ifdef EEPROM_START
  if (!lcrPgaCharacterizationValid ||
      !lcrRuntimeCalibrationValid ||
      lcrCalibrationOpen.state != LCR_CAL_CAPTURE_VALID ||
      lcrCalibrationShort.state != LCR_CAL_CAPTURE_VALID ||
      lcrCalibrationLoad.state != LCR_CAL_CAPTURE_VALID) {
    return false;
  }

  LCRCalibrationPayload payload = {};

  payload.loadResistance = lcrCalibrationLoadResistance;

  memcpy(
    payload.pgaPairCorrections,
    lcrVoltagePgaPairCorrection,
    sizeof(lcrVoltagePgaPairCorrection)
  );

  memcpy(
    payload.runtimeCalibration,
    lcrRuntimeCalibration,
    sizeof(lcrRuntimeCalibration)
  );

  payload.openCapture = lcrCalibrationOpen;
  payload.shortCapture = lcrCalibrationShort;
  payload.loadCapture = lcrCalibrationLoad;

  LCRCalibrationHeader header = {};

  header.magic = LCR_CALIBRATION_MAGIC;
  header.version = LCR_CALIBRATION_VERSION;
  header.payloadSize = sizeof(payload);
  header.checksum = checksumLCRCalibration(payload);

  int payloadAddress =
    LCR_CAL_EEPROM_START + sizeof(LCRCalibrationHeader);

  EEPROM.put(payloadAddress, payload);

  // Commit the identifying header only after staging the complete payload.
  EEPROM.put(LCR_CAL_EEPROM_START, header);

  if (!EEPROM.commit())
    return false;

#if LCR_CALIBRATION_DEBUG
  Debug.print("LCR calibration storage: saved ");
  Debug.print(sizeof(payload));
  Debug.println(" payload bytes");
#endif

  return true;
#else
  return false;
#endif
}


// Return frequency-dependent three-term calibration coefficients.
//
// Valid runtime coefficients are linearly interpolated between adjacent
// Open/Short/Load calibration anchors. Frequencies outside the calibrated
// range use the nearest endpoint.
//
// Until runtime calibration has been calculated successfully, identity
// coefficients keep the calibration path mathematically transparent.
LCRCalibrationCoefficients getLCRFrequencyCalibration(uint32_t frequency)
{
  LCRCalibrationCoefficients identity = {
    {1.0f, 0.0f},
    {0.0f, 0.0f},
    {0.0f, 0.0f}
  };

  if (!lcrRuntimeCalibrationValid)
    return identity;

  // Clamp below the first calibration anchor.
  if (frequency <= lcrRuntimeCalibration[0].frequency)
    return lcrRuntimeCalibration[0].coefficients;

  uint8_t last =
    LCR_FREQUENCY_CALIBRATION_COUNT - 1;

  // Clamp above the final calibration anchor.
  if (frequency >= lcrRuntimeCalibration[last].frequency)
    return lcrRuntimeCalibration[last].coefficients;

  for (uint8_t i = 0; i < last; i++) {
    const LCRFrequencyCalibration &lower =
      lcrRuntimeCalibration[i];

    const LCRFrequencyCalibration &upper =
      lcrRuntimeCalibration[i + 1];

    if (frequency < lower.frequency ||
        frequency > upper.frequency) {
      continue;
    }

    float span =
      static_cast<float>(
        upper.frequency - lower.frequency
      );

    float position =
      static_cast<float>(
        frequency - lower.frequency
      ) / span;

    LCRCalibrationCoefficients result;

    result.a.re =
      lower.coefficients.a.re +
      (upper.coefficients.a.re -
       lower.coefficients.a.re) * position;

    result.a.im =
      lower.coefficients.a.im +
      (upper.coefficients.a.im -
       lower.coefficients.a.im) * position;

    result.b.re =
      lower.coefficients.b.re +
      (upper.coefficients.b.re -
       lower.coefficients.b.re) * position;

    result.b.im =
      lower.coefficients.b.im +
      (upper.coefficients.b.im -
       lower.coefficients.b.im) * position;

    result.c.re =
      lower.coefficients.c.re +
      (upper.coefficients.c.re -
       lower.coefficients.c.re) * position;

    result.c.im =
      lower.coefficients.c.im +
      (upper.coefficients.c.im -
       lower.coefficients.c.im) * position;

    return result;
  }

  // This should be unreachable because frequencies outside the calibrated
  // range were handled above.
  return identity;
}


// Return the frequency-dependent correction for one adjacent V-PGA pair.
//
// Corrections between characterized frequency anchors are interpolated in
// complex space. Outside the characterized region, the nearest valid endpoint
// is used rather than extrapolating an unmeasured transfer function.
bool getLCRVoltagePGAPairCorrection(
  uint32_t frequency,
  LCRPGACorrectionPair pair,
  LCRPhasor &correction)
{
  int8_t lower = -1;
  int8_t upper = -1;

  for (uint8_t i = 0; i < LCR_FREQUENCY_CALIBRATION_COUNT; i++) {
    if (!lcrVoltagePgaPairCorrection[i][pair].valid)
      continue;

    uint32_t anchor = lcrFrequencyCalibration[i].frequency;

    if (anchor <= frequency)
      lower = i;

    if (anchor >= frequency) {
      upper = i;
      break;
    }
  }

  if (lower < 0)
    lower = upper;

  if (upper < 0)
    upper = lower;

  if (lower < 0 || upper < 0)
    return false;

  if (lower == upper) {
    correction = lcrVoltagePgaPairCorrection[lower][pair].correction;
    return true;
  }

  uint32_t lowerFrequency = lcrFrequencyCalibration[lower].frequency;
  uint32_t upperFrequency = lcrFrequencyCalibration[upper].frequency;

  float fraction =
    static_cast<float>(frequency - lowerFrequency) /
    static_cast<float>(upperFrequency - lowerFrequency);

  const LCRPhasor &a =
    lcrVoltagePgaPairCorrection[lower][pair].correction;

  const LCRPhasor &b =
    lcrVoltagePgaPairCorrection[upper][pair].correction;

  correction.re = a.re + (b.re - a.re) * fraction;
  correction.im = a.im + (b.im - a.im) * fraction;

  return true;
}


// Return the complete complex correction for one V-PGA gain.
//
// Each adjacent correction converts the higher-gain response into the
// equivalent response of the next lower gain. Chaining the required pairs
// therefore converts any PGA selection back to the common 1x reference.
bool getLCRVoltagePGACorrection(
  uint32_t frequency,
  LCRPGAGain gain,
  LCRPhasor &correction)
{
  correction.re = 1.0f;
  correction.im = 0.0f;

  if (gain == LCR_PGA_GAIN_1)
    return true;

  uint8_t lastPair;

  switch (gain) {
    case LCR_PGA_GAIN_5:
      lastPair = LCR_PGA_PAIR_1_TO_5;
      break;

    case LCR_PGA_GAIN_25:
      lastPair = LCR_PGA_PAIR_5_TO_25;
      break;

    case LCR_PGA_GAIN_101:
      lastPair = LCR_PGA_PAIR_25_TO_101;
      break;

    default:
      return false;
  }

  for (uint8_t pair = LCR_PGA_PAIR_1_TO_5; pair <= lastPair; pair++) {
    LCRPhasor pairCorrection;

    if (!getLCRVoltagePGAPairCorrection(
          frequency,
          static_cast<LCRPGACorrectionPair>(pair),
          pairCorrection)) {
      return false;
    }

    LCRPhasor combined = {
      correction.re * pairCorrection.re -
        correction.im * pairCorrection.im,

      correction.re * pairCorrection.im +
        correction.im * pairCorrection.re
    };

    correction = combined;
  }

  return true;
}

// Return the three-term calibration coefficients for the active measurement
// configuration.
//
// Frequency-dependent A/B/C coefficients form the core calibration. The PGA
// and feedback-preset inputs remain explicit so calibration can later account
// for configuration-dependent analog paths without changing this interface.
LCRCalibrationCoefficients getLCRCalibration(
  uint32_t frequency,
  LCRPGAGain voltagePgaGain,
  int8_t feedbackPreset)
{
  LCRCalibrationCoefficients coefficients =
    getLCRFrequencyCalibration(frequency);

  // These inputs are intentionally retained for the production calibration
  // architecture. No PGA- or Rref-specific coefficient sets are loaded yet.
  (void)voltagePgaGain;
  (void)feedbackPreset;

  return coefficients;
}


// Apply the three-term complex calibration model.
//
// raw is the complex measurement quantity M presented to the calibration
// system. The calibrated DUT impedance is recovered using:
//
//              B - M
//       Z = ----------------
//
//              M * C - A
//
// All operations remain complex so magnitude and phase errors are corrected
// together before resistance, reactance, capacitance, inductance, Q, and D
// are derived.
LCRPhasor applyLCRCalibration(
  const LCRPhasor &raw,
  const LCRCalibrationCoefficients &coefficients)
{
  LCRPhasor numerator =
    subtractLCRPhasor(coefficients.b, raw);

  LCRPhasor denominator =
    subtractLCRPhasor(
      multiplyLCRPhasor(raw, coefficients.c),
      coefficients.a
    );

  return divideLCRPhasor(numerator, denominator);
}


// Solve one three-term Open/Short/Load calibration anchor.
//
// The calibration model is:
//
//              A * Z + B
//       M = ----------------
//              C * Z + 1
//
// SHORT has Z = 0, therefore B is simply the measured SHORT value.
//
// OPEN has Z approaching infinity, therefore OPEN = A / C.
//
// The known resistive LOAD then supplies the remaining constraint needed to
// solve A and C.
bool solveLCRCalibrationAnchor(
  const LCRPhasor &openMeasurement,
  const LCRPhasor &shortMeasurement,
  const LCRPhasor &loadMeasurement,
  float loadResistance,
  LCRCalibrationCoefficients &coefficients)
{
  if (loadResistance <= 0.0f)
    return false;

  // SHORT: Z = 0, so Mshort = B.
  coefficients.b = shortMeasurement;

  // From OPEN:
  //
  //   Mopen = A / C
  //
  // therefore:
  //
  //   A = Mopen * C
  //
  // Substituting that into the LOAD equation gives:
  //
  //                 B - Mload
  //   C = --------------------------------
  //       Mload * Zload - Mopen * Zload

  LCRPhasor numerator =
    subtractLCRPhasor(
      coefficients.b,
      loadMeasurement
    );

  LCRPhasor loadMinusOpen =
    subtractLCRPhasor(
      loadMeasurement,
      openMeasurement
    );

  LCRPhasor denominator =
    scaleLCRCalibrationPhasor(
      loadMinusOpen,
      loadResistance
    );

  float denominatorMagnitude =
    magnitudeLCRPhasor(denominator);

  // Reject a degenerate standard set rather than generating enormous or
  // undefined coefficients.
  if (denominatorMagnitude < 1.0e-12f)
    return false;

  coefficients.c =
    divideLCRPhasor(
      numerator,
      denominator
    );

  coefficients.a =
    multiplyLCRPhasor(
      openMeasurement,
      coefficients.c
    );

  return true;
}


// Calculate frequency-dependent three-term calibration from the complete
// runtime Open/Short/Load datasets.
//
// All three standards must contain valid measurements at every calibration
// anchor. Results remain in RAM until persistent storage is implemented.
bool calculateLCRCalibration()
{
  if (lcrCalibrationOpen.state != LCR_CAL_CAPTURE_VALID ||
      lcrCalibrationShort.state != LCR_CAL_CAPTURE_VALID ||
      lcrCalibrationLoad.state != LCR_CAL_CAPTURE_VALID) {
    return false;
  }

  lcrRuntimeCalibrationValid = false;

#if LCR_CALIBRATION_DEBUG
  Debug.println();
  Debug.println("*** LCR calibration coefficients ***");
  Debug.print("LOAD standard: ");
  Debug.print(lcrCalibrationLoadResistance, 3);
  Debug.println(" Ohm");
#endif

  for (uint8_t i = 0;
       i < LCR_FREQUENCY_CALIBRATION_COUNT;
       i++) {

    const LCRCalibrationCapturePoint &openPoint =
      lcrCalibrationOpen.points[i];

    const LCRCalibrationCapturePoint &shortPoint =
      lcrCalibrationShort.points[i];

    const LCRCalibrationCapturePoint &loadPoint =
      lcrCalibrationLoad.points[i];

    if (!openPoint.valid ||
        !shortPoint.valid ||
        !loadPoint.valid) {
      return false;
    }

    // All three datasets must describe the same calibration anchor.
    if (openPoint.frequency != shortPoint.frequency ||
        openPoint.frequency != loadPoint.frequency) {
      return false;
    }

    LCRFrequencyCalibration &result =
      lcrRuntimeCalibration[i];

    result.frequency = openPoint.frequency;

    if (!solveLCRCalibrationAnchor(
          openPoint.measurement,
          shortPoint.measurement,
          loadPoint.measurement,
          lcrCalibrationLoadResistance,
          result.coefficients)) {
      return false;
    }

#if LCR_CALIBRATION_DEBUG
    Debug.println();
    Debug.print("f=");
    Debug.print(result.frequency);
    Debug.println(" Hz");

    Debug.print("  OPEN  |Z|=");
    Debug.print(
      magnitudeLCRPhasor(openPoint.measurement),
      3
    );
    Debug.print("  phase=");
    Debug.println(
      phaseLCRPhasor(openPoint.measurement),
      3
    );

    Debug.print("  SHORT |Z|=");
    Debug.print(
      magnitudeLCRPhasor(shortPoint.measurement),
      3
    );
    Debug.print("  phase=");
    Debug.println(
      phaseLCRPhasor(shortPoint.measurement),
      3
    );

    Debug.print("  LOAD  |Z|=");
    Debug.print(
      magnitudeLCRPhasor(loadPoint.measurement),
      3
    );
    Debug.print("  phase=");
    Debug.println(
      phaseLCRPhasor(loadPoint.measurement),
      3
    );

    Debug.print("  A = ");
    Debug.print(result.coefficients.a.re, 9);
    Debug.print(" + j");
    Debug.println(result.coefficients.a.im, 9);

    Debug.print("  B = ");
    Debug.print(result.coefficients.b.re, 9);
    Debug.print(" + j");
    Debug.println(result.coefficients.b.im, 9);

    Debug.print("  C = ");
    Debug.print(result.coefficients.c.re, 12);
    Debug.print(" + j");
    Debug.println(result.coefficients.c.im, 12);
#endif
  }

  lcrRuntimeCalibrationValid = true;

#if LCR_CALIBRATION_DEBUG
  Debug.println();
  Debug.println("LCR runtime calibration: VALID");
#endif

  return true;
}


// Clear every retained frequency point for one calibration standard.
//
// This is used both by the UI Clear controls and before starting a new
// multi-frequency capture so stale points can never survive a recapture.
void clearLCRCalibrationStandard(
  LCRCalibrationStandardCapture &capture)
{
  // Any change to an Open/Short/Load dataset invalidates coefficients that
  // were calculated from the previous set of calibration measurements.
  lcrRuntimeCalibrationValid = false;

  capture.state = LCR_CAL_CAPTURE_EMPTY;
  capture.completedPoints = 0;

  for (uint8_t i = 0;
       i < LCR_FREQUENCY_CALIBRATION_COUNT;
       i++) {

    capture.points[i].frequency =
      lcrFrequencyCalibration[i].frequency;

    capture.points[i].measurement.re = 0.0f;
    capture.points[i].measurement.im = 0.0f;
    capture.points[i].valid = false;
  }
}


void clearLCRVoltagePGACorrections()
{
  for (uint8_t frequencyIndex = 0;
       frequencyIndex < LCR_FREQUENCY_CALIBRATION_COUNT;
       frequencyIndex++) {

    for (uint8_t gainIndex = 0;
         gainIndex < LCR_PGA_GAIN_COUNT;
         gainIndex++) {

      lcrVoltagePgaCorrection[frequencyIndex][gainIndex].correction.re =
        1.0f;

      lcrVoltagePgaCorrection[frequencyIndex][gainIndex].correction.im =
        0.0f;

      lcrVoltagePgaCorrection[frequencyIndex][gainIndex].valid =
        false;
    }

    // 1x defines the reference response.
    lcrVoltagePgaCorrection
      [frequencyIndex][LCR_PGA_GAIN_1].valid = true;
  }
}


// Return the Calibration-screen Capture/Cancel button belonging to one
// physical calibration standard.
//
// During acquisition this same button changes from Capture to Cancel, so the
// synchronous capture loop can poll only the control that is allowed to stop
// the active operation.
LCRRect getLCRCalibrationCaptureButton(
  LCRCalibrationStandard standard)
{
  switch (standard) {
    case LCR_CAL_STANDARD_OPEN:
      return getLCRCalibrationButton(1);

    case LCR_CAL_STANDARD_SHORT:
      return getLCRCalibrationButton(3);

    case LCR_CAL_STANDARD_LOAD:
      return getLCRCalibrationButton(5);

    default:
      return getLCRCalibrationButton(1);
  }
}


// Check for a user-requested cancellation during a synchronous calibration
// capture.
//
// The touch that originally pressed Capture may still be physically held when
// acquisition begins. Cancel therefore remains disarmed until the screen has
// first been released. A subsequent press inside the active standard's
// Capture/Cancel button requests cancellation.
bool checkLCRCalibrationCancel(
  LCRCalibrationStandard standard,
  bool &cancelArmed)
{
  uint16_t x;
  uint16_t y;

  bool pressed = readTouch(x, y);

  // Do not recognize Cancel until the original Capture press has been
  // released. This prevents Capture from immediately cancelling itself.
  if (!cancelArmed) {
    if (!pressed)
      cancelArmed = true;

    return false;
  }

  if (!pressed)
    return false;

  LCRRect cancelButton =
    getLCRCalibrationCaptureButton(standard);

  return pointInLCRRect(x, y, cancelButton);
}


// Check for cancellation of a synchronous calibration operation using an
// explicitly supplied Capture/Cancel button.
//
// Cancel remains disarmed until the touch that started Capture is released.
bool checkLCRCalibrationButtonCancel(
  const LCRRect &cancelButton,
  bool &cancelArmed)
{
  uint16_t x;
  uint16_t y;

  bool pressed = readTouch(x, y);

  // Do not recognize Cancel until the original Capture press has been
  // released. This prevents Capture from immediately cancelling itself.
  if (!cancelArmed) {
    if (!pressed)
      cancelArmed = true;

    return false;
  }

  if (!pressed)
    return false;

  return pointInLCRRect(x, y, cancelButton);
}


// Determine whether one hardware capture contains the channel information
// required by the caller.
//
// Saturated channels are always unusable. Minimum-amplitude checks are applied
// only to channels whose phasor information is required for the operation.
LCRCaptureUsability classifyLCRCapture(
  const LCRCaptureQuality &quality,
  bool requireCurrent,
  bool requireVoltage)
{
  // Saturation always destroys useful phasor information, even when a
  // calibration standard does not require a minimum amplitude on that
  // channel.
  if (quality.current.saturated)
    return LCR_CAPTURE_CURRENT_SATURATED;

  if (quality.voltage.saturated)
    return LCR_CAPTURE_VOLTAGE_SATURATED;

  if (requireCurrent &&
      quality.current.amplitude < LCR_CAL_CURRENT_MIN) {
    return LCR_CAPTURE_CURRENT_TOO_LOW;
  }

  if (requireVoltage &&
      quality.voltage.amplitude < LCR_CAL_VOLTAGE_MIN) {
    return LCR_CAPTURE_VOLTAGE_TOO_LOW;
  }

  return LCR_CAPTURE_USABLE;
}


// Determine whether two completed calibration-standard captures are too
// similar to represent different physical Open/Short/Load standards.
//
// This deliberately does not assume what absolute uncalibrated OPEN or SHORT
// impedance should be. It only rejects two standards that produced nearly
// the same complex measurement across most calibration frequency anchors.
bool areLCRCalibrationCapturesTooSimilar(
  const LCRCalibrationStandardCapture &first,
  const LCRCalibrationStandardCapture &second)
{
  constexpr float SIMILARITY_LIMIT = 0.15f;
  constexpr uint8_t REQUIRED_SIMILAR_POINTS =
    LCR_FREQUENCY_CALIBRATION_COUNT * 3 / 4;

  uint8_t similarPoints = 0;
  uint8_t comparedPoints = 0;

  for (uint8_t i = 0;
       i < LCR_FREQUENCY_CALIBRATION_COUNT;
       i++) {

    if (!first.points[i].valid || !second.points[i].valid)
      continue;

    const LCRPhasor &a = first.points[i].measurement;
    const LCRPhasor &b = second.points[i].measurement;

    float magnitudeA = magnitudeLCRPhasor(a);
    float magnitudeB = magnitudeLCRPhasor(b);

    float referenceMagnitude =
      magnitudeA > magnitudeB ? magnitudeA : magnitudeB;

    if (referenceMagnitude <= 0.0f)
      continue;

    float differenceRe = a.re - b.re;
    float differenceIm = a.im - b.im;

    LCRPhasor difference = {
      differenceRe,
      differenceIm
    };

    float normalizedDifference =
      magnitudeLCRPhasor(difference) / referenceMagnitude;

    comparedPoints++;

    if (normalizedDifference < SIMILARITY_LIMIT)
      similarPoints++;
  }

  if (comparedPoints < REQUIRED_SIMILAR_POINTS)
    return false;

  return similarPoints >= REQUIRED_SIMILAR_POINTS;
}


// Validate a newly completed calibration standard against standards already
// retained in RAM.
//
// A calibration set must contain electrically distinct OPEN, SHORT, and LOAD
// measurements. This catches common setup mistakes such as pressing Capture
// for the next standard without physically changing the calibration leads.
bool validateLCRCalibrationStandardSeparation(
  LCRCalibrationStandard standard,
  const LCRCalibrationStandardCapture &capture)
{
  if (standard != LCR_CAL_STANDARD_OPEN &&
      lcrCalibrationOpen.state == LCR_CAL_CAPTURE_VALID &&
      areLCRCalibrationCapturesTooSimilar(
        capture,
        lcrCalibrationOpen)) {

#if LCR_CALIBRATION_DEBUG
    Debug.println(
      "LCR calibration ERROR: capture too similar to OPEN"
    );
#endif

    return false;
  }

  if (standard != LCR_CAL_STANDARD_SHORT &&
      lcrCalibrationShort.state == LCR_CAL_CAPTURE_VALID &&
      areLCRCalibrationCapturesTooSimilar(
        capture,
        lcrCalibrationShort)) {

#if LCR_CALIBRATION_DEBUG
    Debug.println(
      "LCR calibration ERROR: capture too similar to SHORT"
    );
#endif

    return false;
  }

  if (standard != LCR_CAL_STANDARD_LOAD &&
      lcrCalibrationLoad.state == LCR_CAL_CAPTURE_VALID &&
      areLCRCalibrationCapturesTooSimilar(
        capture,
        lcrCalibrationLoad)) {

#if LCR_CALIBRATION_DEBUG
    Debug.println(
      "LCR calibration ERROR: capture too similar to LOAD"
    );
#endif

    return false;
  }

  return true;
}


// Capture one physical Open/Short/Load standard across every calibration
// frequency anchor.
//
// At each frequency, 32 corrected I_MEAS and V_MEAS phasors are
// phase-referenced before averaging. OPEN uses V_MEAS as the reference
// because its current approaches the noise floor. SHORT and LOAD use I_MEAS.
//
// The standard becomes VALID only if every frequency anchor succeeds.
bool captureLCRCalibrationStandard(
  LCRCalibrationStandard standard,
  LCRCalibrationStandardCapture &capture)
{
  constexpr uint8_t CAPTURE_COUNT = 32;
  constexpr uint8_t MIN_VALID_CAPTURES = 24;
  constexpr uint8_t PGA_PROBE_COUNT = 3;
  constexpr float PGA_TARGET_AMPLITUDE = 50.0f;

  // Calibration may use any characterized voltage-PGA range. The selected
  // range is normalized and complex-corrected by measureLCRHardwareImpedance()
  // before its calibration phasors are returned.
  static const LCRPGAGain voltagePgaGains[] = {
    LCR_PGA_GAIN_1,
    LCR_PGA_GAIN_5,
    LCR_PGA_GAIN_25,
    LCR_PGA_GAIN_101
  };

  // Cancel is armed only after the touch that started Capture is released.
  bool cancelArmed = false;

  int8_t feedbackPreset = lcrCalibrationFeedbackPreset;

  if (feedbackPreset < 0 ||
      feedbackPreset >= FEEDBACK_PRESET_COUNT) {

    clearLCRCalibrationStandard(capture);
    return false;
  }

  // A new capture replaces the complete previous dataset. No frequency point
  // from an older calibration attempt is allowed to survive.
  clearLCRCalibrationStandard(capture);
  capture.state = LCR_CAL_CAPTURE_CAPTURING;

  // Immediately expose the active capture state and Cancel control before the
  // first potentially lengthy frequency acquisition begins.
  drawLCRCalibration();
  publishLCRWebUIState();

  lcrSettings.voltagePgaGain = LCR_PGA_GAIN_1;
  selectLCRVoltagePGAGain(LCR_PGA_GAIN_1);

  // O/S/L keeps the current path at 1x. The voltage path is selected
  // independently at each frequency anchor after PGA characterization has
  // established the correction needed to normalize different V-PGA gains.
  lcrSettings.currentPgaGain = LCR_PGA_GAIN_1;
  selectLCRCurrentPGAGain(LCR_PGA_GAIN_1);

  selectLCRFeedbackPreset(feedbackPreset);

  float feedbackResistance =
    feedbackPresets[feedbackPreset].effectiveResistance;

  // Allow the complete calibration analog path to settle after changing the
  // PGA and feedback selections.
  delay(5);

  const char *standardName =
    standard == LCR_CAL_STANDARD_OPEN ? "OPEN" :
    standard == LCR_CAL_STANDARD_SHORT ? "SHORT" :
    "LOAD";

#if LCR_CALIBRATION_DEBUG
  Debug.println();
  Debug.print("LCR calibration sweep: ");
  Debug.println(standardName);
#endif

  for (uint8_t pointIndex = 0;
       pointIndex < LCR_FREQUENCY_CALIBRATION_COUNT;
       pointIndex++) {

    uint32_t frequency =
      lcrFrequencyCalibration[pointIndex].frequency;

    LCRCalibrationCapturePoint &point =
      capture.points[pointIndex];

    point.frequency = frequency;
    point.measurement.re = 0.0f;
    point.measurement.im = 0.0f;
    point.valid = false;

    // Set the physical excitation frequency for this calibration anchor.
    // The setter also provides the required analog settling delay whenever
    // the excitation frequency changes.
    setLCRGeneratorFrequency(frequency);

    // Probe the voltage PGA ranges before retaining calibration captures.
    // Choose the first safe gain that reaches the preferred ADC amplitude.
    // If no gain reaches the target, retain the highest safe gain.
    LCRPGAGain selectedVoltagePga = LCR_PGA_GAIN_1;
    bool foundSafeGain = false;

    for (uint8_t gainIndex = 0;
         gainIndex < LCR_PGA_GAIN_COUNT;
         gainIndex++) {

      LCRPGAGain probeGain = voltagePgaGains[gainIndex];

      selectLCRVoltagePGAGain(probeGain);
      delay(2);

      float probeAmplitudeSum = 0.0f;
      uint8_t validProbes = 0;
      bool unsafeGain = false;

      for (uint8_t probe = 0; probe < PGA_PROBE_COUNT; probe++) {
        LCRPhasor probeImpedance;
        LCRCaptureQuality probeQuality = {};

        if (!measureLCRHardwareImpedance(
              frequency,
              feedbackResistance,
              probeImpedance,
              probeQuality)) {
          continue;
        }

        if (probeQuality.voltage.saturated ||
            probeQuality.voltage.headroomLimited) {
          unsafeGain = true;
          break;
        }

        probeAmplitudeSum += probeQuality.voltage.amplitude;
        validProbes++;
      }

      if (unsafeGain)
        break;

      if (validProbes == 0)
        continue;

      float probeAmplitude = probeAmplitudeSum / validProbes;

#if LCR_CALIBRATION_DEBUG
      Debug.print("LCR calibration PGA probe: ");
      Debug.print(standardName);
      Debug.print("  f=");
      Debug.print(frequency);
      Debug.print(" Hz  V-PGA=");
      Debug.print(getLCRPGAGainLabel(probeGain));
      Debug.print("  Vamp=");
      Debug.println(probeAmplitude, 2);
#endif

      selectedVoltagePga = probeGain;
      foundSafeGain = true;

      if (probeAmplitude >= PGA_TARGET_AMPLITUDE)
        break;
    }

    if (!foundSafeGain) {
#if LCR_CALIBRATION_DEBUG
      Debug.print("LCR calibration FAILED at ");
      Debug.print(frequency);
      Debug.println(" Hz: no safe V-PGA");
#endif

      clearLCRCalibrationStandard(capture);
      return false;
    }

    selectLCRVoltagePGAGain(selectedVoltagePga);
    delay(2);

    LCRPhasor currentSum = {0.0f, 0.0f};
    LCRPhasor voltageSum = {0.0f, 0.0f};

    float currentAmplitudeSum = 0.0f;
    float voltageAmplitudeSum = 0.0f;

    uint8_t validCaptures = 0;

    for (uint8_t i = 0; i < CAPTURE_COUNT; i++) {

      // The normal LCR event loop cannot process touchscreen input while this
      // synchronous calibration sweep is running. Poll the active Cancel
      // control between individual hardware acquisitions instead.
      if (checkLCRCalibrationCancel(
            standard,
            cancelArmed)) {

#if LCR_CALIBRATION_DEBUG
        Debug.print("LCR calibration ");
        Debug.print(standardName);
        Debug.println(": cancelled");
#endif

        // A partial standard must never survive cancellation or become
        // eligible for coefficient calculation.
        clearLCRCalibrationStandard(capture);
        drawLCRCalibration();

        return false;
      }

      LCRPhasor impedance;
      LCRCaptureQuality quality = {};
      LCRCalibrationPhasors phasors;

      if (!measureLCRHardwareImpedance(
            frequency,
            feedbackResistance,
            impedance,
            quality,
            &phasors)) {
        continue;
      }

      // Each calibration standard intentionally drives one extreme of the
      // measurement range:
      //
      // OPEN:
      //   Current approaches zero, so require a trustworthy voltage signal.
      //
      // SHORT:
      //   Voltage approaches zero, so require a trustworthy current signal.
      //
      // LOAD:
      //   Both channels must contain useful signal because their ratio
      //   represents the known finite calibration impedance.
      bool requireCurrent =
        standard != LCR_CAL_STANDARD_OPEN;

      bool requireVoltage =
        standard != LCR_CAL_STANDARD_SHORT;

      LCRCaptureUsability usability =
        classifyLCRCapture(
          quality,
          requireCurrent,
          requireVoltage
        );

      if (usability != LCR_CAPTURE_USABLE) {
#if LCR_CALIBRATION_DEBUG
        Debug.print("LCR calibration rejected capture: ");
        Debug.println(static_cast<int>(usability));
#endif
        continue;
      }

      float referencePhase;

      // OPEN current is extremely small, so the voltage channel provides the
      // stable phase reference. SHORT and LOAD use the current channel.
      if (standard == LCR_CAL_STANDARD_OPEN) {
        referencePhase =
          atan2f(phasors.voltage.im, phasors.voltage.re);
      } else {
        referencePhase =
          atan2f(phasors.current.im, phasors.current.re);
      }

      // Rotate both channels by the same phase so their relative phase is
      // preserved while arbitrary generator phase is removed.
      LCRPhasor currentRelative =
        rotateLCRPhasor(
          phasors.current,
          -referencePhase
        );

      LCRPhasor voltageRelative =
        rotateLCRPhasor(
          phasors.voltage,
          -referencePhase
        );

      currentSum.re += currentRelative.re;
      currentSum.im += currentRelative.im;

      voltageSum.re += voltageRelative.re;
      voltageSum.im += voltageRelative.im;

      currentAmplitudeSum += quality.current.amplitude;
      voltageAmplitudeSum += quality.voltage.amplitude;

      validCaptures++;
    }

    // A complete standard requires every frequency anchor. Abort immediately
    // if one anchor cannot produce any valid hardware captures.
    if (validCaptures < MIN_VALID_CAPTURES) {
#if LCR_CALIBRATION_DEBUG
      Debug.print("LCR calibration FAILED at ");
      Debug.print(frequency);
      Debug.print(" Hz: ");
      Debug.print(validCaptures);
      Debug.print("/");
      Debug.print(CAPTURE_COUNT);
      Debug.println(" usable captures");
#endif

      clearLCRCalibrationStandard(capture);
      return false;
    }

    LCRPhasor currentAverage = {
      currentSum.re / validCaptures,
      currentSum.im / validCaptures
    };

    LCRPhasor voltageAverage = {
      voltageSum.re / validCaptures,
      voltageSum.im / validCaptures
    };

    float currentAmplitude = currentAmplitudeSum / validCaptures;
    float voltageAmplitude = voltageAmplitudeSum / validCaptures;

    // Divide only after coherent averaging. This remains especially important
    // for OPEN, whose current channel is close to the ADC noise floor.
    LCRPhasor ratio =
      divideLCRPhasor(
        voltageAverage,
        currentAverage
      );

    float currentSenseResistance =
      feedbackPresets[feedbackPreset].physicalResistance +
      LCR_TIA_INPUT_RESISTANCE;

    point.measurement =
      scaleLCRPhasor(
        ratio,
        -currentSenseResistance /
          LCR_VOLTAGE_DIFF_GAIN
      );

    point.valid = true;

    // Publish completion of this frequency anchor for the Calibration-screen
    // progress indicator.
    capture.completedPoints = pointIndex + 1;

    // Redraw and publish only between complete frequency anchors. Acquisition
    // itself remains uninterrupted during each 32-capture coherent average.
    drawLCRCalibration();
    publishLCRWebUIState();

#if LCR_CALIBRATION_DEBUG
    Debug.print("LCR calibration ");
    Debug.print(standardName);
    Debug.print("  f=");
    Debug.print(frequency);
    Debug.print(" Hz  V-PGA=");
    Debug.print(getLCRPGAGainLabel(lcrSettings.voltagePgaGain));
    Debug.print("  captures=");
    Debug.print(validCaptures);
    Debug.print("/");
    Debug.print(CAPTURE_COUNT);
    Debug.print("  Iamp=");
    Debug.print(currentAmplitude, 2);
    Debug.print("  Vamp=");
    Debug.print(voltageAmplitude, 2);
    Debug.print("  |Z|=");
    Debug.print(
      magnitudeLCRPhasor(point.measurement),
      3
    );
    Debug.print("  phase=");
    Debug.print(
      phaseLCRPhasor(point.measurement),
      3
    );
    Debug.println(" deg");
#endif
  }

  // A technically clean acquisition is not necessarily the requested
  // calibration standard. Reject a completed capture if it is effectively
  // indistinguishable from another standard already retained in RAM.
  if (!validateLCRCalibrationStandardSeparation(
        standard,
        capture)) {

    capture.state = LCR_CAL_CAPTURE_ERROR;

#if LCR_CALIBRATION_DEBUG
    Debug.print("LCR calibration ");
    Debug.print(standardName);
    Debug.println(": ERROR");
#endif

    drawLCRCalibration();
    return false;
  }

  capture.state = LCR_CAL_CAPTURE_VALID;

#if LCR_CALIBRATION_DEBUG
  Debug.print("LCR calibration ");
  Debug.print(standardName);
  Debug.println(": complete");
#endif

  return true;
}


// Perform one physical LCR measurement using the AD9833 excitation source
// and the dual-channel ADC/DMA/Goertzel impedance backend.
MeasurementPoint hardwareMeasurement(const MeasurementSettings &settings)
{
  MeasurementPoint measurement = {};
  measurement.status = LCR_MEASUREMENT_ERROR;

  setLCRGeneratorFrequency(settings.frequency);

  LCRPhasor impedance;
  LCRCaptureQuality quality = {};

  // Use a local copy so autoranging can change the physical feedback range
  // without modifying the caller's const measurement settings.
  float feedbackResistance = settings.feedbackResistance;

#if LCR_FORCE_V_PGA
  selectLCRVoltagePGAGain(LCR_FORCED_V_PGA_GAIN);

#if LCR_CAPTURE_DEBUG
  Debug.print("LCR DEBUG: V-PGA forced to ");
  Debug.print( getLCRPGAGainValue(LCR_FORCED_V_PGA_GAIN), 0);
  Debug.println("x");
#endif
#endif

  // Autoranging starts from the currently selected feedback range.
  //
  // LIVE measurements therefore retain the previous successful range and
  // move only when the measured current signal requires a different range.
  if (settings.autoRange) {
    int8_t currentPreset =
      getLCRFeedbackPresetIndex(feedbackResistance);

    // Fall back to the lowest range if the configured resistance does not
    // correspond to one of the calibrated feedback presets.
    if (currentPreset < 0) {
      selectLCRFeedbackPreset(0);
      feedbackResistance = feedbackPresets[0].effectiveResistance;
    }
  }

  for (uint8_t attempt = 0; attempt < FEEDBACK_PRESET_COUNT; attempt++) {

    if (!measureLCRHardwareImpedance( settings.frequency,
                                      feedbackResistance,
                                      impedance,
                                      quality)) {
      return measurement;
    }

    // Manual range mode uses the requested range without changing it.
    if (!settings.autoRange)
      break;

    int8_t currentPreset =
      getLCRFeedbackPresetIndex(feedbackResistance);

    if (currentPreset < 0)
      break;

#if LCR_CAPTURE_DEBUG
    Debug.print("LCR autorange probe: current=");
    Debug.print(currentPreset);
    Debug.print(" amplitude=");
    Debug.print(quality.current.amplitude, 2);
    Debug.print(" saturated=");
    Debug.println(
      quality.current.saturated ? "yes" : "no"
    );
#endif

    // A clean signal above the preferred window may not require this much
    // TIA gain. Probe one lower range and keep it only if the current signal
    // remains strong enough for a useful measurement.
    if (!quality.current.saturated &&
        quality.current.amplitude > LCR_AUTORANGE_TARGET_HIGH &&
        quality.current.amplitude <= LCR_AUTORANGE_HIGH &&
        currentPreset > 0) {

      int8_t higherPreset = currentPreset;
      float higherFeedbackResistance = feedbackResistance;
      LCRPhasor higherImpedance = impedance;
      LCRCaptureQuality higherQuality = quality;

      currentPreset--;

      selectLCRFeedbackPreset(currentPreset);
      feedbackResistance =
        feedbackPresets[currentPreset].effectiveResistance;

      delay(2);

      if (!measureLCRHardwareImpedance(
            settings.frequency,
            feedbackResistance,
            impedance,
            quality)) {
        return measurement;
      }

      // Keep probing downward while the lower range still provides enough
      // current-channel amplitude for a useful measurement.
      if (quality.current.amplitude >= LCR_AUTORANGE_LOW)
        continue;

      // The lower range sacrificed too much current-channel signal. Restore
      // the previous range and its already captured result without requiring
      // another ADC acquisition.
      selectLCRFeedbackPreset(higherPreset);
      feedbackResistance = higherFeedbackResistance;
      impedance = higherImpedance;
      quality = higherQuality;

      break;
    }

    // A saturated or excessively large current signal means this Rref is
    // unusable. Return to the previous safe range.
    if (quality.current.saturated ||
        quality.current.amplitude > LCR_AUTORANGE_HIGH) {

      // The lowest Rref is already unusable, so there is no safer range.
      if (currentPreset == 0) {
        measurement.frequency = settings.frequency;
        measurement.status = LCR_MEASUREMENT_ERROR;
        return measurement;
      }

      currentPreset--;

      selectLCRFeedbackPreset(currentPreset);

      feedbackResistance =
        feedbackPresets[currentPreset].effectiveResistance;

      delay(2);

      // Recapture at the restored safe range so the impedance result matches
      // the physical range that will actually be used.
      if (!measureLCRHardwareImpedance(
            settings.frequency,
            feedbackResistance,
            impedance,
            quality)) {
        return measurement;
      }

      break;
    }

    // The current signal is inside the preferred measurement region. Retain
    // this range rather than increasing TIA gain unnecessarily.
    if (quality.current.amplitude >= LCR_AUTORANGE_LOW)
      break;

    // The highest Rref is already selected, so no additional TIA gain is
    // available. Distinguish a weak but measurable DUT from an open circuit.
    if (currentPreset == FEEDBACK_PRESET_COUNT - 1) {

      if (quality.current.amplitude < LCR_OL_CURRENT_MIN) {
        measurement.frequency = settings.frequency;
        measurement.status = LCR_MEASUREMENT_OL;
        return measurement;
      }

      // The signal is below the preferred autorange target but remains
      // measurable. Keep the best available Rref and continue.
      break;
    }

    // Current signal is still weak. Move up one Rref range and retry.
    currentPreset++;

    selectLCRFeedbackPreset(currentPreset);

    feedbackResistance =
      feedbackPresets[currentPreset].effectiveResistance;

    delay(2);
  }

#if !LCR_FORCE_V_PGA
  // Start voltage autoranging from the previously successful gain.
  //
  // Move downward if ADC headroom is limited. Move upward if the voltage
  // signal is too weak. Otherwise retain the current gain.
  if (settings.autoVoltagePga) {
    uint8_t gainIndex =
      static_cast<uint8_t>(settings.voltagePgaGain);

    if (gainIndex >= LCR_V_PGA_AUTORANGE_GAIN_COUNT)
      gainIndex = 0;

    while (true) {

      LCRPGAGain gain =
        static_cast<LCRPGAGain>(gainIndex);

#if LCR_CAPTURE_DEBUG
      Debug.print("LCR V autorange probe: gain=");
      Debug.print(getLCRPGAGainValue(gain), 0);
      Debug.print("x amplitude=");
      Debug.print(quality.voltage.amplitude, 2);
      Debug.print(" saturated=");
      Debug.print(
        quality.voltage.saturated ? "yes" : "no"
      );
      Debug.print(" headroom=");
      Debug.println(
        quality.voltage.headroomLimited ? "limited" : "safe"
      );
#endif

      // Too much gain. Move down one step and recapture.
      if (quality.voltage.headroomLimited && gainIndex > 0) {
        gainIndex--;
      }

      // Signal is weak. Move up one step and recapture.
      else if (quality.voltage.amplitude < LCR_V_AUTORANGE_LOW &&
               gainIndex < LCR_V_PGA_AUTORANGE_GAIN_COUNT - 1) {
        gainIndex++;
      }

      // Current gain is suitable.
      else {
        break;
      }

      gain = static_cast<LCRPGAGain>(gainIndex);

      selectLCRVoltagePGAGain(gain);

      delay(2);

      if (!measureLCRHardwareImpedance(
            settings.frequency,
            feedbackResistance,
            impedance,
            quality)) {
        return measurement;
      }
    }
  }
#endif

  LCRPhasor rawImpedance = impedance;

  int8_t feedbackPreset =
    getLCRFeedbackPresetIndex(feedbackResistance);

  // Select the three-term Open/Short/Load calibration coefficients for the
  // frequency and analog configuration used by this measurement.
  LCRCalibrationCoefficients coefficients =
    getLCRCalibration(
      settings.frequency,
      settings.voltagePgaGain,
      feedbackPreset
    );

  impedance =
    applyLCRCalibration(
      impedance,
      coefficients
    );

#if LCR_CALIBRATION_DEBUG
  Debug.print("LCR CAL raw: |Z|=");
  Debug.print(magnitudeLCRPhasor(rawImpedance), 3);

  Debug.print(" phase=");
  Debug.print(phaseLCRPhasor(rawImpedance), 3);

  Debug.print("  corrected: |Z|=");
  Debug.print(magnitudeLCRPhasor(impedance), 3);

  Debug.print(" phase=");
  Debug.println(phaseLCRPhasor(impedance), 3);
#endif


  measurement.frequency = settings.frequency;
  measurement.resistance = impedance.re;
  measurement.reactance = impedance.im;
  measurement.impedance = magnitudeLCRPhasor(impedance);
  measurement.phaseDeg = phaseLCRPhasor(impedance);

  // Series-equivalent quantities derived from complex impedance.
  calculateLCREquivalentModel(measurement);

  measurement.status = LCR_MEASUREMENT_VALID;
  return measurement;
}


// Measurement engine interface.
//
// Dispatches a single measurement request to either the simulation
// backend or the hardware backend. The GUI calls only this function
// and does not need to know where the data originated.
MeasurementPoint measureImpedance(const MeasurementSettings &settings)
{
  switch (lcrBackend) {

    case LCR_BACKEND_SIMULATION:
      return simulatedMeasurement(settings);

    case LCR_BACKEND_HARDWARE:
      return hardwareMeasurement(settings);

    default:
      return simulatedMeasurement(settings);
  }
}



// Enter the LCR analyzer and transfer ADC ownership from Scope to LCR.
void enterLCRMode()
{
#if LCR_CAPTURE_DEBUG
  Debug.print("LCR Sweep sprite at mode entry: ");
  Debug.println(lcrSweepSprite.created() ? "yes" : "no");

  Debug.print("LCR Measure sprite at mode entry: ");
  Debug.println(lcrValueSprite.created() ? "yes" : "no");

  Debug.print("LCR free heap at mode entry: ");
  Debug.println(rp2040.getFreeHeap());
#endif

  // Stop Scope acquisition before LCR changes shared ADC state.
  stopScopeAdc();
  lcrCaptureFailureDumped = false;

  instrumentMode = MODE_LCR;
  // Persist the user's instrument selection using the existing delayed EEPROM
  // save mechanism rather than writing flash immediately on every mode change.
  saveTimer = 5000;
  lcrTab = LCR_TAB_MEASURE;

  // The touch that selected LCR on the Scope screen may still be held.
  // Ignore physical LCR touches until that finger has been released.
  lcrWaitForTouchRelease = true;

  // LCR now owns the measurement hardware, so restore the previously
  // programmed AD9833 excitation signal for Measure and Sweep operation.
  lcrDDS.start();

  // Normal operation begins with continuous measurement enabled.
  lcrMeasureState = LCR_MEASURE_LIVE;

  lcrSweepState = LCR_SWEEP_SETUP;
  lcrFrequencyTarget = LCR_FREQ_MEASURE;
  lcrUIState = LCR_UI_NORMAL;
  lcrDisplayDirty = true;

  initializeLCR();
  initializeLCRCapture();

  // Restore the instrument calibration before normal LCR measurements begin.
  // A missing, incompatible, or corrupt block leaves the analyzer uncalibrated
  // and preserves the existing identity-correction behavior.
  bool storedCalibrationLoaded = loadLCRCalibration();

#if LCR_CALIBRATION_DEBUG
  // Report the persistent calibration state when the LCR subsystem is
  // initialized. Calibration belongs to the LCR instrument rather than the
  // generic Scope startup path.
  Debug.print("LCR calibration storage: ");
  Debug.println(
    storedCalibrationLoaded ? "valid" : "not calibrated"
  );

  Debug.print("sizeof LCRCalibrationCapturePoint = ");
  Debug.println(sizeof(LCRCalibrationCapturePoint));

  Debug.print("sizeof LCRCalibrationStandardCapture = ");
  Debug.println(sizeof(LCRCalibrationStandardCapture));

  Debug.print("sizeof LCRCalibrationPayload = ");
  Debug.println(sizeof(LCRCalibrationPayload));

  Debug.print("sizeof LCRCalibrationHeader = ");
  Debug.println(sizeof(LCRCalibrationHeader));
#endif

#if LCR_RUN_CHANNEL_MATCH_TEST
  // Characterize relative ADC-channel gain and phase before normal LCR use.
  runLCRChannelMatchTest();
#endif

  drawLCRScreen();
  publishLCRWebUIState();
}


// Exit the LCR analyzer, release the shared ADC, and restore Scope ownership.
void exitLCRMode()
{
  // Scope is reclaiming the analog inputs, so power down the AD9833
  // excitation source before restoring the oscilloscope ADC configuration.
  // Frequency and phase registers remain programmed for the next LCR session.
  lcrDDS.stop();

  // Stop any LCR conversion that may still be active.
  adc_run(false);
  adc_set_round_robin(0);
  adc_fifo_drain();

  // Restore the ADC configuration expected by the oscilloscope.
  restoreScopeAdc();

  // The touch that selected Back may still be held when Scope regains control.
  // Ignore Scope touchscreen input until that physical touch is released.
  scopeWaitForTouchRelease = true;

  instrumentMode = MODE_SCOPE;

  // Persist the user's instrument selection using the existing delayed EEPROM
  // save mechanism rather than writing flash immediately on every mode change.
  saveTimer = 5000;

  display.fillScreen(BGCOLOR);
  DrawText();
}


// Dispatch one logical touch coordinate through the active LCR screen.
// Physical TFT touches and browser-canvas touches share this path so both
// interfaces operate the same instrument controls and navigation.
void handleLCRInputTouch(uint16_t x, uint16_t y)
{
  // NumberPad has exclusive touchscreen ownership while the Calibration LOAD
  // editor is active. Handle completion here so the generic NumberPad remains
  // unaware of LCR settings or screen behavior.
  if (lcrCalibrationEditingLoad &&
      numberPadIsActive()) {

    NumberPadResult result =
      handleNumberPadTouch(x, y);

    if (result == NUMBER_PAD_ACCEPTED) {
      // Commit the new LOAD resistance only after NumberPad has validated it.
      lcrCalibrationLoadResistance =
        getNumberPadValue();
 
      // Every retained LOAD frequency point belongs to the previous known
      // resistance. Changing that resistance invalidates the complete LOAD
      // calibration dataset.
      clearLCRCalibrationStandard(lcrCalibrationLoad);

      lcrCalibrationEditingLoad = false;
      lcrDisplayDirty = true;

      drawLCRScreen();
    }
    else if (result == NUMBER_PAD_CANCELLED) {
      // Cancel leaves the previously configured LOAD resistance unchanged.
      lcrCalibrationEditingLoad = false;
      lcrDisplayDirty = true;

      drawLCRScreen();
    }
    return;
  }

  //
  // Top-level analyzer tabs
  //
  if (pointInLCRRect(x, y, lcrLayout.tabs)) {
    handleLCRTabTouch(x, y);
    return;
  }

  //
  // Modal selectors
  //
  // These must be processed before controls on the underlying tab.
  //
  if (lcrUIState == LCR_UI_FREQ_SELECT) {
    handleLCRFrequencySelectorTouch(x, y);
    return;
  }

  if (lcrUIState == LCR_UI_REF_SELECT) {
    handleLCRFeedbackSelectorTouch(x, y);
    return;
  }

  if (lcrUIState == LCR_UI_MORE_SELECT) {
    handleLCRMoreSelectorTouch(x, y);
    return;
  }

  if (lcrUIState == LCR_UI_PGA_SELECT) {
    handleLCRPGASelectorTouch(x, y);
    return;
  }

  if (lcrUIState == LCR_UI_SWEEP_MODE_SELECT) {
    handleLCRSweepModeSelectorTouch(x, y);
    return;
  }

  if (lcrUIState == LCR_UI_SWEEP_STEP_SELECT) {
    handleLCRSweepStepSelectorTouch(x, y);
    return;
  }

  if (lcrUIState == LCR_UI_SWEEP_DENSITY_SELECT) {
    handleLCRSweepDensitySelectorTouch(x, y);
    return;
  }

  if (lcrUIState == LCR_UI_SWEEP_PLOT_SELECT) {
    handleLCRSweepPlotSelectorTouch(x, y);
    return;
  }

  if (lcrUIState == LCR_UI_ABOUT) {
    handleLCRAboutTouch(x, y);
    return;
  }

  //
  // Calibration Controls
  //

  // Calibration owns all non-tab touchscreen coordinates while its normal
  // screen is active. Some controls intentionally extend below the generic
  // content rectangle, so restricting dispatch to lcrLayout.content would make
  // the lower SHORT/LOAD controls unreachable.
  if (lcrTab == LCR_TAB_CALIBRATION &&
      lcrUIState == LCR_UI_NORMAL) {

    handleLCRCalibrationTouch(x, y);
    return;
  }

  //
  // Settings controls
  //
  if (lcrTab == LCR_TAB_SETTINGS &&
      lcrUIState == LCR_UI_NORMAL &&
      pointInLCRRect(x, y, lcrLayout.content)) {

    handleLCRSettingsTouch(x, y);
    return;
  }

  //
  // Sweep Running controls
  //
  if (lcrTab == LCR_TAB_SWEEP &&
      lcrSweepState == LCR_SWEEP_RUNNING &&
      lcrUIState == LCR_UI_NORMAL) {

    handleLCRSweepRunningTouch(x, y);
    return;
  }

  //
  // Sweep Results controls
  //
  if (lcrTab == LCR_TAB_SWEEP &&
      lcrSweepState == LCR_SWEEP_RESULTS &&
      lcrUIState == LCR_UI_NORMAL) {

    handleLCRSweepResultsTouch(x, y);
    return;
  }

  //
  // Sweep Setup controls
  //
  if (lcrTab == LCR_TAB_SWEEP &&
      lcrSweepState == LCR_SWEEP_SETUP &&
      lcrUIState == LCR_UI_NORMAL &&
      pointInLCRRect(x, y, lcrLayout.content)) {

    handleLCRSweepSetupTouch(x, y);
    return;
  }

  //
  // Sweep Setup action
  //
  if (lcrTab == LCR_TAB_SWEEP &&
      lcrSweepState == LCR_SWEEP_SETUP &&
      lcrUIState == LCR_UI_NORMAL &&
      pointInLCRRect(x, y, lcrLayout.footer)) {

    handleLCRSweepFooterTouch(x, y);
    return;
  }

  //
  // Measure soft keys
  //
  if (lcrTab == LCR_TAB_MEASURE &&
      lcrUIState == LCR_UI_NORMAL &&
      pointInLCRRect(x, y, lcrLayout.footer)) {

    handleMeasureSoftKeyTouch(x, y);
    return;
  }
}


// Consume one pending browser touch and route it through the same coordinate
// dispatcher used by the physical TFT touchscreen.
void processLCRWebTouch()
{
  if (!lcrWebTouch.pending)
    return;

  uint16_t x = lcrWebTouch.x;
  uint16_t y = lcrWebTouch.y;

  //
  // Consume the request before dispatching it so a handler that changes
  // instrument state cannot accidentally cause the same touch to repeat.
  //
  lcrWebTouch.pending = false;

#if LCR_CAPTURE_DEBUG
  Debug.print("LCR web touch: x=");
  Debug.print(x);
  Debug.print(" y=");
  Debug.println(y);
#endif

  handleLCRInputTouch(x, y);

  // Publish any navigation or selector change caused by the browser touch.
  if (instrumentMode == MODE_LCR)
    publishLCRWebUIState();
}


// Apply a browser-requested instrument change on Core 0 so ADC, display,
// generator, and touch ownership follow the normal physical navigation path.
void processLCRWebModeRequest()
{
  if (!lcrWebModeRequest.pending)
    return;

  uint8_t requestedMode = lcrWebModeRequest.mode;
  lcrWebModeRequest.pending = false;

  if (requestedMode == MODE_LCR && instrumentMode != MODE_LCR) {
    enterLCRMode();
    return;
  }

  if (requestedMode == MODE_SCOPE && instrumentMode != MODE_SCOPE)
    exitLCRMode();
}


// Main LCR instrument task.
// Handles Measure acquisition/display updates and routes touchscreen input
// according to the active tab and UI state. Modal selectors receive touch
// input before the controls on the underlying Measure or Sweep screens.
void updateLCR()
{
  static uint32_t lastDisplayUpdate = 0;
  static uint32_t lastMeasurementUpdate = 0;
  static bool lastPressed = false;

  uint32_t now = millis();

  // Process browser-generated touches on Core 0 before normal LCR activity.
  processLCRWebTouch();

  // Active Sweep execution
  if (lcrTab == LCR_TAB_SWEEP && lcrSweepState == LCR_SWEEP_RUNNING) {
    updateLCRSweep();
  }

  // Stream completed Sweep results to Core 1 without blocking the LCR task.
  updateLCRWebSweepResults();

  //
  // Measure acquisition and display update
  //

  if (lcrTab == LCR_TAB_MEASURE &&
      lcrMeasureState == LCR_MEASURE_LIVE &&
      lcrUIState == LCR_UI_NORMAL &&
      now - lastMeasurementUpdate >= LCR_MEASURE_INTERVAL_MS) {

    lastMeasurementUpdate = now;

    // Acquire into a temporary object so a transient capture failure cannot
    // overwrite the last trustworthy measurement shown on either front panel.
    MeasurementPoint newMeasurement =
      measureImpedance(lcrSettings);

    // A hardware capture failure may force LIVE Measure into HOLD.
    // Synchronize both front panels immediately when that occurs.
    if (lcrMeasureState == LCR_MEASURE_HOLD) {
      drawMeasureSoftKeys();
      publishLCRWebUIState();
    }
    else if (newMeasurement.status != LCR_MEASUREMENT_ERROR) {

      // Commit only a completed measurement. A transient acquisition error
      // leaves the previous valid/OL result visible while LIVE retries.
      lcrMeasurement = newMeasurement;

      // Publish only completed measurements to the browser.
      if (lcrMeasurement.status == LCR_MEASUREMENT_VALID ||
          lcrMeasurement.status == LCR_MEASUREMENT_OL) {

        publishLCRWebMeasurement(
          lcrMeasurement,
          lcrSettings
        );
      }

      if (lcrDisplayDirty ||
          now - lastDisplayUpdate >= LCR_DISPLAY_INTERVAL_MS) {

        lastDisplayUpdate = now;
        lcrDisplayDirty = false;

        updateLCRDisplay(
          lcrMeasurement,
          lcrSettings
        );
      }
    }
  }

  //
  // Touch detection
  //

  uint16_t x = 0;
  uint16_t y = 0;

  bool pressed = readTouch(x, y);

  // When LCR was entered by touchscreen, consume the remainder of that
  // physical press before allowing any LCR control to respond.
  if (lcrWaitForTouchRelease) {
    if (!pressed) {
      lcrWaitForTouchRelease = false;
      lastPressed = false;
    }

    return;
  }

  // Require the screen to be released before accepting another touch.
  if (!pressed) {
    lastPressed = false;
    return;
  }

  if (lastPressed)
    return;

  lastPressed = true;

  handleLCRInputTouch(x, y);

  // Publish any navigation, selector, or setting change caused by the
  // physical touchscreen so the browser follows the TFT front panel.
  if (instrumentMode == MODE_LCR)
    publishLCRWebUIState();
}


// Clear a measurement value before drawing a new one.
//
// This prevents remnants of previous values from remaining on the
// display when the number of digits changes.
void clearValueField(int x, int y, int width = 120)
{
  display.fillRect(x, y, width, 10, BGCOLOR);
}


// Initialize the AD9833 excitation source on the dedicated SPI0 bus.
// The generator starts at 1 kHz so hardware operation can be verified
// independently before integrating the LCR measurement backend.
void initializeLCRGenerator()
{
  SPI.setSCK(AD9833_SCK_PIN);
  SPI.setTX(AD9833_DATA_PIN);
  SPI.setRX(NOPIN);

  // Defaulting to 1kHz out of the generator, and setting the semaphore
  // lcrGeneratorFrequency to match so we aren't constantly resetting ourselves
  // on every pass.
  lcrDDS.begin(1000);
  lcrGeneratorFrequency = 1000;

  // The AD9833 belongs exclusively to the LCR instrument. Keep its DAC and
  // internal clock powered down after initialization so Scope/FFT operation
  // is not contaminated by the LCR excitation signal.
  lcrDDS.stop();

#if LCR_CAPTURE_DEBUG
  Debug.println("LCR AD9833 initialized at 1 kHz");
#endif
}


// Configure clk_adc for the higher-rate LCR acquisition path.
//
// clk_adc is sourced directly from PLL_SYS so the validated 192-cycle
// conversion period provides up to 1 MS/s aggregate round-robin sampling.
void configureLCRAdcClock()
{
  uint32_t systemClock = clock_get_hz(clk_sys);

  clock_configure(
    clk_adc,
    0,
    CLOCKS_CLK_ADC_CTRL_AUXSRC_VALUE_CLKSRC_PLL_SYS,
    systemClock,
    systemClock / LCR_ADC_CLK_DIV
  );

  // Use the actual configured clock when calculating the acquisition ceiling.
  lcrAdcClockHz = clock_get_hz(clk_adc);

  lcrAdcMaxAggregateRate =
    static_cast<float>(lcrAdcClockHz) / LCR_ADC_MIN_PERIOD_CYCLES;

#if LCR_CAPTURE_DEBUG
  Debug.print("LCR clk_sys: ");
  Debug.print(systemClock / 1000000.0f, 2);
  Debug.println(" MHz");

  Debug.print("LCR clk_adc: ");
  Debug.print(lcrAdcClockHz / 1000000.0f, 2);
  Debug.println(" MHz");

  Debug.print("LCR ADC aggregate ceiling: ");
  Debug.print(lcrAdcMaxAggregateRate / 1000.0f, 1);
  Debug.println(" kS/s");
#endif
}


// Initialize the RP2040 ADC and DMA resources used by the LCR capture path.
// ADC0 and ADC1 are sampled round-robin and transferred directly from the
// ADC FIFO into an interleaved RAM buffer.
void initializeLCRCapture()
{
  configureLCRAdcClock(); // Adjust for higher freq measurements

  adc_init();

  adc_gpio_init(LCR_ADC_TOTAL_PIN);
  adc_gpio_init(LCR_ADC_DUT_PIN);

  adc_set_round_robin(0);
  adc_select_input(LCR_ADC_CH_TOTAL);

  adc_fifo_setup(
    true,   // Enable FIFO
    true,   // Enable DMA request
    1,      // DMA request when at least one sample is present
    false,  // Do not set ERR bit in sample data
    false   // Keep full 12-bit ADC samples
  );

  adc_fifo_drain();

  if (lcrAdcDmaChannel < 0)
    lcrAdcDmaChannel = dma_claim_unused_channel(true);

#if LCR_CAPTURE_DEBUG
  Debug.print("LCR ADC DMA channel: ");
  Debug.println(lcrAdcDmaChannel);
#endif
}


// Calculate the actual ADC timing and record length for one measurement point.
// An integer ADC divisor avoids fractional-period dither, and all downstream
// processing uses the achieved sample rate rather than the requested rate.
LCRCapturePlan calculateLCRCapturePlan(uint32_t frequency)
{
  LCRCapturePlan plan = {};
  plan.frequency = frequency;

  if (frequency == 0 || lcrAdcClockHz == 0)
    return plan;

  float targetAggregateRate =
    2.0f * LCR_TARGET_SAMPLES_PER_CYCLE * frequency;

  if (targetAggregateRate > lcrAdcMaxAggregateRate)
    targetAggregateRate = lcrAdcMaxAggregateRate;

  if (targetAggregateRate < 1.0f)
    targetAggregateRate = 1.0f;

  //
  // Nyquist avoidance.
  //
  // targetAggregateRate contains samples from both round-robin channels, so
  // the per-channel rate is half of it.
  //
  float targetChannelRate = targetAggregateRate / 2.0f;
  float targetSamplesPerCycle =
    targetChannelRate / static_cast<float>(frequency);

  if (targetSamplesPerCycle > LCR_NYQUIST_AVOID_SPC_LOW &&
      targetSamplesPerCycle < LCR_NYQUIST_AVOID_SPC_HIGH) {

    // Nyquist spike troubleshooting
#if LCR_CAPTURE_DEBUG
    Debug.print("LCR Nyquist avoid: ");
    Debug.print(frequency);
    Debug.print(" Hz  normal_spc=");
    Debug.print(targetSamplesPerCycle, 3);
    Debug.print(" -> target_spc=");
    Debug.println(LCR_NYQUIST_SAFE_SPC, 3);
#endif

    // Move the excitation away from exactly two samples/cycle. We deliberately
    // move to the aliased side because measurements above Nyquist have
    // otherwise remained stable in the validated POC and integrated resistor
    // tests.
    targetAggregateRate =
      2.0f * LCR_NYQUIST_SAFE_SPC * static_cast<float>(frequency);

    // Never exceed the normal ADC acquisition ceiling.
    if (targetAggregateRate > lcrAdcMaxAggregateRate)
      targetAggregateRate = lcrAdcMaxAggregateRate;
  }

  // One ADC conversion occupies (div + 1) clk_adc cycles. The hardware
  // conversion floor is 96 cycles.
  float divisor = static_cast<float>(lcrAdcClockHz) /
                  targetAggregateRate - 1.0f;

  if (divisor < LCR_ADC_MIN_PERIOD_CYCLES - 1)
    divisor = LCR_ADC_MIN_PERIOD_CYCLES - 1;

  if (divisor > 65535.0f)
    divisor = 65535.0f;

  uint32_t integerDivisor = static_cast<uint32_t>(divisor + 0.5f);
  uint32_t periodCycles = integerDivisor + 1;

  plan.adcClockDiv = static_cast<float>(integerDivisor);
  plan.aggregateSampleRate =
    static_cast<float>(lcrAdcClockHz) / periodCycles;

  plan.channelSampleRate = plan.aggregateSampleRate / 2.0f;
  plan.samplesPerCycle = plan.channelSampleRate / frequency;

  // Choose the record length using the same cycle-based algorithm as the
  // validated standalone POC.
  uint32_t ceiling = LCR_CAPTURE_MAX_SAMPLES;

  if (LCR_MAX_POINT_MS > 0) {
    uint32_t budgetSamples = static_cast<uint32_t>(
      plan.channelSampleRate * static_cast<float>(LCR_MAX_POINT_MS) * 1.0e-3f
    );

    if (budgetSamples < ceiling)
      ceiling = budgetSamples;
  }

  if (ceiling > LCR_CAPTURE_MAX_SAMPLES)
    ceiling = LCR_CAPTURE_MAX_SAMPLES;

  if (ceiling < LCR_CAPTURE_MIN_SAMPLES)
    ceiling = LCR_CAPTURE_MIN_SAMPLES;

  uint32_t cycles = LCR_TARGET_CYCLES;

  uint32_t minimumCycles = static_cast<uint32_t>(
    ceilf(static_cast<float>(LCR_CAPTURE_MIN_SAMPLES) /
          plan.samplesPerCycle)
  );

  if (minimumCycles > cycles)
    cycles = minimumCycles;

  uint32_t maximumCycles = static_cast<uint32_t>(
    floorf(static_cast<float>(ceiling) / plan.samplesPerCycle)
  );

  if (maximumCycles < 1)
    maximumCycles = 1;

  if (cycles > maximumCycles)
    cycles = maximumCycles;

  long samples = lroundf(
    static_cast<float>(cycles) * plan.samplesPerCycle
  );

  if (samples < 3)
    samples = 3;

  if (samples > LCR_CAPTURE_MAX_SAMPLES)
    samples = LCR_CAPTURE_MAX_SAMPLES;

  plan.samplesPerChannel = static_cast<uint16_t>(samples);

  return plan;
}

#if LCR_CAPTURE_DEBUG
// Dump ADC/DMA state once when the capture path first develops a real FIFO
// error. The state is captured before another measurement can disturb it.
void printLCRCaptureFailureState(uint32_t frequency,
                                 const LCRCapturePlan &plan,
                                 uint32_t fifoStatus)
{
  Debug.println();
  Debug.println("=== LCR CAPTURE FAILURE STATE ===");

  Debug.print("frequency: ");
  Debug.print(frequency);
  Debug.println(" Hz");

  Debug.print("DMA channel: ");
  Debug.println(lcrAdcDmaChannel);

  Debug.print("DMA busy: ");
  Debug.println(dma_channel_is_busy(lcrAdcDmaChannel) ? "yes" : "no");

  Debug.print("DMA transfer_count: ");
  Debug.println(dma_hw->ch[lcrAdcDmaChannel].transfer_count);

  Debug.print("DMA CTRL_TRIG: 0x");
  Debug.println(dma_hw->ch[lcrAdcDmaChannel].ctrl_trig, HEX);

  Debug.print("ADC CS: 0x");
  Debug.println(adc_hw->cs, HEX);

  Debug.print("ADC FCS: 0x");
  Debug.println(fifoStatus, HEX);

  Debug.print("ADC FIFO level: ");
  Debug.println(
    (fifoStatus & ADC_FCS_LEVEL_BITS) >> ADC_FCS_LEVEL_LSB
  );

  Debug.print("ADC OVER: ");
  Debug.println(
    (fifoStatus & ADC_FCS_OVER_BITS) ? "yes" : "no"
  );

  Debug.print("ADC UNDER: ");
  Debug.println(
    (fifoStatus & ADC_FCS_UNDER_BITS) ? "yes" : "no"
  );

  Debug.print("samples/channel: ");
  Debug.println(plan.samplesPerChannel);

  Debug.print("capture time: ");
  Debug.print(plan.captureTimeUs);
  Debug.println(" us");

  Debug.print("programmed aggregate rate: ");
  Debug.print(plan.aggregateSampleRate / 1000.0f, 1);
  Debug.println(" kS/s");

  Debug.print("measured aggregate rate: ");
  Debug.print(plan.measuredAggregateRate / 1000.0f, 1);
  Debug.println(" kS/s");

  Debug.print("clk_adc: ");
  Debug.print(clock_get_hz(clk_adc));
  Debug.println(" Hz");

  Debug.print("plan adcClockDiv: ");
  Debug.println(plan.adcClockDiv, 6);

  Debug.print("ADC DIV register: 0x");
  Debug.println(adc_hw->div, HEX);

  Debug.print("ADC DIV integer: ");
  Debug.println(
    (adc_hw->div & ADC_DIV_INT_BITS) >> ADC_DIV_INT_LSB
  );

  Debug.print("ADC DIV frac: ");
  Debug.println(
    (adc_hw->div & ADC_DIV_FRAC_BITS) >> ADC_DIV_FRAC_LSB
  );

  Debug.print("ADC FCS THRESH: ");
  Debug.println(
    (fifoStatus & ADC_FCS_THRESH_BITS) >> ADC_FCS_THRESH_LSB
  );

  Debug.print("ADC FCS DREQ_EN: ");
  Debug.println(
    (fifoStatus & ADC_FCS_DREQ_EN_BITS) ? "yes" : "no"
  );

  Debug.println("DMA channel states:");

  for (uint8_t ch = 0; ch < NUM_DMA_CHANNELS; ch++) {
    uint32_t ctrl = dma_hw->ch[ch].ctrl_trig;

    Debug.print("  ch");
    Debug.print(ch);

    Debug.print(" busy=");
    Debug.print(
      (ctrl & DMA_CH0_CTRL_TRIG_BUSY_BITS) ? 1 : 0
    );

    Debug.print(" count=");
    Debug.print(dma_hw->ch[ch].transfer_count);

    Debug.print(" ctrl=0x");
    Debug.println(ctrl, HEX);
  }

  Debug.print("DMA INTR: 0x");
  Debug.println(dma_hw->intr, HEX);

  Debug.print("DMA INTE0: 0x");
  Debug.println(dma_hw->inte0, HEX);

  Debug.print("DMA INTS0: 0x");
  Debug.println(dma_hw->ints0, HEX);

  Debug.print("DMA INTE1: 0x");
  Debug.println(dma_hw->inte1, HEX);

  Debug.print("DMA INTS1: 0x");
  Debug.println(dma_hw->ints1, HEX);

  Debug.println("=== END CAPTURE FAILURE STATE ===");
  Debug.println();
}
#endif


// Mark the short ADC/DMA acquisition interval as timing-critical.
//
// Do not perform display updates, network transfers, Scope acquisition,
// or other avoidable high-bandwidth work while this flag is set.
//
// We deliberately do not disable interrupts or lock out the other RP2040
// core here. Those are stronger measures that can be added later if the
// lightweight capture window does not eliminate rare FIFO starvation.
void beginLCRCaptureWindow()
{
  lcrCaptureWindowActive = true;
}


// End the timing-critical ADC/DMA acquisition interval.
void endLCRCaptureWindow()
{
  lcrCaptureWindowActive = false;
}


// Capture one interleaved ADC0/ADC1 record using deterministic round-robin
// startup, DMA transfer, measured-rate verification, and integrity checks.
bool captureLCRRawTest(uint32_t frequency, LCRCapturePlan &plan)
{
  if (lcrAdcDmaChannel < 0)
    return false;

  plan = calculateLCRCapturePlan(frequency);

  if (plan.samplesPerChannel == 0 || plan.adcClockDiv <= 0.0f)
    return false;

  uint32_t totalSamples =
    static_cast<uint32_t>(plan.samplesPerChannel) * 2u;

  //
  // Establish deterministic ADC0, ADC1, ADC0, ADC1... ordering.
  //

  adc_run(false);
  adc_set_round_robin(0);
  adc_fifo_drain();

  adc_select_input(LCR_ADC_CH_TOTAL);

  adc_set_round_robin(
    (1u << LCR_ADC_CH_TOTAL) |
    (1u << LCR_ADC_CH_DUT)
  );

  adc_set_clkdiv(plan.adcClockDiv);

  adc_fifo_setup(
    true,   // Enable FIFO
    true,   // Enable DMA request
    1,      // DREQ on every sample
    false,  // Do not include ERR bit in FIFO data
    false   // Keep full 12-bit samples
  );

  uint32_t fcs = adc_hw->fcs;

  adc_hw->fcs =
    (fcs &
     (ADC_FCS_THRESH_BITS |
      ADC_FCS_DREQ_EN_BITS |
      ADC_FCS_ERR_BITS |
      ADC_FCS_SHIFT_BITS |
      ADC_FCS_EN_BITS)) |
    ADC_FCS_OVER_BITS |
    ADC_FCS_UNDER_BITS;

  // Verify that no stale FIFO error state remains before starting DMA.
  if (adc_hw->fcs &
      (ADC_FCS_OVER_BITS | ADC_FCS_UNDER_BITS)) {

    Debug.println(
      "LCR ADC error: FIFO status would not clear"
    );

    return false;
  }

  //
  // Configure and arm DMA before starting ADC conversions.
  //

  dma_channel_config cfg =
    dma_channel_get_default_config(lcrAdcDmaChannel);

  channel_config_set_transfer_data_size(&cfg, DMA_SIZE_16);
  channel_config_set_read_increment(&cfg, false);
  channel_config_set_write_increment(&cfg, true);
  channel_config_set_dreq(&cfg, DREQ_ADC);
  channel_config_set_high_priority(&cfg, true);

  dma_channel_configure(
    lcrAdcDmaChannel,
    &cfg,
    lcrCaptureBuffer,
    &adc_hw->fifo,
    totalSamples,
    true
  );

  //
  // Time only the actual conversion run.
  //

  beginLCRCaptureWindow();

  uint32_t startUs = time_us_32();

  adc_run(true);

#if LCR_CAPTURE_DEBUG

  //
  // Diagnostic FIFO-overflow mitigation:
  //
  // Protect the final few ADC samples and DMA -> ADC shutdown transition from
  // interrupt latency. This did not eliminate the rare FIFO_OVER condition,
  // but is retained for future investigation.
  //
  while (dma_hw->ch[lcrAdcDmaChannel].transfer_count > 4) {
    tight_loop_contents();
  }

  noInterrupts();

  while (dma_channel_is_busy(lcrAdcDmaChannel)) {
    tight_loop_contents();
  }

  adc_run(false);

  interrupts();

#else

  //
  // Normal capture path.
  //
  dma_channel_wait_for_finish_blocking(lcrAdcDmaChannel);
  adc_run(false);

#endif

  uint32_t stopUs = time_us_32();

  endLCRCaptureWindow();

  //
  // Calculate the actual achieved sample rate.
  //

  plan.captureTimeUs = stopUs - startUs;

  if (plan.captureTimeUs > 0) {
    plan.measuredAggregateRate =
      static_cast<float>(totalSamples) /
      (static_cast<float>(plan.captureTimeUs) * 1.0e-6f);

    plan.measuredChannelRate = plan.measuredAggregateRate / 2.0f;

    plan.measuredSamplesPerCycle =
      plan.measuredChannelRate / static_cast<float>(frequency);
  }

  //
  // Save capture integrity state before disturbing the ADC.
  //
  uint32_t fifoStatus = adc_hw->fcs;

  bool fifoError =
    (fifoStatus &
     (ADC_FCS_OVER_BITS | ADC_FCS_UNDER_BITS)) != 0;

  uint32_t finalChannel =
    (adc_hw->cs & ADC_CS_AINSEL_BITS) >> ADC_CS_AINSEL_LSB;

  // Now that status has been preserved, discard conversions that occurred
  // after DMA completed.
  adc_fifo_drain();
  adc_set_round_robin(0);

  bool channelParityValid = (finalChannel == LCR_ADC_CH_TOTAL);

  // AINSEL may advance once more after the final DMA transfer and before
  // adc_run(false) takes effect. Report this for diagnostics, but do not reject
  // an otherwise clean DMA record solely because of final AINSEL state.
  if (!channelParityValid && !fifoError) {
    Debug.print("LCR ADC note: final AINSEL=");
    Debug.print(finalChannel);
    Debug.println(" after clean DMA capture");
  }

  // FIFO overflow/underflow means samples were actually lost, so that record
  // cannot be trusted.
  if (fifoError) {
    Debug.print("LCR ADC capture error:");

    if (fifoStatus & ADC_FCS_OVER_BITS)
      Debug.print(" FIFO_OVER");

    if (fifoStatus & ADC_FCS_UNDER_BITS)
      Debug.print(" FIFO_UNDER");

    if (!channelParityValid) {
      Debug.print(" final=");
      Debug.print(finalChannel);
    }

    Debug.println();

    // Preserve the first real FIFO failure for diagnosis instead of allowing
    // LIVE Measure to immediately hammer the broken capture path again.
    if (!lcrCaptureFailureDumped) {
      lcrCaptureFailureDumped = true;

#if LCR_CAPTURE_DEBUG
      printLCRCaptureFailureState(
        frequency,
        plan,
        fifoStatus
      );
#endif

    }

    return false;
  }

  return true;
}


// Report programmed versus measured ADC rate for selected diagnostic points.
void printLCRCaptureRate(const LCRCapturePlan &plan)
{
  float ratio = 0.0f;

  if (plan.aggregateSampleRate > 0.0f)
    ratio = plan.measuredAggregateRate / plan.aggregateSampleRate;

  Debug.print("LCR rate: ");
  Debug.print(plan.frequency);
  Debug.print(" Hz  programmed=");
  Debug.print(plan.aggregateSampleRate / 1000.0f, 1);
  Debug.print(" kS/s  measured=");
  Debug.print(plan.measuredAggregateRate / 1000.0f, 1);
  Debug.print(" kS/s  ratio=");
  Debug.print(ratio, 4);
  Debug.print("  spc=");
  Debug.println(plan.measuredSamplesPerCycle, 2);
}


// Return the magnitude of a complex Goertzel phasor.
float magnitudeLCRPhasor(const LCRPhasor &p)
{
  return sqrtf(p.re * p.re + p.im * p.im);
}


// Rotate a complex phasor by theta radians.
LCRPhasor rotateLCRPhasor(const LCRPhasor &p, float theta)
{
  float c = cosf(theta);
  float s = sinf(theta);

  return {
    p.re * c - p.im * s,
    p.re * s + p.im * c
  };
}


// Subtract one complex phasor from another.
LCRPhasor subtractLCRPhasor(const LCRPhasor &a, const LCRPhasor &b)
{
  return { a.re - b.re, a.im - b.im };
}


// Multiply two complex phasors.
//
//   (a.re + j*a.im) * (b.re + j*b.im)
//
//     real = a.re*b.re - a.im*b.im
//     imag = a.re*b.im + a.im*b.re
//
// The three-term Open/Short/Load calibration uses this operation for the
// M*C term in the denominator of the corrected-impedance equation.
LCRPhasor multiplyLCRPhasor(const LCRPhasor &a, const LCRPhasor &b)
{
  LCRPhasor result;

  result.re =
    a.re * b.re - a.im * b.im;

  result.im =
    a.re * b.im + a.im * b.re;

  return result;
}


// Divide one complex phasor by another.
LCRPhasor divideLCRPhasor(const LCRPhasor &a, const LCRPhasor &b)
{
  float denominator = b.re * b.re + b.im * b.im;

  if (denominator <= 0.0f)
    return { 0.0f, 0.0f };

  return {
    (a.re * b.re + a.im * b.im) / denominator,
    (a.im * b.re - a.re * b.im) / denominator
  };
}


// Scale a complex phasor by a real value.
LCRPhasor scaleLCRPhasor(const LCRPhasor &p, float scale)
{
  return { p.re * scale, p.im * scale };
}


// Multiply a complex phasor by a real scalar.
LCRPhasor scaleLCRCalibrationPhasor(
  const LCRPhasor &value,
  float scale)
{
  LCRPhasor result = {
    value.re * scale,
    value.im * scale
  };

  return result;
}

// Return the phase of a complex phasor in degrees.
float phaseLCRPhasor(const LCRPhasor &p)
{
  return atan2f(p.im, p.re) * 180.0f / PI;
}


// Normalize a phase difference into the range -180 to +180 degrees.
float normalizeLCRPhase(float phase)
{
  while (phase > 180.0f)
    phase -= 360.0f;

  while (phase < -180.0f)
    phase += 360.0f;

  return phase;
}


// Calculate the DC mean of one channel in the interleaved ADC capture buffer.
float meanLCRCaptureChannel(uint16_t sampleCount, uint8_t offset)
{
  uint32_t sum = 0;

  for (uint16_t i = 0; i < sampleCount; i++)
    sum += lcrCaptureBuffer[i * 2 + offset] & 0x0FFF;

  return static_cast<float>(sum) / sampleCount;
}


// Extract the complex amplitude at one frequency from a single channel of the
// interleaved ADC buffer using the POC's single-bin Goertzel implementation.
LCRPhasor calculateLCRGoertzel(uint16_t sampleCount, uint8_t offset,
                               float frequency, float sampleRate, float dc)
{
  float w = 2.0f * PI * frequency / sampleRate;
  float cw = cosf(w);
  float sw = sinf(w);
  float coeff = 2.0f * cw;

  float s1 = 0.0f;
  float s2 = 0.0f;

  float d = (sampleCount > 1) ?
            (2.0f * PI / static_cast<float>(sampleCount - 1)) : 0.0f;

  float windowCoeff = 2.0f * cosf(d);
  float windowPrevious = cosf(d);
  float windowCurrent = 1.0f;

  for (uint16_t i = 0; i < sampleCount; i++) {
    float x = static_cast<float>(lcrCaptureBuffer[i * 2 + offset] & 0x0FFF) - dc;

    if (LCR_USE_HANN_WINDOW) {
      x *= 0.5f * (1.0f - windowCurrent);

      float windowNext =
        windowCoeff * windowCurrent - windowPrevious;

      windowPrevious = windowCurrent;
      windowCurrent = windowNext;
    }

    float s0 = x + coeff * s1 - s2;
    s2 = s1;
    s1 = s0;
  }

  LCRPhasor result = {
    cw * s1 - s2,
    sw * s1
  };

  result.im *= LCR_PHASOR_CONJ;

  return result;
}


// Convert a Goertzel phasor into sinusoidal peak amplitude in ADC counts.
float lcrPhasorAmplitude(const LCRPhasor &p, uint16_t sampleCount)
{
  float coherentGain = LCR_USE_HANN_WINDOW ? LCR_HANN_COHERENT_GAIN : 1.0f;

  return 2.0f * magnitudeLCRPhasor(p) /
         (static_cast<float>(sampleCount) * coherentGain);
}


// Calculate statistics for one channel in the interleaved ADC test buffer.
// Offset 0 selects ADC0 and offset 1 selects ADC1.
LCRCaptureStats calculateLCRCaptureStats(uint8_t offset,
                                         uint16_t sampleCount)
{
  LCRCaptureStats stats;
  stats.minimum = 4095;
  stats.maximum = 0;

  uint32_t sum = 0;

  for (uint16_t i = 0; i < sampleCount; i++) {
    uint16_t sample = lcrCaptureBuffer[i * 2 + offset];

    if (sample < stats.minimum)
      stats.minimum = sample;

    if (sample > stats.maximum)
      stats.maximum = sample;

    sum += sample;
  }

  stats.mean = static_cast<float>(sum) / sampleCount;
  stats.peakToPeak = stats.maximum - stats.minimum;

  return stats;
}


// Print the scheduled acquisition parameters, a small portion of the raw
// record, and statistics calculated across the complete DMA capture.
void printLCRRawTest(const LCRCapturePlan &plan)
{
  Serial.println();
  Serial.println("LCR scheduled ADC test");

  Serial.print("Frequency: ");
  Serial.print(plan.frequency);
  Serial.println(" Hz");

  Serial.print("Aggregate sample rate: ");
  Serial.print(plan.aggregateSampleRate, 1);
  Serial.println(" samples/s");

  Serial.print("Channel sample rate: ");
  Serial.print(plan.channelSampleRate, 1);
  Serial.println(" samples/s");

  Serial.print("Samples/cycle/channel: ");
  Serial.println(plan.samplesPerCycle, 2);

  Serial.print("ADC clock divisor: ");
  Serial.println(plan.adcClockDiv, 3);

  Serial.print("Samples/channel: ");
  Serial.println(plan.samplesPerChannel);

  Serial.println();
  Serial.println("pair,ADC0,ADC1");

  uint16_t printCount = min<uint16_t>(16, plan.samplesPerChannel);

  for (uint16_t i = 0; i < printCount; i++) {
    uint16_t adc0 = lcrCaptureBuffer[i * 2];
    uint16_t adc1 = lcrCaptureBuffer[i * 2 + 1];

    Serial.print(i);
    Serial.print(",");
    Serial.print(adc0);
    Serial.print(",");
    Serial.println(adc1);
  }

  LCRCaptureStats adc0Stats =
    calculateLCRCaptureStats(0, plan.samplesPerChannel);

  LCRCaptureStats adc1Stats =
    calculateLCRCaptureStats(1, plan.samplesPerChannel);

  Serial.println();
  Serial.println("Full capture statistics");

  Serial.print("ADC0  min: ");
  Serial.print(adc0Stats.minimum);
  Serial.print("  max: ");
  Serial.print(adc0Stats.maximum);
  Serial.print("  mean: ");
  Serial.print(adc0Stats.mean, 1);
  Serial.print("  p-p: ");
  Serial.println(adc0Stats.peakToPeak);

  Serial.print("ADC1  min: ");
  Serial.print(adc1Stats.minimum);
  Serial.print("  max: ");
  Serial.print(adc1Stats.maximum);
  Serial.print("  mean: ");
  Serial.print(adc1Stats.mean, 1);
  Serial.print("  p-p: ");
  Serial.println(adc1Stats.peakToPeak);

  if (adc0Stats.peakToPeak > 0) {
    float ratio =
      static_cast<float>(adc1Stats.peakToPeak) / adc0Stats.peakToPeak;

    Serial.print("ADC1 / ADC0 p-p ratio: ");
    Serial.println(ratio, 4);
  }

  Serial.println();
}


// Process the most recent ADC capture through Goertzel and correct the known
// ADC0-to-ADC1 round-robin sampling delay before comparing the two channels.
void printLCRGoertzelTest(const LCRCapturePlan &plan)
{
  uint16_t n = plan.samplesPerChannel;

  if (n == 0 || plan.channelSampleRate <= 0.0f)
    return;

  float dcTotal = meanLCRCaptureChannel(n, 0);
  float dcDut = meanLCRCaptureChannel(n, 1);

  LCRPhasor vTotal =
    calculateLCRGoertzel(n, 0, plan.frequency, plan.channelSampleRate, dcTotal);

  LCRPhasor vDut =
    calculateLCRGoertzel(n, 1, plan.frequency, plan.channelSampleRate, dcDut);

  float totalAmplitude = lcrPhasorAmplitude(vTotal, n);
  float dutAmplitude = lcrPhasorAmplitude(vDut, n);

  float totalPhase = phaseLCRPhasor(vTotal);
  float dutPhaseRaw = phaseLCRPhasor(vDut);
  float rawDifference = normalizeLCRPhase(dutPhaseRaw - totalPhase);

  // ADC1 is sampled exactly one aggregate conversion period after ADC0.
  float skewSeconds = 1.0f / plan.aggregateSampleRate;
  float skewRadians = 2.0f * PI * plan.frequency *
                      skewSeconds * LCR_PHASOR_CONJ;

  LCRPhasor vDutCorrected = rotateLCRPhasor(vDut, -skewRadians);

  float dutPhaseCorrected = phaseLCRPhasor(vDutCorrected);
  float correctedDifference =
    normalizeLCRPhase(dutPhaseCorrected - totalPhase);

  Serial.println();
  Serial.println("LCR Goertzel / de-skew test");

  Serial.print("Vtotal amplitude: ");
  Serial.print(totalAmplitude, 3);
  Serial.println(" counts");

  Serial.print("Vdut amplitude:   ");
  Serial.print(dutAmplitude, 3);
  Serial.println(" counts");

  if (totalAmplitude > 0.0f) {
    Serial.print("Vdut / Vtotal:    ");
    Serial.println(dutAmplitude / totalAmplitude, 4);
  }

  Serial.print("Vtotal phase:      ");
  Serial.print(totalPhase, 3);
  Serial.println(" deg");

  Serial.print("Vdut raw phase:    ");
  Serial.print(dutPhaseRaw, 3);
  Serial.println(" deg");

  Serial.print("Raw difference:    ");
  Serial.print(rawDifference, 3);
  Serial.println(" deg");

  Serial.print("Predicted skew:    ");
  Serial.print(360.0f * plan.frequency * skewSeconds *
               LCR_PHASOR_CONJ, 3);
  Serial.println(" deg");

  Serial.print("Corrected phase:   ");
  Serial.print(dutPhaseCorrected, 3);
  Serial.println(" deg");

  Serial.print("Corrected diff:    ");
  Serial.print(correctedDifference, 3);
  Serial.println(" deg");

  Serial.println();
}


// Run the ADC channel-match diagnostic across the LCR frequency range.
// Both ADC inputs must be connected to the same excitation signal.
void runLCRChannelMatchTest()
{
  static const uint32_t frequencies[] = {
    100,
    1000,
    10000,
    20000,
    30000,
    40000,
    50000,
    63000,
    80000,
    100000,
    110000
  };

  for (uint8_t i = 0;
       i < sizeof(frequencies) / sizeof(frequencies[0]);
       i++) {

    uint32_t frequency = frequencies[i];

    setLCRGeneratorFrequency(frequency);
    printLCRChannelMatchTest(frequency);
  }
}


// Characterize the voltage-measurement PGA across the same frequency anchors
// used by O/S/L calibration.
//
// Each gain is sampled repeatedly. Unusable captures are discarded using the
// same quality classifier used by calibration. The retained voltage phasors
// are coherently averaged so overlapping PGA ranges can be compared directly.
void runLCRPGACharacterizationTest()
{
  constexpr uint8_t CAPTURE_COUNT = 16;
  constexpr uint8_t MIN_VALID_CAPTURES = 8;

  // Cancel is armed only after the touch that started Capture is released.
  bool cancelArmed = false;

  lcrPgaCharacterizationActive = true;
  lcrPgaCharacterizationValid = false;
  lcrPgaCharacterizationProgress = 0;

  drawLCRCalibration();
  publishLCRWebUIState();

  static const LCRPGAGain gains[] = {
    LCR_PGA_GAIN_1,
    LCR_PGA_GAIN_5,
    LCR_PGA_GAIN_25,
    LCR_PGA_GAIN_101
  };

  // Retain the averaged voltage phasor for each PGA gain at the current
  // frequency so the gain paths can be compared after all four are measured.
  LCRPhasor gainVoltage[LCR_PGA_GAIN_COUNT];
  bool gainValid[LCR_PGA_GAIN_COUNT];

  LCRPGAGain savedVoltageGain = lcrSettings.voltagePgaGain;
  LCRPGAGain savedCurrentGain = lcrSettings.currentPgaGain;

  float feedbackResistance = lcrSettings.feedbackResistance;

  Debug.println();
  Debug.println("=== LCR V-PGA CHARACTERIZATION ===");

  for (uint8_t f = 0;
       f < LCR_FREQUENCY_CALIBRATION_COUNT;
       f++) {

    uint32_t frequency = lcrFrequencyCalibration[f].frequency;

    setLCRGeneratorFrequency(frequency);

    // Start this frequency with no usable PGA measurements retained.
    for (uint8_t gainIndex = 0;
         gainIndex < LCR_PGA_GAIN_COUNT;
         gainIndex++) {

      gainVoltage[gainIndex].re = 0.0f;
      gainVoltage[gainIndex].im = 0.0f;
      gainValid[gainIndex] = false;
    }

    // No pair correction at this frequency is valid until both gains in the
    // pair have produced usable characterization measurements.
    for (uint8_t pairIndex = 0;
         pairIndex < LCR_PGA_PAIR_COUNT;
         pairIndex++) {

      lcrVoltagePgaPairCorrection[f][pairIndex].correction.re = 1.0f;
      lcrVoltagePgaPairCorrection[f][pairIndex].correction.im = 0.0f;
      lcrVoltagePgaPairCorrection[f][pairIndex].valid = false;
    }

    Debug.println();
    Debug.print("FREQ ");
    Debug.print(frequency);
    Debug.println(" Hz");

    for (uint8_t g = 0;
         g < sizeof(gains) / sizeof(gains[0]);
         g++) {

      LCRPGAGain gain = gains[g];

      selectLCRVoltagePGAGain(gain);
      selectLCRCurrentPGAGain(LCR_PGA_GAIN_1);

      delay(5);

      LCRPhasor voltageSum = {0.0f, 0.0f};

      float currentAmplitudeSum = 0.0f;
      float voltageAmplitudeSum = 0.0f;

      uint8_t validCaptures = 0;

      uint8_t captureErrors = 0;
      uint8_t currentTooLow = 0;
      uint8_t voltageTooLow = 0;
      uint8_t currentSaturated = 0;
      uint8_t voltageSaturated = 0;

      for (uint8_t captureIndex = 0;
           captureIndex < CAPTURE_COUNT;
           captureIndex++) {

        // The normal LCR event loop cannot process touchscreen input while
        // this synchronous characterization is running. Poll the active
        // Cancel control between individual hardware acquisitions instead.
        if (checkLCRCalibrationButtonCancel(
              getLCRCalibrationButton(1),
              cancelArmed)) {

          Debug.println();
          Debug.println("LCR V-PGA characterization: cancelled");

          lcrPgaCharacterizationActive = false;
          lcrPgaCharacterizationValid = false;
          lcrPgaCharacterizationProgress = 0;

          selectLCRVoltagePGAGain(savedVoltageGain);
          selectLCRCurrentPGAGain(savedCurrentGain);

          drawLCRCalibration();
          return;
        }

        LCRPhasor impedance;
        LCRCaptureQuality quality = {};
        LCRCalibrationPhasors phasors;

        bool valid =
          measureLCRHardwareImpedance(
            frequency,
            feedbackResistance,
            impedance,
            quality,
            &phasors
          );

        if (!valid) {
          captureErrors++;
          continue;
        }

        LCRCaptureUsability usability =
          classifyLCRCapture(
            quality,
            true,
            true
          );

        if (usability != LCR_CAPTURE_USABLE) {
          switch (usability) {
            case LCR_CAPTURE_CURRENT_TOO_LOW:
              currentTooLow++;
              break;

            case LCR_CAPTURE_VOLTAGE_TOO_LOW:
              voltageTooLow++;
              break;

            case LCR_CAPTURE_CURRENT_SATURATED:
              currentSaturated++;
              break;

            case LCR_CAPTURE_VOLTAGE_SATURATED:
              voltageSaturated++;
              break;

            default:
              break;
          }

          continue;
        }

        // Independent hardware captures do not share an absolute generator
        // phase. Rotate the voltage phasor into the simultaneously measured
        // current-channel reference frame before coherent averaging.
        //
        // I-PGA remains fixed at 1x throughout characterization, so this
        // preserves the V/I phase shift introduced by the DUT and V-PGA while
        // removing arbitrary capture-to-capture generator phase.
        float referencePhase =
          atan2f(
            phasors.current.im,
            phasors.current.re
          );

        LCRPhasor voltageRelative =
          rotateLCRPhasor(
            phasors.voltage,
            -referencePhase
          );

        voltageSum.re += voltageRelative.re;
        voltageSum.im += voltageRelative.im;

        currentAmplitudeSum += quality.current.amplitude;
        voltageAmplitudeSum += quality.voltage.amplitude;

        validCaptures++;
      }

      Debug.print("PGA ");
      Debug.print(getLCRPGAGainValue(gain), 0);
      Debug.print("x  ");

      if (validCaptures < MIN_VALID_CAPTURES) {
        Debug.print("UNUSABLE  good=");
        Debug.print(validCaptures);
        Debug.print("/");
        Debug.print(CAPTURE_COUNT);

        Debug.print(" err=");
        Debug.print(captureErrors);

        Debug.print(" I_low=");
        Debug.print(currentTooLow);

        Debug.print(" V_low=");
        Debug.print(voltageTooLow);

        Debug.print(" I_sat=");
        Debug.print(currentSaturated);

        Debug.print(" V_sat=");
        Debug.println(voltageSaturated);

        continue;
      }

      LCRPhasor voltageAverage = {
        voltageSum.re / validCaptures,
        voltageSum.im / validCaptures
      };

      // Keep this usable result until all PGA gains at this frequency have
      // been measured.
      gainVoltage[gain] = voltageAverage;
      gainValid[gain] = true;

      float voltageMagnitude = magnitudeLCRPhasor(voltageAverage);
      float voltagePhase = phaseLCRPhasor(voltageAverage);
      float currentAmplitude = currentAmplitudeSum / validCaptures;
      float voltageAmplitude = voltageAmplitudeSum / validCaptures;

      Debug.print("USABLE  good=");
      Debug.print(validCaptures);
      Debug.print("/");
      Debug.print(CAPTURE_COUNT);

      Debug.print("  Iamp=");
      Debug.print(currentAmplitude, 2);

      Debug.print("  Vamp=");
      Debug.print(voltageAmplitude, 2);

      Debug.print("  V.re=");
      Debug.print(voltageAverage.re, 6);

      Debug.print("  V.im=");
      Debug.print(voltageAverage.im, 6);

      Debug.print("  V.mag=");
      Debug.print(voltageMagnitude, 6);

      Debug.print("  V.phase=");
      Debug.println(voltagePhase, 3);
    }
    //
    // Compare adjacent usable V-PGA ranges.
    //
    // The voltage phasors have already been normalized for their scalar PGA
    // gains and rotated into the common current-channel phase reference.
    // Their complex ratio therefore describes the residual magnitude and
    // phase difference between the two PGA paths.
    //
    static const LCRPGAGain lowerGains[] = {
      LCR_PGA_GAIN_1,
      LCR_PGA_GAIN_5,
      LCR_PGA_GAIN_25
    };

    static const LCRPGAGain upperGains[] = {
      LCR_PGA_GAIN_5,
      LCR_PGA_GAIN_25,
      LCR_PGA_GAIN_101
    };

    for (uint8_t pairIndex = 0;
         pairIndex < 3;
         pairIndex++) {

      LCRPGAGain lowerGain =
        lowerGains[pairIndex];

      LCRPGAGain upperGain =
        upperGains[pairIndex];

      Debug.print("PAIR ");
      Debug.print(getLCRPGAGainLabel(lowerGain));
      Debug.print(" -> ");
      Debug.print(getLCRPGAGainLabel(upperGain));

      if (!gainValid[lowerGain] ||
          !gainValid[upperGain]) {

        Debug.println("  UNAVAILABLE");
        continue;
      }

      // Multiplying the upper-gain phasor by this complex value makes it
      // equivalent to the adjacent lower-gain phasor.
      LCRPhasor correction =
        divideLCRPhasor(
          gainVoltage[lowerGain],
          gainVoltage[upperGain]
        );

      lcrVoltagePgaPairCorrection[f][pairIndex].correction = correction;
      lcrVoltagePgaPairCorrection[f][pairIndex].valid = true;

      Debug.print("  re=");
      Debug.print(correction.re, 6);

      Debug.print("  im=");
      Debug.print(correction.im, 6);

      Debug.print("  mag=");
      Debug.print(
        magnitudeLCRPhasor(correction),
        6
      );

      Debug.print("  phase=");
      Debug.print(
        phaseLCRPhasor(correction),
        3
      );

      Debug.println(" deg");
    }

    // Update both Calibration displays after completing this frequency anchor.
    lcrPgaCharacterizationProgress = f + 1;
    drawLCRCalibration();
    publishLCRWebUIState();
  }

  Debug.println();
  Debug.println("=== STORED V-PGA CORRECTIONS ===");

  for (uint8_t f = 0; f < LCR_FREQUENCY_CALIBRATION_COUNT; f++) {
    Debug.print("FREQ ");
    Debug.print(lcrFrequencyCalibration[f].frequency);
    Debug.println(" Hz");

    for (uint8_t pair = 0; pair < LCR_PGA_PAIR_COUNT; pair++) {
      const LCRPGACorrection &stored =
        lcrVoltagePgaPairCorrection[f][pair];

      Debug.print("  PAIR ");
      Debug.print(pair);
      Debug.print("  valid=");
      Debug.print(stored.valid ? "yes" : "no");

      if (stored.valid) {
        Debug.print("  re=");
        Debug.print(stored.correction.re, 6);
        Debug.print("  im=");
        Debug.print(stored.correction.im, 6);
      }

      Debug.println();
    }
  }

  Debug.println("=== END STORED V-PGA CORRECTIONS ===");

  selectLCRVoltagePGAGain(savedVoltageGain);
  selectLCRCurrentPGAGain(savedCurrentGain);

  Debug.println();

  Debug.println();
  Debug.println("=== CHAINED V-PGA CORRECTIONS ===");

  static const LCRPGAGain testGains[] = {
    LCR_PGA_GAIN_1,
    LCR_PGA_GAIN_5,
    LCR_PGA_GAIN_25,
    LCR_PGA_GAIN_101
  };

  for (uint8_t f = 0; f < LCR_FREQUENCY_CALIBRATION_COUNT; f++) {
    uint32_t frequency = lcrFrequencyCalibration[f].frequency;

    Debug.print("FREQ ");
    Debug.print(frequency);
    Debug.println(" Hz");

    for (uint8_t g = 0; g < LCR_PGA_GAIN_COUNT; g++) {
      LCRPhasor correction;

      bool valid =
        getLCRVoltagePGACorrection(frequency, testGains[g], correction);

      Debug.print("  PGA ");
      Debug.print(getLCRPGAGainLabel(testGains[g]));

      if (!valid) {
        Debug.println("  unavailable");
        continue;
      }

      Debug.print("  re=");
      Debug.print(correction.re, 6);
      Debug.print("  im=");
      Debug.print(correction.im, 6);
      Debug.print("  mag=");
      Debug.print(magnitudeLCRPhasor(correction), 6);
      Debug.print("  phase=");
      Debug.print(phaseLCRPhasor(correction), 3);
      Debug.println(" deg");
    }
  }

  Debug.println("=== END LCR V-PGA CHARACTERIZATION ===");
  Debug.println();

  lcrPgaCharacterizationActive = false;
  lcrPgaCharacterizationValid = true;
}


// Compare ADC0 and ADC1 when both channels are connected to the same signal.
// This isolates ADC channel gain and timing errors from the LCR divider.
void printLCRChannelMatchTest(uint32_t frequency)
{
  LCRCapturePlan plan;

  if (!captureLCRRawTest(frequency, plan)) {
    Debug.print("MATCH ");
    Debug.print(frequency);
    Debug.println(" Hz  ADC_ERR");
    return;
  }

  if (plan.measuredChannelRate <= 0.0f)
    return;

  uint16_t n = plan.samplesPerChannel;

  float dc0 = meanLCRCaptureChannel(n, 0);
  float dc1 = meanLCRCaptureChannel(n, 1);

  LCRPhasor adc0 =
    calculateLCRGoertzel(n, 0, frequency, plan.channelSampleRate, dc0);

  LCRPhasor adc1 =
    calculateLCRGoertzel(n, 1, frequency, plan.channelSampleRate, dc1);

  float amp0 = lcrPhasorAmplitude(adc0, n);
  float amp1 = lcrPhasorAmplitude(adc1, n);

  float rawPhase =
    normalizeLCRPhase(phaseLCRPhasor(adc1) - phaseLCRPhasor(adc0));

  float skewSeconds = 1.0f / plan.aggregateSampleRate;
  float skewRadians =
    2.0f * PI * frequency * skewSeconds * LCR_PHASOR_CONJ;

  LCRPhasor adc1Corrected = rotateLCRPhasor(adc1, -skewRadians);

  float correctedPhase =
    normalizeLCRPhase(
      phaseLCRPhasor(adc1Corrected) - phaseLCRPhasor(adc0)
    );

  Debug.print("MATCH ");
  Debug.print(frequency);
  Debug.print(" Hz  ratio=");

  if (amp0 > 0.0f)
    Debug.print(amp1 / amp0, 4);
  else
    Debug.print("ERR");

  Debug.print("  raw=");
  Debug.print(rawPhase, 3);
  Debug.print(" deg  predicted=");
  Debug.print(360.0f * frequency * skewSeconds * LCR_PHASOR_CONJ, 3);
  Debug.print(" deg  corrected=");
  Debug.print(correctedPhase, 3);
  Debug.print("  prog=");
  Debug.print(plan.aggregateSampleRate / 1000.0f, 1);
  Debug.print("k  meas=");
  Debug.print(plan.measuredAggregateRate / 1000.0f, 1);
  Debug.print("k");
  Debug.print(" deg  fs=");
  Debug.print(plan.measuredChannelRate / 1000.0f, 1);
  Debug.print(" kS/s  spc=");
  Debug.println(plan.measuredSamplesPerCycle, 2);
}


// Acquire one hardware record and calculate complex DUT impedance from the
// de-skewed I_MEAS and V_MEAS phasors using the four-wire Kelvin frontend.
bool measureLCRHardwareImpedance( uint32_t frequency,
                                  float feedbackResistance,
                                  LCRPhasor &impedance,
                                  LCRCaptureQuality &quality,
                                  LCRCalibrationPhasors *calPhasors)
{
  LCRCapturePlan plan;

  if (!captureLCRRawTest(frequency, plan))
    return false;

  if (plan.measuredChannelRate <= 0.0f)
    return false;

  // Report ADC timing at selected high-frequency diagnostic points.
  if ((frequency >= 49000 && frequency <= 51000) ||
      (frequency >= 69000 && frequency <= 71000) ||
      (frequency >= 89000 && frequency <= 91000) ||
      frequency >= 109000) {
    printLCRCaptureRate(plan);
  }

  uint16_t n = plan.samplesPerChannel;

  if (n == 0 || plan.channelSampleRate <= 0.0f)
    return false;

  LCRCaptureStats iStats = calculateLCRCaptureStats(0, n);
  LCRCaptureStats vStats = calculateLCRCaptureStats(1, n);

  // Preserve the raw ADC limits for both measurement channels. Autoranging
  // uses these values to determine whether additional analog gain is safe.
  quality.current.minimum = iStats.minimum;
  quality.current.maximum = iStats.maximum;

  quality.voltage.minimum = vStats.minimum;
  quality.voltage.maximum = vStats.maximum;

  // Detect either ADC channel driven against a rail. Hard saturation means
  // the corresponding capture cannot safely accept additional analog gain.
  quality.current.saturated = iStats.minimum <= 0 || iStats.maximum >= 4095;
  quality.voltage.saturated = vStats.minimum <= 0 || vStats.maximum >= 4095;

  quality.current.headroomLimited =
    quality.current.minimum <= LCR_ADC_HEADROOM_COUNTS ||
    quality.current.maximum >= 4095 - LCR_ADC_HEADROOM_COUNTS;

  quality.voltage.headroomLimited =
    quality.voltage.minimum <= LCR_ADC_HEADROOM_COUNTS ||
    quality.voltage.maximum >= 4095 - LCR_ADC_HEADROOM_COUNTS;

#if LCR_CAPTURE_DEBUG
  Debug.print("LCR I_MEAS ADC: min=");
  Debug.print(quality.current.minimum);
  Debug.print("  max=");
  Debug.print(quality.current.maximum);
  Debug.print("  saturated=");
  Debug.print( quality.current.saturated ? "yes" : "no");
  Debug.print("  headroom=");
  Debug.println( quality.current.headroomLimited ? "limited" : "safe");

  Debug.print("LCR V_MEAS ADC: min=");
  Debug.print(quality.voltage.minimum);
  Debug.print("  max=");
  Debug.print(quality.voltage.maximum);
  Debug.print("  saturated=");
  Debug.print( quality.voltage.saturated ? "yes" : "no");
  Debug.print("  headroom=");
  Debug.println( quality.voltage.headroomLimited ? "limited" : "safe");
#endif

  // ADC0/GP26 measures the TIA output representing DUT current.
  float dcI = meanLCRCaptureChannel(n, 0);

  // ADC1/GP27 measures the Kelvin voltage across the DUT.
  float dcV = meanLCRCaptureChannel(n, 1);

  LCRPhasor vI =
    calculateLCRGoertzel(n, 0, frequency, plan.channelSampleRate, dcI);

  LCRPhasor vV =
    calculateLCRGoertzel(n, 1, frequency, plan.channelSampleRate, dcV);

  // Preserve the actual ADC-path amplitudes before applying any analog-path
  // correction or PGA normalization. Autoranging must operate on the signal
  // levels physically present at the ADC.
  quality.current.amplitude = lcrPhasorAmplitude(vI, n);
  quality.voltage.amplitude = lcrPhasorAmplitude(vV, n);

#if LCR_CAPTURE_DEBUG
  Debug.print("LCR SIGNAL: f=");
  Debug.print(frequency);

  Debug.print("  V-PGA=");
  Debug.print(getLCRPGAGainLabel(lcrSettings.voltagePgaGain));

  Debug.print("  Iamp=");
  Debug.print(quality.current.amplitude, 2);

  Debug.print("  Imin=");
  Debug.print(quality.current.minimum);

  Debug.print("  Imax=");
  Debug.print(quality.current.maximum);

  Debug.print("  Vamp=");
  Debug.print(quality.voltage.amplitude, 2);

  Debug.print("  Vmin=");
  Debug.print(quality.voltage.minimum);

  Debug.print("  Vmax=");
  Debug.println(quality.voltage.maximum);
#endif

  // Undo the inversion and attenuation introduced by the GP26 and GP27
  // ADC-conditioning stages.
  vI = scaleLCRPhasor(vI, LCR_I_MEAS_CORRECTION);
  vV = scaleLCRPhasor(vV, LCR_V_MEAS_CORRECTION);

  // Normalize both measurement phasors back to their respective PGA inputs.
  // This keeps the impedance calculation independent of the selected
  // current and voltage PGA gains.
  float currentPgaGain = getLCRPGAGainValue(lcrSettings.currentPgaGain);
  float voltagePgaGain = getLCRPGAGainValue(lcrSettings.voltagePgaGain);

  vI = scaleLCRPhasor( vI, 1.0f / currentPgaGain);
  vV = scaleLCRPhasor(vV, 1.0f / voltagePgaGain);

  // ADC1/V_MEAS is sampled one aggregate conversion after ADC0/I_MEAS.
  float skewSeconds = 1.0f / plan.aggregateSampleRate;
  float skewRadians =
    2.0f * PI * frequency * skewSeconds * LCR_PHASOR_CONJ;

  vV = rotateLCRPhasor(vV, -skewRadians);

  // Correct the residual frequency-dependent magnitude and phase response of
  // the selected voltage PGA. Scalar PGA gain has already been normalized
  // above, and ADC channel skew has already been removed.
  //
  // If no characterized correction is available, preserve the existing
  // measurement behavior rather than failing the hardware acquisition.
  if (!lcrPgaCharacterizationActive &&
      lcrSettings.voltagePgaGain != LCR_PGA_GAIN_1) {

    LCRPhasor pgaCorrection;

    if (getLCRVoltagePGACorrection(
          frequency,
          lcrSettings.voltagePgaGain,
          pgaCorrection)) {

      LCRPhasor voltageBeforeCorrection = vV;

      LCRPhasor correctedVoltage = {
        vV.re * pgaCorrection.re - vV.im * pgaCorrection.im,
        vV.re * pgaCorrection.im + vV.im * pgaCorrection.re
      };

      vV = correctedVoltage;

#if LCR_CALIBRATION_DEBUG
      Debug.print("LCR V-PGA correction: ");
      Debug.print(getLCRPGAGainLabel(lcrSettings.voltagePgaGain));
      Debug.print("  f=");
      Debug.print(frequency);
      Debug.print("  Kmag=");
      Debug.print(magnitudeLCRPhasor(pgaCorrection), 6);
      Debug.print("  Kphase=");
      Debug.print(phaseLCRPhasor(pgaCorrection), 3);
      Debug.print("  Vphase before=");
      Debug.print(phaseLCRPhasor(voltageBeforeCorrection), 3);
      Debug.print("  after=");
      Debug.println(phaseLCRPhasor(vV), 3);
#endif
    }
  }

  // Give calibration diagnostics access to the corrected measurement
  // phasors before V/I division. This avoids making OPEN calibration depend
  // on an unstable division by an I_MEAS phasor near the noise floor.
  if (calPhasors != nullptr) {
    calPhasors->current = vI;
    calPhasors->voltage = vV;
  }

#if LCR_CAPTURE_DEBUG
  Debug.print("LCR I_MEAS amplitude: ");
  Debug.print(quality.current.amplitude, 3);
  Debug.println(" ADC counts");

  Debug.print("LCR V_MEAS amplitude: ");
  Debug.print(quality.voltage.amplitude, 3);
  Debug.println(" ADC counts");
  Debug.print("LCR phasor phase: I=");
  Debug.print(phaseLCRPhasor(vI), 3);

  Debug.print("  V=");
  Debug.print(phaseLCRPhasor(vV), 3);

  Debug.print("  V-I=");
  Debug.print( normalizeLCRPhase( phaseLCRPhasor(vV) - phaseLCRPhasor(vI)), 3);

  Debug.println(" deg");

  Debug.print("LCR normalized I amplitude: ");
  Debug.println(lcrPhasorAmplitude(vI, n), 6);

  Debug.print("LCR normalized V amplitude: ");
  Debug.println(lcrPhasorAmplitude(vV, n), 6);

  Debug.print("LCR normalized V/I ratio: ");
  Debug.println( lcrPhasorAmplitude(vV, n) / lcrPhasorAmplitude(vI, n), 9);
#endif

  // Four-wire Kelvin impedance calculation.
  //
  // ADC1 provides the DUT voltage phasor while ADC0 provides the inverted
  // TIA current-sense phasor. The active TIA feedback resistance converts
  // their complex voltage ratio into DUT impedance.
  //

  int8_t presetIndex = getLCRFeedbackPresetIndex(feedbackResistance);

  if (presetIndex < 0)
    return false;

  float physicalResistance = feedbackPresets[presetIndex].physicalResistance;
  float currentSenseResistance = physicalResistance + LCR_TIA_INPUT_RESISTANCE;

  // The current-measurement front end senses DUT-LOW through the TIA input
  // resistance and the selected feedback resistance.
  //
  //   I_DUT = -V_I / (R_in + R_f)
  //
  // The voltage-measurement front end measures the differential DUT voltage
  // with the characterized differential-stage gain.
  //
  //   V_DUT = V_V / G_diff
  //
  // Therefore:
  //
  //   Z_DUT = -(R_in + R_f) * V_V / (G_diff * V_I)
  impedance = scaleLCRPhasor(
    divideLCRPhasor(vV, vI),
    -currentSenseResistance / LCR_VOLTAGE_DIFF_GAIN
  );

#if LCR_CAPTURE_DEBUG
  LCRPhasor oldImpedance =
    scaleLCRPhasor(
      divideLCRPhasor(vV, vI),
      -feedbackResistance
    );

  Debug.print("LCR impedance |Z|: ");
  Debug.print(magnitudeLCRPhasor(impedance), 2);

  Debug.print("  old model |Z|: ");
  Debug.println(magnitudeLCRPhasor(oldImpedance), 2);
#endif

  return true;
}


// Set the physical LCR excitation frequency only when it actually changes.
//
// Frequency changes require time for the excitation source and analog signal
// path to settle before acquisition. Keeping that delay here avoids paying
// the settling penalty during continuous measurements at one frequency.
void setLCRGeneratorFrequency(uint32_t frequency)
{
  if (frequency == lcrGeneratorFrequency)
    return;

  lcrDDS.setFrequencyHz(frequency);
  lcrGeneratorFrequency = frequency;

  // Allow the analog network to settle after the excitation frequency changes.
  delay(5);
}


// Convert one PGA gain selection into the MAX4052 A/B address state.
//
//   Gain    A B
//    1x     0 0
//    5x     0 1
//   25x     1 1
//  101x     1 0
//
void setLCRPGAGain(uint8_t pinA,
                   uint8_t pinB,
                   LCRPGAGain gain)
{
  bool addressA = false;
  bool addressB = false;

  switch (gain) {
    case LCR_PGA_GAIN_1:
      addressA = false;
      addressB = false;
      break;

    case LCR_PGA_GAIN_5:
      addressA = false;
      addressB = true;
      break;

    case LCR_PGA_GAIN_25:
      addressA = true;
      addressB = true;
      break;

    case LCR_PGA_GAIN_101:
      addressA = true;
      addressB = false;
      break;
  }

  digitalWrite(pinA, addressA ? HIGH : LOW);
  digitalWrite(pinB, addressB ? HIGH : LOW);
}


// Select the voltage PGA gain and keep the active measurement settings
// synchronized with the physical MAX4052 state.
void selectLCRVoltagePGAGain(LCRPGAGain gain)
{
  lcrSettings.voltagePgaGain = gain;
  setLCRVoltagePGAGain(gain);

#if LCR_CAPTURE_DEBUG
  Debug.print("LCR V PGA: ");
  Debug.println(getLCRPGAGainLabel(gain));
#endif
}


// Select the current-measurement PGA gain and keep the active LCR settings
// synchronized with the physical mux state.
//
// Measurement processing uses lcrSettings.currentPgaGain to normalize the
// captured current phasor back to the PGA input, so the software state must
// always follow the actual hardware selection.
void selectLCRCurrentPGAGain(LCRPGAGain gain)
{
  lcrSettings.currentPgaGain = gain;
  setLCRCurrentPGAGain(gain);

#if LCR_CAPTURE_DEBUG
  Debug.print("LCR I PGA: ");
  Debug.println(getLCRPGAGainLabel(gain));
#endif
}


// Return the display label for one PGA range selection.
//
// These labels describe the hardware range category. They intentionally do
// not reflect the characterized gain used internally for measurement math.
const char *getLCRPGAGainLabel(LCRPGAGain gain)
{
  switch (gain) {
    case LCR_PGA_GAIN_1:
      return "1x";

    case LCR_PGA_GAIN_5:
      return "5x";

    case LCR_PGA_GAIN_25:
      return "25x";

    case LCR_PGA_GAIN_101:
      return "101x";
  }

  return "1x";
}


// Return the characterized linear gain for one PGA selection.
//
// This value is used to normalize measured phasors back to the signal
// present at the PGA input.
//
// Characterized resistance values for the current breadboard prototype.
// Production hardware should use values derived from the production
// component network and/or stored calibration data.
float getLCRPGAGainValue(LCRPGAGain gain)
{
  switch (gain) {
    case LCR_PGA_GAIN_1:
      return 1.0f;

    case LCR_PGA_GAIN_5:
      return 5.22f;

    case LCR_PGA_GAIN_25:
      return 25.61f;

    case LCR_PGA_GAIN_101:
      return 101.0f;
  }

  return 1.0f;
}


// Select the voltage-measurement PGA gain.
void setLCRVoltagePGAGain(LCRPGAGain gain)
{
  setLCRPGAGain(
    LCR_PGA_V_A_PIN,
    LCR_PGA_V_B_PIN,
    gain
  );
}


// Select the current-measurement PGA gain.
void setLCRCurrentPGAGain(LCRPGAGain gain)
{
  setLCRPGAGain(
    LCR_PGA_I_A_PIN,
    LCR_PGA_I_B_PIN,
    gain
  );
}


// Select the physical TIA feedback path through the MAX4582.
//
//   Channel  B A   Feedback path
//      X0    0 0   100 Ohm
//      X1    0 1   1 kOhm
//      X2    1 0   10 kOhm
//      X3    1 1   100 kOhm
void setLCRFeedbackRange(uint8_t muxChannel)
{
  digitalWrite(LCR_RANGE_SEL_A_PIN, muxChannel & 0x01);
  digitalWrite(LCR_RANGE_SEL_B_PIN, (muxChannel >> 1) & 0x01);
}


// Select one calibrated TIA feedback preset.
//
// This keeps the physical MAX4582 selection and the effective resistance
// used by the Kelvin calculation synchronized.
void selectLCRFeedbackPreset(uint8_t presetIndex)
{
  if (presetIndex >= FEEDBACK_PRESET_COUNT)
    return;

  setLCRFeedbackRange(feedbackPresets[presetIndex].muxChannel);

  lcrSettings.feedbackResistance =
    feedbackPresets[presetIndex].effectiveResistance;

#if LCR_CAPTURE_DEBUG
  Debug.print("LCR range: ");
  Debug.print(feedbackPresets[presetIndex].label);
  Debug.print("  channel=");
  Debug.print(feedbackPresets[presetIndex].muxChannel);
  Debug.print("  effective Rf=");
  Debug.println(feedbackPresets[presetIndex].effectiveResistance, 2);
#endif
}


// Return the feedback-preset index currently represented by the calibrated
// effective resistance stored in the measurement settings.
int8_t getLCRFeedbackPresetIndex(float feedbackResistance)
{
  for (uint8_t i = 0; i < FEEDBACK_PRESET_COUNT; i++) {
    if (fabsf(feedbackResistance -
              feedbackPresets[i].effectiveResistance) < 0.01f) {
      return i;
    }
  }

  return -1;
}


// Set the AD9833 frequency directly for generator hardware diagnostics.
// Normal Measure and Sweep operation controls the generator through the
// LCR measurement backend instead.
void testLCRGeneratorFrequency(uint32_t frequency)
{
  lcrDDS.setFrequencyHz(frequency);

  Debug.print("AD9833 frequency set to ");
  Debug.print(frequency);
  Debug.println(" Hz");
}


// Temporarily force the voltage PGA to a selected gain for scope
// characterization. The selected state remains active until changed
// elsewhere by normal LCR operation or another diagnostic call.
void testLCRVoltagePGAGain(LCRPGAGain gain)
{
  selectLCRVoltagePGAGain(gain);

  Debug.print("LCR diagnostic V-PGA set to ");
  Debug.print(getLCRPGAGainValue(gain), 0);
  Debug.println("x");
}


// Configure the reusable 8-bit sprite used for dynamic LCR measurement
// fields. The buffer remains reserved so Measure rendering never requires
// runtime allocation while networking is active.
void initializeLCRValueSprite()
{
  if (lcrValueSprite.created())
    return;

  int16_t spriteW = max(
    lcrLayout.primary.w,
    lcrLayout.secondary.w
  );

  int16_t spriteH = max(
    lcrLayout.primary.h,
    lcrLayout.secondary.h
  );

  lcrValueSprite.setColorDepth(4);

  void *spriteBuffer =
    lcrValueSprite.createSprite(spriteW, spriteH);

  if (spriteBuffer == nullptr) {
    Serial.print("ERROR: Unable to allocate LCR Measure sprite ");
    Serial.print(spriteW);
    Serial.print(" x ");
    Serial.println(spriteH);
    return;
  }

  lcrValueSprite.createPalette( lcrSpritePalette, 16);
  lcrValueSprite.fillSprite(LCR_SPRITE_BLACK);
  lcrValueSprite.setTextColor( LCR_SPRITE_WHITE, LCR_SPRITE_BLACK);

#if LCR_CAPTURE_DEBUG
  Debug.print("LCR Measure sprite allocated: ");
  Debug.print(spriteW);
  Debug.print(" x ");
  Debug.print(spriteH);
  Debug.print("  free heap=");
  Debug.println(rp2040.getFreeHeap());
#endif
}


// Reserve the Measure display sprite early so dynamic value rendering never
// depends on a runtime allocation while networking is active.
bool reserveLCRMeasureSprite()
{
  initializeLCRValueSprite();

  return lcrValueSprite.created();
}


// Reserve the full Sweep display sprite for the lifetime of the firmware.
// Allocation is performed early so Sweep rendering never depends on a large
// runtime heap allocation while networking is active.
bool reserveLCRSweepSprite()
{
  if (lcrSweepSprite.created())
    return true;

  lcrSweepSprite.setColorDepth(4);

  void *spriteBuffer = lcrSweepSprite.createSprite(
    lcrLayout.content.w,
    lcrLayout.content.h
  );

  if (spriteBuffer == nullptr) {
    Debug.println("ERROR: Unable to reserve LCR Sweep sprite");
    return false;
  }

  lcrSweepSprite.createPalette( lcrSpritePalette, 16);
  lcrSweepSprite.fillSprite(LCR_SPRITE_BLACK);
  lcrSweepSprite.setTextColor(LCR_SPRITE_WHITE, LCR_SPRITE_BLACK);

#if LCR_CAPTURE_DEBUG
  Debug.print("Reserved LCR Sweep sprite: ");
  Debug.print(lcrLayout.content.w);
  Debug.print(" x ");
  Debug.print(lcrLayout.content.h);
  Debug.print("  free heap=");
  Debug.println(rp2040.getFreeHeap());
#endif

  return true;
}


// Calculate only the major screen regions shared by every LCR analyzer tab.
// Tab-specific and selector-specific geometry is calculated separately so
// this function remains independent of individual instrument screens.
void calculateLCRLayout()
{
  const int16_t screenW = display.width();
  const int16_t screenH = display.height();

  // The LCR tabs now occupy the top of the screen directly. The previous
  // title/Back header was redundant and its space is reclaimed for content.
  const int16_t tabsH = screenH * LCR_TAB_HEIGHT_PERCENT / 100;
  const int16_t footerH = screenH * LCR_FOOTER_HEIGHT_PERCENT / 100;

  const int16_t contentY = tabsH;
  const int16_t contentH = screenH - tabsH - footerH;
  const int16_t footerY = screenH - footerH;

  lcrLayout.tabs = { 0, 0, screenW, tabsH };

  // Divide the analyzer tab bar into four equal touch regions.
  // These rectangles are shared by tab drawing and touch detection so the
  // visible navigation controls always match their active touch areas.
  const int16_t tabCount = 4;
  const int16_t tabW = lcrLayout.tabs.w / tabCount;

  for (int16_t i = 0; i < tabCount; i++) {
    int16_t x = lcrLayout.tabs.x + i * tabW;

    int16_t w = (i == tabCount - 1)
      ? lcrLayout.tabs.w - tabW * i
      : tabW;

    lcrLayout.tabButtons[i] = { x, lcrLayout.tabs.y, w, lcrLayout.tabs.h };
  }

  lcrLayout.content = { 0, contentY, screenW, contentH };
  lcrLayout.footer = { 0, footerY, screenW, footerH };
}



// Divide the Measure content into primary, equivalent-model, impedance, and
// operating-context regions plus the four Measure soft-key touch regions.
void calculateMeasureLayout()
{
  const LCRRect &content = lcrLayout.content;
  const LCRRect &footer = lcrLayout.footer;

  const int16_t primaryH =
    content.h * LCR_PRIMARY_HEIGHT_PERCENT / 100;
  const int16_t secondaryH =
    content.h * LCR_SECONDARY_HEIGHT_PERCENT / 100;
  const int16_t impedanceH =
    content.h * LCR_IMPEDANCE_HEIGHT_PERCENT / 100;

  const int16_t secondaryY = content.y + primaryH;
  const int16_t impedanceY = secondaryY + secondaryH;
  const int16_t contextY = impedanceY + impedanceH;
  const int16_t contextH = content.y + content.h - contextY;

  lcrLayout.primary = {content.x, content.y, content.w, primaryH};
  lcrLayout.secondary = {content.x, secondaryY, content.w, secondaryH};
  lcrLayout.impedance = {content.x, impedanceY, content.w, impedanceH};
  lcrLayout.context = {content.x, contextY, content.w, contextH};

  const int16_t softKeyCount = 4;
  const int16_t softKeyW = footer.w / softKeyCount;

  for (int16_t i = 0; i < softKeyCount; i++) {
    int16_t x = footer.x + i * softKeyW;
    int16_t w = (i == softKeyCount - 1)
      ? footer.w - softKeyW * i : softKeyW;

    lcrLayout.measureSoftKeys[i] = {x, footer.y, w, footer.h};
  }
}


// Divide the Sweep Setup content into six interactive rows with vertical
// padding to separate the controls from the top navigation and footer.
// The same row rectangles are used for drawing and touch detection so
// Sweep controls remain aligned on different display resolutions.
void calculateSweepLayout()
{
  const LCRRect &content = lcrLayout.content;

  // Leave vertical space between Sweep controls and the top navigation/footer.
  // This reduces accidental activation of adjacent controls near the edges.
  const int16_t verticalPadding = 8;
  const int16_t rowsY = content.y + verticalPadding;
  const int16_t rowsH = content.h - verticalPadding * 2;

  const int16_t rowCount = 6;
  const int16_t rowH = rowsH / rowCount;

  for (int16_t i = 0; i < rowCount; i++) {
    int16_t y = rowsY + i * rowH;

    int16_t h = (i == rowCount - 1)
      ? content.h - rowH * i
      : rowH;

    lcrLayout.sweepSetupRows[i] = { content.x, y, content.w, h };
  }

  // Use the complete Sweep footer as the Sweep action touch region.
  // Drawing and touch detection therefore share the same geometry.
  lcrLayout.sweepButton = lcrLayout.footer;

  // Define the progress-bar region used while a Sweep is running.
  lcrLayout.sweepProgress = {
    static_cast<int16_t>( content.x + content.w * 10 / 100),
    static_cast<int16_t>( content.y + content.h * 25 / 100),
    static_cast<int16_t>( content.w * 80 / 100),
    static_cast<int16_t>( display.height() * 8 / 100)
  };

  // The Running-state Cancel action occupies the complete footer.
  lcrLayout.sweepCancelButton = lcrLayout.footer;

  // Divide the Sweep Results footer into Setup and Sweep actions.
  // These regions are shared by drawing and touch handling.
  const int16_t resultsButtonW = lcrLayout.footer.w / 2;

  lcrLayout.sweepResultsSetupButton = {
    lcrLayout.footer.x,
    lcrLayout.footer.y,
    resultsButtonW,
    lcrLayout.footer.h
  };

  lcrLayout.sweepResultsSweepButton = {
    static_cast<int16_t>(
      lcrLayout.footer.x + resultsButtonW
    ),
    lcrLayout.footer.y,
    static_cast<int16_t>(
      lcrLayout.footer.w - resultsButtonW
    ),
    lcrLayout.footer.h
  };

  // Calculate the Sweep Results control strip.
  // The complete strip is touchable, providing a large target for changing
  // the plotted quantity without interfering with graph cursor interaction.
  const int16_t plotControlH = content.h * LCR_SWEEP_PLOT_CONTROL_PERCENT / 100;

  lcrLayout.sweepPlotControl = {
    content.x,
    content.y,
    content.w,
    plotControlH
  };

  // Calculate the Sweep Results graph below the control strip.
  // Margins around the graph provide room for axis values and frequency labels.
  const int16_t plotLeft = content.w * LCR_SWEEP_PLOT_LEFT_PERCENT / 100;
  const int16_t plotRight = content.w * LCR_SWEEP_PLOT_RIGHT_PERCENT / 100;
  const int16_t plotTop = content.h * LCR_SWEEP_PLOT_TOP_PERCENT / 100;
  const int16_t plotBottom = content.h * LCR_SWEEP_PLOT_BOTTOM_PERCENT / 100;
  const int16_t plotAreaY = content.y + plotControlH;
  const int16_t plotAreaH = content.h - plotControlH;

  lcrLayout.sweepPlot = {
    static_cast<int16_t>(
      content.x + plotLeft
    ),
    static_cast<int16_t>(
      plotAreaY + plotTop
    ),
    static_cast<int16_t>(
      content.w - plotLeft - plotRight
    ),
    static_cast<int16_t>(
      plotAreaH - plotTop - plotBottom
    )
  };
}


// Calculate the number of measurements produced by a linear sweep.
// Invalid settings return zero rather than allowing divide-by-zero or an
// inverted frequency range to propagate into the sweep engine.
uint32_t calculateLinearSweepPointCount(const SweepSettings &settings)
{
  if (settings.stepFrequency == 0)
    return 0;

  if (settings.stopFrequency < settings.startFrequency)
    return 0;

  return
    (settings.stopFrequency - settings.startFrequency) /
    settings.stepFrequency + 1;
}


// Calculate the number of measurements produced by a logarithmic sweep.
// Measurement density is specified in points per decade, with one
// additional point included for the initial Start frequency.
uint32_t calculateLogSweepPointCount(const SweepSettings &settings)
{
  if (settings.startFrequency == 0)
    return 0;

  if (settings.stopFrequency <= settings.startFrequency)
    return 0;

  if (settings.pointsPerDecade == 0)
    return 0;

  float decades =
    log10f(
      static_cast<float>(settings.stopFrequency) /
      static_cast<float>(settings.startFrequency)
    );

  uint32_t intervals =
    static_cast<uint32_t>(
      ceilf(decades * settings.pointsPerDecade)
    );

  return intervals + 1;
}


// Return the number of measurement points required by the active Sweep
// configuration. The appropriate calculation is selected by Sweep mode.
uint32_t calculateSweepPointCount(const SweepSettings &settings)
{
  if (settings.mode == LCR_SWEEP_LINEAR)
    return calculateLinearSweepPointCount(settings);

  return calculateLogSweepPointCount(settings);
}


// Calculate the frequency for one point in a linear Sweep.
// Frequencies advance from Start using the configured fixed step size.
// The final generated frequency is limited to the configured Stop value.
uint32_t calculateLinearSweepFrequency(const SweepSettings &settings,
                                       uint32_t pointIndex)
{
  uint64_t frequency =
    static_cast<uint64_t>(settings.startFrequency) +
    static_cast<uint64_t>(pointIndex) *
    static_cast<uint64_t>(settings.stepFrequency);

  if (frequency > settings.stopFrequency)
    frequency = settings.stopFrequency;

  return static_cast<uint32_t>(frequency);
}


// Calculate the frequency for one point in a logarithmic Sweep.
// Each point advances by the configured number of points per decade.
// The final generated frequency is limited to the configured Stop value.
uint32_t calculateLogSweepFrequency(const SweepSettings &settings,
                                    uint32_t pointIndex)
{
  if (pointIndex == 0)
    return settings.startFrequency;

  float exponent =
    static_cast<float>(pointIndex) /
    static_cast<float>(settings.pointsPerDecade);

  float frequency =
    static_cast<float>(settings.startFrequency) *
    powf(10.0f, exponent);

  if (frequency > settings.stopFrequency)
    frequency = settings.stopFrequency;

  return static_cast<uint32_t>(
    roundf(frequency)
  );
}


// Calculate the requested frequency for any Sweep point.
// The Sweep engine uses this function without needing to know whether the
// active configuration is Linear or Logarithmic.
uint32_t calculateSweepFrequency(const SweepSettings &settings,
                                 uint32_t pointIndex)
{
  if (settings.mode == LCR_SWEEP_LINEAR) {
    return calculateLinearSweepFrequency(
      settings,
      pointIndex
    );
  }

  return calculateLogSweepFrequency(
    settings,
    pointIndex
  );
}



// Validate the complete Sweep configuration before acquisition begins.
// In addition to checking the frequency parameters, this prevents a Sweep
// configuration from exceeding the allocated result-storage capacity.
bool isLCRSweepConfigurationValid(const SweepSettings &settings)
{
  if (settings.startFrequency == 0)
    return false;

  if (settings.stopFrequency <= settings.startFrequency)
    return false;

  if (settings.mode == LCR_SWEEP_LINEAR) {
    if (settings.stepFrequency == 0)
      return false;
  }

  if (settings.mode == LCR_SWEEP_LOG) {
    if (settings.pointsPerDecade == 0)
      return false;
  }

  uint32_t pointCount = calculateSweepPointCount(settings);

  if (pointCount == 0)
    return false;

  if (pointCount > LCR_MAX_SWEEP_POINTS)
    return false;

  return true;
}




// Calculate geometry shared by modal selectors.
// Selector dimensions are controlled by the common LCR UI tuning constants
// so visual adjustments do not require changes to the layout algorithm.
void calculateSelectorLayout()
{
  const LCRRect &content = lcrLayout.content;
  const LCRRect &footer = lcrLayout.footer;
  const int16_t selectorH = content.h + footer.h;

  lcrLayout.selector = {
    content.x,
    content.y,
    content.w,
    selectorH
  };

  const int16_t cancelW =
    lcrLayout.selector.w *
    LCR_SELECTOR_CANCEL_WIDTH_PERCENT / 100;

  const int16_t cancelH =
    lcrLayout.selector.h *
    LCR_SELECTOR_CANCEL_HEIGHT_PERCENT / 100;

  const int16_t cancelX =
    lcrLayout.selector.x +
    (lcrLayout.selector.w - cancelW) / 2;

  const int16_t cancelY =
    lcrLayout.selector.y +
    lcrLayout.selector.h -
    cancelH -
    lcrLayout.selector.h *
      LCR_SELECTOR_CANCEL_BOTTOM_PERCENT / 100;

  lcrLayout.selectorCancel = {
    cancelX,
    cancelY,
    cancelW,
    cancelH
  };
}



// Arrange a variable number of selector buttons into a centered grid.
// Button count determines the grid arrangement while common UI tuning
// constants control spacing and maximum button size.
void calculateSelectorButtonGrid(LCRRect *buttons, uint8_t count)
{
  if (count == 0)
    return;

  count = min(count, LCR_MAX_SELECTOR_BUTTONS);

  const LCRRect &selector = lcrLayout.selector;

  uint8_t columns;

  // Preserve the existing layouts while allowing up to 12 choices in 3 rows.
  if (count <= 3)
    columns = count;
  else if (count == 4)
    columns = 2;
  else if (count <= 9)
    columns = 3;
  else
    columns = 4;

  uint8_t rows = (count + columns - 1) / columns;

  const int16_t marginX = selector.w * LCR_SELECTOR_MARGIN_PERCENT / 100;
  const int16_t gapX = selector.w * LCR_SELECTOR_GAP_X_PERCENT / 100;
  const int16_t gapY = selector.h * LCR_SELECTOR_GAP_Y_PERCENT / 100;
  const int16_t gridTop = selector.y + selector.h * 
                            LCR_SELECTOR_TOP_PERCENT / 100;

  const int16_t gridBottom =
    lcrLayout.selectorCancel.y -
    selector.h * LCR_SELECTOR_BOTTOM_GAP_PERCENT / 100;

  const int16_t availableGridH = gridBottom - gridTop;

  const int16_t buttonW =
    (selector.w -
     marginX * 2 -
     gapX * (columns - 1)) / columns;

  const int16_t maxButtonH = display.height() * 
                              LCR_SELECTOR_BUTTON_HEIGHT_PERCENT / 100;

  int16_t buttonH = (availableGridH - gapY * (rows - 1)) / rows;

  buttonH = min(buttonH, maxButtonH);

  const int16_t actualGridH = rows * buttonH + (rows - 1) * gapY;
  const int16_t centeredGridTop = gridTop + (availableGridH - actualGridH) / 2;

  for (uint8_t i = 0; i < count; i++) {
    uint8_t row = i / columns;
    uint8_t column = i % columns;

    uint8_t itemsInRow =
      min(
        static_cast<uint8_t>(columns),
        static_cast<uint8_t>(count - row * columns)
      );

    int16_t rowWidth = itemsInRow * buttonW + (itemsInRow - 1) * gapX;
    int16_t rowX = selector.x + (selector.w - rowWidth) / 2;
    int16_t x = rowX + column * (buttonW + gapX);
    int16_t y = centeredGridTop + row * (buttonH + gapY);

    buttons[i] = { x, y, buttonW, buttonH };
  }
}



// Calculate frequency-selector geometry from the frequency preset table.
// No button count or arrangement is duplicated outside the preset data.
void calculateFrequencySelectorLayout()
{
  calculateSelectorButtonGrid(
    lcrLayout.frequencyPresets,
    FREQUENCY_PRESET_COUNT
  );
}


// Calculate TIA-range selector geometry from the feedback preset table.
// No button count or arrangement is duplicated outside the preset data.
void calculateFeedbackSelectorLayout()
{
  calculateSelectorButtonGrid(
    lcrLayout.feedbackPresets,
    FEEDBACK_PRESET_COUNT
  );
}


// Calculate More-menu geometry using the shared selector grid.
// The menu currently contains independent current and voltage PGA controls.
void calculateMoreSelectorLayout()
{
  calculateSelectorButtonGrid(
    lcrLayout.morePresets,
    3
  );
}


// Calculate PGA gain-selector geometry using the shared selector grid.
// Both voltage and current PGA controls use the same four gain choices.
void calculatePGASelectorLayout()
{
  calculateSelectorButtonGrid(
    lcrLayout.pgaPresets,
    4
  );
}


// Calculate Sweep-mode selector geometry using the shared selector grid.
// The two available modes are automatically positioned within the common
// modal selector region.
void calculateSweepModeSelectorLayout()
{
  calculateSelectorButtonGrid(
    lcrLayout.sweepModePresets,
    2
  );
}


// Calculate linear Sweep-step selector geometry using the shared dynamic
// selector grid and the number of entries in the Sweep-step preset table.
void calculateSweepStepSelectorLayout()
{
  calculateSelectorButtonGrid(
    lcrLayout.sweepStepPresets,
    SWEEP_STEP_PRESET_COUNT
  );
}


// Calculate logarithmic Sweep-density selector geometry using the shared
// dynamic selector grid and the number of available density presets.
void calculateSweepDensitySelectorLayout()
{
  calculateSelectorButtonGrid(
    lcrLayout.sweepDensityPresets,
    SWEEP_DENSITY_PRESET_COUNT
  );
}


// Calculate Sweep Results plot-selector geometry using the common dynamic
// selector grid and the number of available plot quantities.
void calculateSweepPlotSelectorLayout()
{
  calculateSelectorButtonGrid(
    lcrLayout.sweepPlotPresets,
    SWEEP_PLOT_PRESET_COUNT
  );
}


// Calculate interactive row geometry for the Settings tab.
//
// Rref and voltage-PGA mode controls share the same Auto/Manual layout.
// Current PGA remains manually controlled and therefore needs no buttons.
void calculateSettingsLayout()
{
  const LCRRect &content = lcrLayout.content;

  int16_t rowHeight = content.h / 4;

  for (uint8_t i = 0; i < 4; i++) {
    lcrLayout.settingsRows[i] = {
      content.x,
      static_cast<int16_t>(content.y + i * rowHeight),
      content.w,
      rowHeight
    };
  }

  int16_t buttonWidth = content.w / 4;

  //
  // Rref Auto / Manual controls
  //

  const LCRRect &rangeRow = lcrLayout.settingsRows[0];

  int16_t rangeButtonX =
    rangeRow.x + rangeRow.w / 2;

  lcrLayout.rangeModeButtons[0] = {
    rangeButtonX,
    rangeRow.y,
    buttonWidth,
    rangeRow.h
  };

  lcrLayout.rangeModeButtons[1] = {
    static_cast<int16_t>(rangeButtonX + buttonWidth),
    rangeRow.y,
    buttonWidth,
    rangeRow.h
  };

  //
  // Voltage-PGA Auto / Manual controls
  //

  const LCRRect &voltageRow = lcrLayout.settingsRows[1];

  int16_t voltageButtonX =
    voltageRow.x + voltageRow.w / 2;

  lcrLayout.voltagePgaModeButtons[0] = {
    voltageButtonX,
    voltageRow.y,
    buttonWidth,
    voltageRow.h
  };

  lcrLayout.voltagePgaModeButtons[1] = {
    static_cast<int16_t>(voltageButtonX + buttonWidth),
    voltageRow.y,
    buttonWidth,
    voltageRow.h
  };
}


// Initialize the LCR analyzer and calculate all currently supported UI
// geometry before drawing the instrument screen.
void initializeLCR()
{
  // Configure the MAX4582 TIA feedback-range select lines.
  pinMode(LCR_RANGE_SEL_A_PIN, OUTPUT);
  pinMode(LCR_RANGE_SEL_B_PIN, OUTPUT);

  // Configure the independent MAX4052 voltage/current PGA address lines.
  pinMode(LCR_PGA_V_A_PIN, OUTPUT);
  pinMode(LCR_PGA_V_B_PIN, OUTPUT);
  pinMode(LCR_PGA_I_A_PIN, OUTPUT);
  pinMode(LCR_PGA_I_B_PIN, OUTPUT);

  clearLCRVoltagePGACorrections();

  // Begin with both measurement PGAs at unity gain. This preserves the
  // existing measurement model while giving the MAX4052s a defined state.
  setLCRVoltagePGAGain(lcrSettings.voltagePgaGain);
  setLCRCurrentPGAGain(lcrSettings.currentPgaGain);

  // Start on X1 / 1 kOhm so the physical feedback path and calibrated
  // effective resistance begin synchronized.
  selectLCRFeedbackPreset(1);

  calculateLCRLayout();
  calculateMeasureLayout();
  calculateSweepLayout();
  calculateSelectorLayout();
  calculateFrequencySelectorLayout();
  calculateFeedbackSelectorLayout();
  calculateMoreSelectorLayout();
  calculatePGASelectorLayout();
  calculateSweepModeSelectorLayout();
  calculateSweepStepSelectorLayout();
  calculateSweepDensitySelectorLayout();
  calculateSweepPlotSelectorLayout();
  calculateSettingsLayout();

  //
  // Entering LCR begins on Measure, so allocate its smaller dynamic-value
  // sprite here. The full Sweep sprite was reserved earlier during startup.
  //
  initializeLCRValueSprite();

  display.fillScreen(BGCOLOR);
}



// Return true when a screen coordinate lies inside a rectangular UI region.
// This allows the same calculated geometry to be shared by drawing and
// touchscreen hit detection.
bool pointInLCRRect(uint16_t x, uint16_t y, const LCRRect &rect)
{
  return x >= rect.x &&
         x < rect.x + rect.w &&
         y >= rect.y &&
         y < rect.y + rect.h;
}


// value formatters
//

// Format a raw measurement using the supplied engineering scale and unit.
// This helper keeps engineering-prefix selection separate from the display
// code so the same formatting can be reused throughout the analyzer.
LCRFormattedValue formatEngineeringValue(float value,
                                          float scale,
                                          const char *unit,
                                          uint8_t decimals)
{
  LCRFormattedValue result;
  float scaledValue = value * scale;
  snprintf( result.value, sizeof(result.value), "%.*f", decimals, scaledValue);
  snprintf( result.unit, sizeof(result.unit), "%s", unit);

  return result;
}


// Format capacitance using an appropriate engineering unit.
// The selected unit keeps the displayed numeric value within a practical
// range while the underlying measurement remains stored in farads.
LCRFormattedValue formatCapacitance(float farads)
{
  float magnitude = fabs(farads);

  if (magnitude < 1.0e-9f) {
    return formatEngineeringValue( farads, 1.0e12f, "pF", 2);
  }

  if (magnitude < 1.0e-6f) {
    return formatEngineeringValue( farads, 1.0e9f, "nF", 2);
  }

  if (magnitude < 1.0e-3f) {
    return formatEngineeringValue( farads, 1.0e6f, "uF", 2);
  }

  return formatEngineeringValue( farads, 1.0f, "F", 3);
}


// Format inductance using an appropriate engineering unit.
// Raw inductance remains stored in henries while the displayed value is
// scaled to uH, mH, or H as appropriate.
LCRFormattedValue formatInductance(float henries)
{
  float magnitude = fabs(henries);

  if (magnitude < 1.0e-3f) {
    return formatEngineeringValue( henries, 1.0e6f, "uH", 2);
  }

  if (magnitude < 1.0f) {
    return formatEngineeringValue( henries, 1.0e3f, "mH", 2);
  }

  return formatEngineeringValue( henries, 1.0f, "H", 3);
}


// Format impedance or resistance using Ohm, kOhm, or MOhm.
// This formatter can be reused for impedance magnitude, resistance,
// reactance, series/parallel resistance, and reference-resistor values.
LCRFormattedValue formatImpedance(float ohms)
{
  float magnitude = fabs(ohms);

  if (magnitude >= 1.0e6f) {
    return formatEngineeringValue( ohms, 1.0e-6f, "MOhm", 2);
  }

  if (magnitude >= 1.0e3f) {
    return formatEngineeringValue( ohms, 1.0e-3f, "kOhm", 2);
  }

  return formatEngineeringValue( ohms, 1.0f, "Ohm", 2);
}


// Format frequency using compact engineering notation.
// Decimal precision decreases as the displayed magnitude increases,
// providing roughly four significant digits without unnecessary zeros.
LCRFormattedValue formatFrequency(uint32_t frequencyHz)
{
  if (frequencyHz >= 1000000UL) {
    float frequencyMHz = frequencyHz * 1.0e-6f;

    uint8_t decimals =
      frequencyMHz < 10.0f ? 3 :
      frequencyMHz < 100.0f ? 2 : 1;

    return formatEngineeringValue( frequencyHz, 1.0e-6f, "MHz", decimals);
  }

  if (frequencyHz >= 1000UL) {
    float frequencyKHz = frequencyHz * 1.0e-3f;

    uint8_t decimals =
      frequencyKHz < 10.0f ? 3 :
      frequencyKHz < 100.0f ? 2 : 1;

    return formatEngineeringValue( frequencyHz, 1.0e-3f, "kHz", decimals);
  }

  return formatEngineeringValue( frequencyHz, 1.0f, "Hz", 0);
}


// Print a frequency at the current display cursor using compact engineering
// units. Frequency remains stored internally as integer Hz.
void printLCRFrequency(uint32_t frequencyHz)
{
  LCRFormattedValue formatted = formatFrequency(frequencyHz);

  display.print(formatted.value);
  display.print(" ");
  display.print(formatted.unit);
}


// Format an LCR value into a compact single-string axis label.
// The existing engineering formatter supplies the numeric value and unit;
// this helper combines them for use around Sweep plots.
void makeLCRAxisLabel(char *buffer,
                      size_t bufferSize,
                      const LCRFormattedValue &formatted)
{
  snprintf(
    buffer,
    bufferSize,
    "%s %s",
    formatted.value,
    formatted.unit
  );
}


//
// Touch handlers
//

// Handle touches on the four top-level analyzer tabs.
// Leaving the Measure tab resets measurement state to LIVE so returning
// to Measure always resumes acquisition rather than restoring stale HOLD data.
void handleLCRTabTouch(uint16_t x, uint16_t y)
{
  for (uint8_t i = 0; i < 4; i++) {
    if (!pointInLCRRect(
          x,
          y,
          lcrLayout.tabButtons[i])) {

      continue;
    }

    LCRTab newTab = static_cast<LCRTab>(i);

    // Ignore touches on the already active tab.
    if (newTab == lcrTab)
      return;

    // HOLD data is only meaningful while remaining on the Measure tab.
    // Leaving Measure resets it so the next visit begins with live data.
    if (lcrTab == LCR_TAB_MEASURE) {
      lcrMeasureState = LCR_MEASURE_LIVE;
    }

    lcrTab = newTab;

    //
    // Both LCR display sprites remain reserved once allocated. Returning to
    // Measure therefore requires no runtime framebuffer allocation.
    //
    if (lcrTab == LCR_TAB_MEASURE &&
        !lcrValueSprite.created()) {

      initializeLCRValueSprite();
    }

    lcrUIState = LCR_UI_NORMAL;
    lcrDisplayDirty = true;

    drawLCRScreen();

    return;
  }
}


// Handle touches within the Measure-tab soft-key footer.
// Frequency, reference-resistor, and LIVE/HOLD controls are active;
// More remains reserved for a future milestone.
void handleMeasureSoftKeyTouch(uint16_t x, uint16_t y)
{
  // Open the frequency preset selector.
  if (pointInLCRRect(x, y, lcrLayout.measureSoftKeys[0])) {
    lcrFrequencyTarget = LCR_FREQ_MEASURE;
    lcrUIState = LCR_UI_FREQ_SELECT;
    drawLCRFrequencySelector();
    return;
  }

  // Open the feedback-range selector only when manual ranging is enabled.
  // Auto mode owns the feedback-range selection.
  if (pointInLCRRect(x, y, lcrLayout.measureSoftKeys[1])) {
    if (lcrSettings.autoRange)
      return;

    lcrRangeTarget = LCR_RANGE_MEASURE;
    lcrUIState = LCR_UI_REF_SELECT;

    drawLCRFeedbackSelector();
    return;
  }

  // LIVE / HOLD
  if (pointInLCRRect(x, y, lcrLayout.measureSoftKeys[2])) {
    if (lcrMeasureState == LCR_MEASURE_LIVE)
      lcrMeasureState = LCR_MEASURE_HOLD;
    else
      lcrMeasureState = LCR_MEASURE_LIVE;

    //
    // Publish the state change immediately so the web display reflects
    // LIVE/HOLD even when HOLD stops further measurement acquisition.
    //
    publishLCRWebMeasurement( lcrMeasurement, lcrSettings);

    drawMeasureSoftKeys();

    // Force an immediate measurement when returning to LIVE.
    if (lcrMeasureState == LCR_MEASURE_LIVE)
      lcrDisplayDirty = true;

    return;
  }

  // Open the More menu for additional Measure controls.
  if (pointInLCRRect(x, y, lcrLayout.measureSoftKeys[3])) {
    lcrUIState = LCR_UI_MORE_SELECT;

    publishLCRWebUIState();
    drawLCRMoreSelector();
    return;
  }
}


// Handle touch input while the shared frequency selector is displayed.
// The selected value is applied to whichever frequency setting opened the
// selector: Measure frequency, Sweep Start, or Sweep Stop. Cancel returns
// to the originating screen without modifying the current setting.
void handleLCRFrequencySelectorTouch(uint16_t x, uint16_t y)
{
  // Handle selectable frequency presets. Disabled Sweep limits ignore touch
  // input so an invalid Start/Stop combination cannot be created through
  // the normal user interface.
  for (uint8_t i = 0; i < FREQUENCY_PRESET_COUNT; i++) {
    if (!pointInLCRRect(
          x,
          y,
          lcrLayout.frequencyPresets[i])) {

      continue;
    }

    uint32_t frequency = frequencyPresets[i].value;

    if (!isLCRFrequencyPresetEnabled(frequency))
      return;

    setLCRSelectedFrequency(frequency);

#if LCR_CAPTURE_DEBUG
    // Report the frequency selected before returning to the originating screen.
    Debug.print("LCR frequency selected: ");
    Debug.print(frequency);
    Debug.print(" Hz  target=");
    Debug.println(static_cast<uint8_t>(lcrFrequencyTarget));
#endif

    if (lcrFrequencyTarget == LCR_FREQ_MEASURE) {
      returnToLCRMeasureScreen();
    } else {
      lcrUIState = LCR_UI_NORMAL;
      lcrDisplayDirty = true;

      drawLCRScreen();
    }

    return;
  }

  // Cancel closes the selector without changing the current frequency.
  if (pointInLCRRect(
        x,
        y,
        lcrLayout.selectorCancel)) {

    if (lcrFrequencyTarget == LCR_FREQ_MEASURE) {
      returnToLCRMeasureScreen();
    } else {
      lcrUIState = LCR_UI_NORMAL;

      drawLCRScreen();
    }

    return;
  }
}


// Handle controls on the Measure More selector.
//
// Current PGA is always manually selectable. Voltage PGA is selectable only
// when Settings gives manual ownership to the user.
void handleLCRMoreSelectorTouch(uint16_t x, uint16_t y)
{
  // Current-measurement PGA is currently always manual.
  if (pointInLCRRect(x, y, lcrLayout.morePresets[0])) {
    lcrPGATarget = LCR_PGA_TARGET_CURRENT;
    lcrUIState = LCR_UI_PGA_SELECT;

    publishLCRWebUIState();
    drawLCRPGASelector();
    return;
  }

  // Voltage-measurement PGA can be edited only in Manual mode.
  if (pointInLCRRect(x, y, lcrLayout.morePresets[1])) {
    if (lcrSettings.autoVoltagePga)
      return;

    lcrPGATarget = LCR_PGA_TARGET_VOLTAGE;
    lcrUIState = LCR_UI_PGA_SELECT;

    publishLCRWebUIState();
    drawLCRPGASelector();
    return;
  }

  // Leave the LCR analyzer and return to the oscilloscope.
  if (pointInLCRRect(x, y, lcrLayout.morePresets[2])) {
    exitLCRMode();
    return;
  }

  // Exit More and return to the Measure screen.
  if (pointInLCRRect(x, y, lcrLayout.selectorCancel)) {
    returnToLCRMeasureScreen();
    return;
  }
}


// Handle touch input while the shared PGA gain selector is displayed.
void handleLCRPGASelectorTouch(uint16_t x, uint16_t y)
{
  for (uint8_t i = 0; i < 4; i++) {
    if (!pointInLCRRect(x, y, lcrLayout.pgaPresets[i]))
      continue;

    LCRPGAGain gain = static_cast<LCRPGAGain>(i);

    // Apply the manual selection through the shared wrappers so software
    // configuration and physical PGA mux state remain synchronized.
    if (lcrPGATarget == LCR_PGA_TARGET_CURRENT) {
      selectLCRCurrentPGAGain(gain);
    } else {
      selectLCRVoltagePGAGain(gain);
    }

    // Publish the changed PGA state immediately so the browser front panel
    // remains synchronized with the physical TFT.
    publishLCRWebUIState();

    returnToLCRMoreSelector();
    return;
  }

  // Cancel returns to More without changing either PGA.
  if (pointInLCRRect(x, y, lcrLayout.selectorCancel)) {
    returnToLCRMoreSelector();
    return;
  }
}


// Handle touch input while the reference-resistor selector is displayed.
// Selecting a reference updates the shared measurement settings and resumes
// LIVE acquisition; Cancel closes the selector without changing anything.
void handleLCRFeedbackSelectorTouch(uint16_t x, uint16_t y)
{
  // Match touches against the reference preset table so button labels,
  // values, layout, and touch behavior all originate from one definition.
  for (uint8_t i = 0; i < FEEDBACK_PRESET_COUNT; i++) {
    if (pointInLCRRect(
          x,
          y,
          lcrLayout.feedbackPresets[i])) {

      // Select the physical MAX4582 path and its calibrated effective Rf.
      selectLCRFeedbackPreset(i);

      // Selecting a Measure range resumes continuous acquisition.
      if (lcrRangeTarget == LCR_RANGE_MEASURE)
        lcrMeasureState = LCR_MEASURE_LIVE;

      returnFromLCRFeedbackSelector();
      return;
    }
  }

  if (pointInLCRRect(x, y, lcrLayout.selectorCancel)) {
    returnFromLCRFeedbackSelector();
    return;
  }
}


// Handle interactive controls on the Sweep Setup screen.
// Frequency limits, Sweep mode, Step/Density, and manual TIA range
// selection reuse the common selector interfaces where appropriate.
void handleLCRSweepSetupTouch(uint16_t x, uint16_t y)
{
  // Open the Sweep-Start selector.
  if (pointInLCRRect( x, y, lcrLayout.sweepSetupRows[0])) {
    lcrFrequencyTarget = LCR_FREQ_SWEEP_START;
    lcrUIState = LCR_UI_FREQ_SELECT;

    drawLCRFrequencySelector();
    return;
  }

  // Open the Sweep-Stop selector.
  if (pointInLCRRect( x, y, lcrLayout.sweepSetupRows[1])) {
    lcrFrequencyTarget = LCR_FREQ_SWEEP_STOP;
    lcrUIState = LCR_UI_FREQ_SELECT;

    drawLCRFrequencySelector();
    return;
  }

  // Open the Sweep-mode selector.
  if (pointInLCRRect( x, y, lcrLayout.sweepSetupRows[2])) {
    lcrUIState = LCR_UI_SWEEP_MODE_SELECT;

    drawLCRSweepModeSelector();
    return;
  }

  // Open the selector appropriate for the current Sweep mode.
  // Linear mode selects a frequency step; Log mode selects points per decade.
  if (pointInLCRRect( x, y, lcrLayout.sweepSetupRows[3])) {
    if (lcrSweepSettings.mode == LCR_SWEEP_LINEAR) {
      lcrUIState = LCR_UI_SWEEP_STEP_SELECT;

      drawLCRSweepStepSelector();
    } else {
      lcrUIState = LCR_UI_SWEEP_DENSITY_SELECT;

      drawLCRSweepDensitySelector();
    }

    return;
  }

  // Open the feedback-range selector only when manual ranging is enabled.
  // Auto mode owns the feedback-range selection.
  if (pointInLCRRect(x, y, lcrLayout.sweepSetupRows[4])) {
    if (lcrSettings.autoRange)
      return;

    lcrRangeTarget = LCR_RANGE_SWEEP;
    lcrUIState = LCR_UI_REF_SELECT;

    drawLCRFeedbackSelector();
    return;
  }
}


// Handle the Sweep action shown in the Setup footer.
// Sweep execution begins only when the current configuration passes the
// same validation used by the acquisition engine.
void handleLCRSweepFooterTouch(uint16_t x, uint16_t y)
{
  if (!pointInLCRRect(
        x,
        y,
        lcrLayout.sweepButton)) {

    return;
  }

  startLCRSweep();
}


// Handle touch input while a Sweep is running.
// The only active Sweep control during acquisition is Cancel.
void handleLCRSweepRunningTouch(uint16_t x, uint16_t y)
{
  if (pointInLCRRect(
        x,
        y,
        lcrLayout.sweepCancelButton)) {

    cancelLCRSweep();
    return;
  }
}


// Handle touch input while Sweep Results are displayed.
// Setup returns to the existing Sweep configuration, while Sweep starts
// another acquisition immediately using the current settings.
void handleLCRSweepResultsTouch(uint16_t x, uint16_t y)
{
  // Open the plot selector when the Results control strip is touched.
  if (pointInLCRRect( x, y, lcrLayout.sweepPlotControl)) {
    lcrUIState = LCR_UI_SWEEP_PLOT_SELECT;
    drawLCRSweepPlotSelector();
    return;
  }

  // Select the Sweep result nearest the touched horizontal graph position.
  // Touching another location simply moves the existing inspection cursor.
  if (pointInLCRRect(x, y, lcrLayout.sweepPlot)) {
    if (lcrSweepPointCount == 0)
      return;

    lcrSweepCursorIndex = findNearestLCRSweepPoint(x);
    lcrSweepCursorActive = true;
    drawLCRSweepResults();
    return;
  }

  // Return to Sweep Setup without changing the current configuration.
  if (pointInLCRRect( x, y, lcrLayout.sweepResultsSetupButton)) {
    lcrSweepState = LCR_SWEEP_SETUP;
    lcrUIState = LCR_UI_NORMAL;
    drawLCRScreen();
    return;
  }

  // Run another Sweep using the current configuration.
  if (pointInLCRRect( x, y, lcrLayout.sweepResultsSweepButton)) {
    startLCRSweep();
    return;
  }
}


// Handle V-PGA characterization and runtime Open/Short/Load calibration.
//
// Capture also performs recapture. Re-characterizing the V-PGA invalidates
// all working O/S/L data because those captures depend on the PGA correction.
// Re-capturing one O/S/L standard invalidates only the calculated calibration.
void handleLCRCalibrationTouch(uint16_t x, uint16_t y)
{
  // Edit the known resistance of the user's LOAD standard.
  if (pointInLCRRect(x, y, getLCRCalibrationButton(0))) {
    openLCRCalibrationLoadEditor();
    return;
  }

  // Characterize or re-characterize the voltage PGA.
  if (pointInLCRRect(x, y, getLCRCalibrationButton(1))) {
    if (lcrPgaCharacterizationActive)
      return;

    lcrPgaCharacterizationValid = false;
    lcrRuntimeCalibrationValid = false;

    clearLCRCalibrationStandard(lcrCalibrationOpen);
    clearLCRCalibrationStandard(lcrCalibrationShort);
    clearLCRCalibrationStandard(lcrCalibrationLoad);

    drawLCRCalibration();

    runLCRPGACharacterizationTest();

    drawLCRCalibration();
    return;
  }

  // O/S/L depends on a completed voltage-PGA characterization.
  if (!lcrPgaCharacterizationValid)
    return;

  // OPEN Capture / Recapture
  if (pointInLCRRect(x, y, getLCRCalibrationButton(2))) {
    clearLCRCalibrationStandard(lcrCalibrationOpen);

    lcrCalibrationOpen.state = LCR_CAL_CAPTURE_CAPTURING;
    drawLCRCalibration();

    captureLCRCalibrationStandard(
      LCR_CAL_STANDARD_OPEN,
      lcrCalibrationOpen
    );

    drawLCRCalibration();
    return;
  }

  // SHORT Capture / Recapture
  if (pointInLCRRect(x, y, getLCRCalibrationButton(3))) {
    clearLCRCalibrationStandard(lcrCalibrationShort);

    lcrCalibrationShort.state = LCR_CAL_CAPTURE_CAPTURING;
    drawLCRCalibration();

    captureLCRCalibrationStandard(
      LCR_CAL_STANDARD_SHORT,
      lcrCalibrationShort
    );

    Debug.print("SHORT state after capture: ");
    Debug.println((int)lcrCalibrationShort.state);

    drawLCRCalibration();

    Debug.print("SHORT state after redraw: ");
    Debug.println((int)lcrCalibrationShort.state);
    return;
  }

  // LOAD Capture / Recapture
  if (pointInLCRRect(x, y, getLCRCalibrationButton(4))) {
    clearLCRCalibrationStandard(lcrCalibrationLoad);

    lcrCalibrationLoad.state = LCR_CAL_CAPTURE_CAPTURING;
    drawLCRCalibration();

    captureLCRCalibrationStandard(
      LCR_CAL_STANDARD_LOAD,
      lcrCalibrationLoad
    );

    drawLCRCalibration();
    return;
  }

  // Save calculates the working calibration and persists the complete
  // V-PGA and O/S/L calibration only after calculation succeeds.
  if (pointInLCRRect(x, y, getLCRCalibrationButton(5))) {
    if (lcrCalibrationOpen.state != LCR_CAL_CAPTURE_VALID ||
        lcrCalibrationShort.state != LCR_CAL_CAPTURE_VALID ||
        lcrCalibrationLoad.state != LCR_CAL_CAPTURE_VALID) {
      return;
    }

    if (calculateLCRCalibration()) {
      if (saveLCRCalibration()) {
#if LCR_CALIBRATION_DEBUG
        Debug.println("LCR Save: calibration saved");
#endif
      }
      else {
#if LCR_CALIBRATION_DEBUG
        Debug.println("LCR Save: EEPROM save FAILED");
#endif
      }

      drawLCRCalibration();
      lcrDisplayDirty = true;
    }

    return;
  }
}


// Handle direct controls on the Settings tab.
//
// Rref and voltage PGA have independent Auto/Manual ownership. Current PGA
// remains manually selected because no current-PGA autoranging exists yet.
void handleLCRSettingsTouch(uint16_t x, uint16_t y)
{
  //
  // Rref selection mode
  //

  if (pointInLCRRect(x, y, lcrLayout.rangeModeButtons[0])) {
    lcrSettings.autoRange = true;
    drawLCRSettings();
    publishLCRWebUIState();
    return;
  }

  if (pointInLCRRect(x, y, lcrLayout.rangeModeButtons[1])) {
    lcrSettings.autoRange = false;
    drawLCRSettings();
    publishLCRWebUIState();
    return;
  }

  //
  // Voltage-PGA selection mode
  //

  if (pointInLCRRect(x, y, lcrLayout.voltagePgaModeButtons[0])) {
    lcrSettings.autoVoltagePga = true;
    drawLCRSettings();
    publishLCRWebUIState();
    return;
  }

  if (pointInLCRRect(x, y, lcrLayout.voltagePgaModeButtons[1])) {
    lcrSettings.autoVoltagePga = false;
    drawLCRSettings();
    publishLCRWebUIState();
    return;
  }

  //
  // About / network information
  //

  if (pointInLCRRect(x, y, lcrLayout.settingsRows[3])) {
    lcrUIState = LCR_UI_ABOUT;
    drawLCRScreen();
    publishLCRWebUIState();
    return;
  }
}


// Handle touch input while the Settings About screen is displayed.
//
// About is informational, so its only control returns to the normal
// Settings screen.
void handleLCRAboutTouch(uint16_t x, uint16_t y)
{
  if (pointInLCRRect(x, y, lcrLayout.footer)) {
    lcrUIState = LCR_UI_NORMAL;
    drawLCRScreen();
    publishLCRWebUIState();
  }
}


// Handle touch input while the Sweep-mode selector is displayed.
// Selecting a mode updates the active Sweep configuration and returns to
// Sweep Setup; Cancel returns without modifying the current mode.
void handleLCRSweepModeSelectorTouch(uint16_t x, uint16_t y)
{
  // Linear
  if (pointInLCRRect( x, y, lcrLayout.sweepModePresets[0])) {

    lcrSweepSettings.mode = LCR_SWEEP_LINEAR;

    lcrUIState = LCR_UI_NORMAL;

    drawLCRScreen();
    return;
  }

  // Logarithmic
  if (pointInLCRRect( x, y, lcrLayout.sweepModePresets[1])) {

    lcrSweepSettings.mode = LCR_SWEEP_LOG;

    lcrUIState = LCR_UI_NORMAL;

    drawLCRScreen();
    return;
  }

  // Cancel
  if (pointInLCRRect( x, y, lcrLayout.selectorCancel)) {
    lcrUIState = LCR_UI_NORMAL;

    drawLCRScreen();
    return;
  }
}



// Handle touch input while the linear Sweep-step selector is displayed.
// Selecting a step updates Sweep configuration and returns to Setup;
// Cancel returns without changing the current step.
void handleLCRSweepStepSelectorTouch(uint16_t x, uint16_t y)
{
  for (uint8_t i = 0; i < SWEEP_STEP_PRESET_COUNT; i++) {
    if (pointInLCRRect( x, y, lcrLayout.sweepStepPresets[i])) {
      lcrSweepSettings.stepFrequency = sweepStepPresets[i].value;
      lcrUIState = LCR_UI_NORMAL;

      drawLCRScreen();
      return;
    }
  }

  if (pointInLCRRect( x, y, lcrLayout.selectorCancel)) {
    lcrUIState = LCR_UI_NORMAL;

    drawLCRScreen();
    return;
  }
}


// Handle touch input while the logarithmic Sweep-density selector is shown.
// Selecting a value updates points-per-decade and returns to Sweep Setup;
// Cancel returns without modifying the current density.
void handleLCRSweepDensitySelectorTouch(uint16_t x, uint16_t y)
{
  for (uint8_t i = 0; i < SWEEP_DENSITY_PRESET_COUNT; i++) {
    if (pointInLCRRect( x, y, lcrLayout.sweepDensityPresets[i])) {
      lcrSweepSettings.pointsPerDecade = sweepDensityPresets[i].value;
      lcrUIState = LCR_UI_NORMAL;

      drawLCRScreen();
      return;
    }
  }

  if (pointInLCRRect( x, y, lcrLayout.selectorCancel)) {
    lcrUIState = LCR_UI_NORMAL;

    drawLCRScreen();
    return;
  }
}


// Handle touch input while the Sweep Results plot selector is displayed.
// Selecting a quantity changes only the Results presentation; retained Sweep
// measurements remain unchanged and are immediately redrawn using that data.
void handleLCRSweepPlotSelectorTouch(uint16_t x, uint16_t y)
{
  for (uint8_t i = 0; i < SWEEP_PLOT_PRESET_COUNT; i++) {
    if (pointInLCRRect( x, y, lcrLayout.sweepPlotPresets[i])) {
      lcrSweepPlotType = sweepPlotPresets[i].type;
      lcrUIState = LCR_UI_NORMAL;

      drawLCRScreen();
      return;
    }
  }

  // Cancel returns to Results without changing the displayed quantity.
  if (pointInLCRRect( x, y, lcrLayout.selectorCancel)) {
    lcrUIState = LCR_UI_NORMAL;

    drawLCRScreen();
    return;
  }
}


//
// drawLCRScreen helpers
//


// text scaler for different sized fonts
uint8_t lcrTextScale(uint8_t baseSize)
{
  int16_t scaleX = display.width() / 320;
  int16_t scaleY = display.height() / 240;

  int16_t scale = min(scaleX, scaleY);

  if (scale < 1)
    scale = 1;

  return baseSize * scale;
}


// Draw text horizontally centered within an LCR layout region.
// The caller supplies the vertical position because different measurement
// fields may use different font sizes and vertical arrangements.
void drawLCRCenteredText(const LCRRect &rect, int16_t y,
                         const char *text, uint8_t textSize,
                         uint16_t color)
{
  display.setTextSize(textSize);
  display.setTextColor(color, BGCOLOR);

  int16_t textWidth = strlen(text) * 6 * textSize;
  int16_t textX = rect.x + (rect.w - textWidth) / 2;

  display.setCursor(textX, y);
  display.print(text);
}


//
// Draw Measurement screen routines
//


// Draw a measurement value and its unit as one horizontally centered group.
// The value may use a larger font than the unit while the combined pair
// remains visually centered within the supplied layout region.
void drawLCRCenteredMeasurement(const LCRRect &rect, int16_t y,
                                const char *value, const char *unit,
                                uint8_t valueSize, uint8_t unitSize,
                                uint16_t color)
{
  int16_t valueWidth = strlen(value) * 6 * valueSize;
  int16_t unitWidth = strlen(unit) * 6 * unitSize;

  // Add a small gap between the numeric value and engineering unit.
  int16_t gap = 4;

  int16_t totalWidth = valueWidth + gap + unitWidth;
  int16_t startX = rect.x + (rect.w - totalWidth) / 2;

  display.setTextColor(color, BGCOLOR);

  // Draw the numeric value.
  display.setTextSize(valueSize);
  display.setCursor(startX, y);
  display.print(value);

  // Align the smaller unit near the baseline of the numeric value.
  int16_t unitY = y + (8 * valueSize) - (8 * unitSize);

  display.setTextSize(unitSize);
  display.setCursor(startX + valueWidth + gap, unitY);
  display.print(unit);
}


// Draw a value and engineering unit as one centered group inside the
// reusable sprite. The numeric value and unit may use different text sizes
// while remaining visually centered as a single measurement.
void drawLCRSpriteMeasurement(int16_t width, int16_t height,
                              const char *value, const char *unit,
                              uint8_t valueSize, uint8_t unitSize,
                              uint16_t color)
{
  int16_t valueWidth = strlen(value) * 6 * valueSize;
  int16_t unitWidth = strlen(unit) * 6 * unitSize;
  int16_t gap = 4;

  int16_t totalWidth = valueWidth + gap + unitWidth;
  int16_t startX = (width - totalWidth) / 2;

  int16_t valueHeight = 8 * valueSize;
  int16_t unitHeight = 8 * unitSize;

  int16_t valueY = (height - valueHeight) / 2;
  int16_t unitY = valueY + valueHeight - unitHeight;

  lcrValueSprite.setTextColor(color, LCR_SPRITE_BLACK);

  lcrValueSprite.setTextSize(valueSize);
  lcrValueSprite.setCursor(startX, valueY);
  lcrValueSprite.print(value);

  lcrValueSprite.setTextSize(unitSize);
  lcrValueSprite.setCursor(
    startX + valueWidth + gap,
    unitY
  );
  lcrValueSprite.print(unit);
}


// Render the primary component value.
//
// The measured impedance phase is used to classify the DUT as predominantly
// resistive, capacitive, or inductive. The large primary field then displays
// the corresponding component value rather than always displaying |Z|.
void drawLCRPrimaryMeasurement(const MeasurementPoint &m)
{
  const LCRRect &r = lcrLayout.primary;

  // An over-limit measurement has no trustworthy component value.
  // Display OL prominently while leaving the normal formatting path
  // unchanged for valid measurements.
  if (m.status == LCR_MEASUREMENT_OL) {
    lcrValueSprite.fillSprite(LCR_SPRITE_BLACK);

    drawLCRSpriteMeasurement( r.w, r.h, "OL", "", 4, 2, LCR_SPRITE_WHITE);
    lcrValueSprite.pushSprite( r.x, r.y, 0, 0, r.w, r.h);

    return;
  }

  LCRFormattedValue formatted;

  if (m.phaseDeg < -LCR_COMPONENT_PHASE_THRESHOLD_DEG &&
      m.seriesCapacitance > 0.0f) {

    //
    // Predominantly capacitive DUT.
    //
    formatted = formatCapacitance(m.seriesCapacitance);
  }
  else if (m.phaseDeg > LCR_COMPONENT_PHASE_THRESHOLD_DEG &&
           m.seriesInductance > 0.0f) {

    //
    // Predominantly inductive DUT.
    //
    formatted = formatInductance(m.seriesInductance);
  }
  else {

    //
    // Predominantly resistive DUT.
    //
    formatted = formatImpedance(m.resistance);
  }

  lcrValueSprite.fillSprite(LCR_SPRITE_BLACK);

  drawLCRSpriteMeasurement(
    r.w,
    r.h,
    formatted.value,
    formatted.unit,
    4,
    2,
    LCR_SPRITE_WHITE
  );

  lcrValueSprite.pushSprite(
    r.x,
    r.y,
    0,
    0,
    r.w,
    r.h
  );
}


// Draw the series/parallel equivalent model and loss quantities.
void drawLCRSecondaryMeasurement(const MeasurementPoint &m)
{
  const LCRRect &r = lcrLayout.secondary;

  lcrValueSprite.fillSprite(LCR_SPRITE_BLACK);
  lcrValueSprite.setTextColor(LCR_SPRITE_WHITE, LCR_SPRITE_BLACK);
  lcrValueSprite.setTextSize(1);

  const int16_t leftLabelX = 8;
  const int16_t leftValueX = r.w * 18 / 100;
  const int16_t rightLabelX = r.w * 53 / 100;
  const int16_t rightValueX = r.w * 68 / 100;

  // Keep equivalent-model rows together regardless of region height.
  const int16_t rowSpacing = 10;
  const int16_t row1Y = 4;
  const int16_t row2Y = row1Y + rowSpacing;
  const int16_t row3Y = row2Y + rowSpacing;

  char value[24];

  // Derived values are not valid when the measurement is over limit.
  if (m.status == LCR_MEASUREMENT_OL) {
    const char *labels[] = {"Cs/Ls", "Rs", "Cp/Lp", "Rp", "Q", "D"};
    const int16_t labelX[] = {
      leftLabelX, rightLabelX, leftLabelX,
      rightLabelX, leftLabelX, rightLabelX
    };
    const int16_t valueX[] = {
      leftValueX, rightValueX, leftValueX,
      rightValueX, leftValueX, rightValueX
    };
    const int16_t rowY[] = {
      row1Y, row1Y, row2Y, row2Y, row3Y, row3Y
    };

    for (uint8_t i = 0; i < 6; i++) {
      lcrValueSprite.setCursor(labelX[i], rowY[i]);
      lcrValueSprite.print(labels[i]);
      lcrValueSprite.setCursor(valueX[i], rowY[i]);
      lcrValueSprite.print("--");
    }

    lcrValueSprite.pushSprite(r.x, r.y, 0, 0, r.w, r.h);
    return;
  }

  // Show the appropriate series and parallel reactive model for the DUT.
  if (m.reactance < 0.0f) {
    LCRFormattedValue series = formatCapacitance(m.seriesCapacitance);
    LCRFormattedValue parallel = formatCapacitance(m.parallelCapacitance);

    lcrValueSprite.setCursor(leftLabelX, row1Y);
    lcrValueSprite.print("Cs");
    snprintf(value, sizeof(value), "%s %s", series.value, series.unit);
    lcrValueSprite.setCursor(leftValueX, row1Y);
    lcrValueSprite.print(value);

    lcrValueSprite.setCursor(leftLabelX, row2Y);
    lcrValueSprite.print("Cp");
    snprintf(value, sizeof(value), "%s %s", parallel.value, parallel.unit);
    lcrValueSprite.setCursor(leftValueX, row2Y);
    lcrValueSprite.print(value);
  }
  else if (m.reactance > 0.0f) {
    LCRFormattedValue series = formatInductance(m.seriesInductance);
    LCRFormattedValue parallel = formatInductance(m.parallelInductance);

    lcrValueSprite.setCursor(leftLabelX, row1Y);
    lcrValueSprite.print("Ls");
    snprintf(value, sizeof(value), "%s %s", series.value, series.unit);
    lcrValueSprite.setCursor(leftValueX, row1Y);
    lcrValueSprite.print(value);

    lcrValueSprite.setCursor(leftLabelX, row2Y);
    lcrValueSprite.print("Lp");
    snprintf(value, sizeof(value), "%s %s", parallel.value, parallel.unit);
    lcrValueSprite.setCursor(leftValueX, row2Y);
    lcrValueSprite.print(value);
  }
  else {
    lcrValueSprite.setCursor(leftLabelX, row1Y);
    lcrValueSprite.print("Cs/Ls");
    lcrValueSprite.setCursor(leftValueX, row1Y);
    lcrValueSprite.print("--");

    lcrValueSprite.setCursor(leftLabelX, row2Y);
    lcrValueSprite.print("Cp/Lp");
    lcrValueSprite.setCursor(leftValueX, row2Y);
    lcrValueSprite.print("--");
  }

  // Rs is the series resistance and represents ESR for a capacitive DUT.
  lcrValueSprite.setCursor(rightLabelX, row1Y);
  lcrValueSprite.print("Rs");

  LCRFormattedValue rs = formatImpedance(m.seriesResistance);
  snprintf(value, sizeof(value), "%s %s", rs.value, rs.unit);

  lcrValueSprite.setCursor(rightValueX, row1Y);
  lcrValueSprite.print(value);

  // Rp is the equivalent parallel loss resistance.
  lcrValueSprite.setCursor(rightLabelX, row2Y);
  lcrValueSprite.print("Rp");

  LCRFormattedValue rp = formatImpedance(m.parallelResistance);
  snprintf(value, sizeof(value), "%s %s", rp.value, rp.unit);

  lcrValueSprite.setCursor(rightValueX, row2Y);
  lcrValueSprite.print(value);

  // Q and D describe the same loss relationship as reciprocal quantities.
  lcrValueSprite.setCursor(leftLabelX, row3Y);
  lcrValueSprite.print("Q");
  snprintf(value, sizeof(value), "%.3f", m.q);
  lcrValueSprite.setCursor(leftValueX, row3Y);
  lcrValueSprite.print(value);

  lcrValueSprite.setCursor(rightLabelX, row3Y);
  lcrValueSprite.print("D");
  snprintf(value, sizeof(value), "%.4f", m.dissipation);
  lcrValueSprite.setCursor(rightValueX, row3Y);
  lcrValueSprite.print(value);

  lcrValueSprite.pushSprite(r.x, r.y, 0, 0, r.w, r.h);
}


// Draw the fundamental complex-impedance values derived directly from Z.
void drawLCRImpedanceMeasurement(const MeasurementPoint &m)
{
  const LCRRect &r = lcrLayout.impedance;

  lcrValueSprite.fillSprite(LCR_SPRITE_BLACK);
  lcrValueSprite.setTextColor(LCR_SPRITE_WHITE, LCR_SPRITE_BLACK);
  lcrValueSprite.setTextSize(1);

  const int16_t leftLabelX = 8;
  const int16_t leftValueX = r.w * 18 / 100;
  const int16_t rightLabelX = r.w * 53 / 100;
  const int16_t rightValueX = r.w * 68 / 100;

  // Keep the two complex-impedance rows together within their region.
  const int16_t rowSpacing = 10;
  const int16_t row1Y = 2;
  const int16_t row2Y = row1Y + rowSpacing;

  char value[24];

  // Fundamental impedance values are unavailable for an over-limit reading.
  if (m.status == LCR_MEASUREMENT_OL) {
    const char *labels[] = {"|Z|", "Phase", "R", "X"};
    const int16_t labelX[] = {
      leftLabelX, rightLabelX, leftLabelX, rightLabelX
    };
    const int16_t valueX[] = {
      leftValueX, rightValueX, leftValueX, rightValueX
    };
    const int16_t rowY[] = {row1Y, row1Y, row2Y, row2Y};

    for (uint8_t i = 0; i < 4; i++) {
      lcrValueSprite.setCursor(labelX[i], rowY[i]);
      lcrValueSprite.print(labels[i]);
      lcrValueSprite.setCursor(valueX[i], rowY[i]);
      lcrValueSprite.print("--");
    }

    lcrValueSprite.pushSprite(r.x, r.y, 0, 0, r.w, r.h);
    return;
  }

  lcrValueSprite.setCursor(leftLabelX, row1Y);
  lcrValueSprite.print("|Z|");

  LCRFormattedValue impedance = formatImpedance(m.impedance);
  snprintf(value, sizeof(value), "%s %s", impedance.value, impedance.unit);
  lcrValueSprite.setCursor(leftValueX, row1Y);
  lcrValueSprite.print(value);

  lcrValueSprite.setCursor(rightLabelX, row1Y);
  lcrValueSprite.print("Phase");
  snprintf(value, sizeof(value), "%.2f deg", m.phaseDeg);
  lcrValueSprite.setCursor(rightValueX, row1Y);
  lcrValueSprite.print(value);

  lcrValueSprite.setCursor(leftLabelX, row2Y);
  lcrValueSprite.print("R");

  LCRFormattedValue resistance = formatImpedance(m.resistance);
  snprintf(value, sizeof(value), "%s %s", resistance.value, resistance.unit);
  lcrValueSprite.setCursor(leftValueX, row2Y);
  lcrValueSprite.print(value);

  // Preserve the sign of X so capacitive and inductive DUTs are distinguishable.
  lcrValueSprite.setCursor(rightLabelX, row2Y);
  lcrValueSprite.print("X");

  LCRFormattedValue reactance = formatImpedance(m.reactance);
  snprintf(value, sizeof(value), "%s %s", reactance.value, reactance.unit);
  lcrValueSprite.setCursor(rightValueX, row2Y);
  lcrValueSprite.print(value);

  lcrValueSprite.pushSprite(r.x, r.y, 0, 0, r.w, r.h);
}


// Update the measurement frequency, Rref, and active PGA gains shown beneath
// the measurement results.
void drawLCRMeasurementContext(const MeasurementPoint &m,
                               const MeasurementSettings &settings)
{
  const LCRRect &r = lcrLayout.context;

  int16_t leftValueX = r.x + r.w * 22 / 100;
  int16_t rightValueX = r.x + r.w * 72 / 100;

  // Match the row positions used by the static context labels.
  const int16_t rowSpacing = 10;
  int16_t row1Y = r.y + 2;
  int16_t row2Y = row1Y + rowSpacing;

  display.setTextSize(1);
  display.setTextColor(TXTCOLOR, BGCOLOR);

  // Format the measurement frequency using compact engineering units.
  LCRFormattedValue frequency = formatFrequency(m.frequency);

  display.setCursor(leftValueX, row1Y);
  display.print(frequency.value);
  display.print(" ");
  display.print(frequency.unit);

  // Rref is the active reference resistance used by the measurement path.
  LCRFormattedValue reference =
    formatImpedance(settings.feedbackResistance);

  display.setCursor(rightValueX, row1Y);
  display.print(reference.value);
  display.print(" ");
  display.print(reference.unit);

  // Show the actual voltage and current PGA gains currently selected.
  //
  // Clear each value field before redrawing it so a shorter gain string
  // does not leave characters from the previous value (for example,
  // "101x" changing to "5x").
  int16_t centerX = r.x + r.w / 2;
  int16_t bottomY = r.y + r.h;

  display.fillRect(
    leftValueX,
    row2Y,
    centerX - leftValueX,
    bottomY - row2Y,
    BGCOLOR
  );

  display.fillRect(
    rightValueX,
    row2Y,
    r.x + r.w - rightValueX,
    bottomY - row2Y,
    BGCOLOR
  );

  display.setCursor(leftValueX, row2Y);
  display.print(getLCRPGAGainLabel(settings.voltagePgaGain));

  display.setCursor(rightValueX, row2Y);
  display.print(getLCRPGAGainLabel(settings.currentPgaGain));
}


//
// Sweep screen draw routines
//


// Draw the Sweep Setup view using shared row geometry and the active sweep
// configuration. Row rectangles are also used for touch detection so the
// displayed controls and interactive areas remain synchronized.
void drawLCRSweepSetup()
{
  const LCRRect &r = lcrLayout.content;

  display.fillRect(
    r.x,
    r.y,
    r.w,
    r.h,
    BGCOLOR
  );

  display.setTextSize(1);
  display.setTextColor(TXTCOLOR, BGCOLOR);

  const int16_t leftX = r.x + r.w * 10 / 100;
  const int16_t valueX = r.x + r.w * 55 / 100;

  // Start frequency.
  const LCRRect &startRow = lcrLayout.sweepSetupRows[0];
  int16_t y = startRow.y + (startRow.h - 8) / 2;

  display.setCursor(leftX, y);
  display.print("Start");

  display.setCursor(valueX, y);
  printLCRFrequency( lcrSweepSettings.startFrequency);

  // Stop frequency.
  const LCRRect &stopRow = lcrLayout.sweepSetupRows[1];

  y = stopRow.y + (stopRow.h - 8) / 2;

  display.setCursor(leftX, y);
  display.print("Stop");

  display.setCursor(valueX, y);
  printLCRFrequency( lcrSweepSettings.stopFrequency);

  // Sweep mode.
  const LCRRect &modeRow = lcrLayout.sweepSetupRows[2];

  y = modeRow.y + (modeRow.h - 8) / 2;

  display.setCursor(leftX, y);
  display.print("Mode");

  display.setCursor(valueX, y);

  if (lcrSweepSettings.mode == LCR_SWEEP_LINEAR)
    display.print("Linear");
  else
    display.print("Log");

  // Linear step or logarithmic density.
  const LCRRect &stepRow = lcrLayout.sweepSetupRows[3];

  y = stepRow.y + (stepRow.h - 8) / 2;

  display.setCursor(leftX, y);

  if (lcrSweepSettings.mode == LCR_SWEEP_LINEAR)
    display.print("Step");
  else
    display.print("Points/Dec");

  display.setCursor(valueX, y);

  if (lcrSweepSettings.mode == LCR_SWEEP_LINEAR) {
    printLCRFrequency(
      lcrSweepSettings.stepFrequency
    );
  } else {
    display.print(
      lcrSweepSettings.pointsPerDecade
    );
  }

  // Feedback range.
  const LCRRect &rangeRow = lcrLayout.sweepSetupRows[4];

  y = rangeRow.y + (rangeRow.h - 8) / 2;

  display.setCursor(leftX, y);

  if (lcrSettings.autoRange)
    display.print("Rref (Auto)");
  else
    display.print("Rref (Manual)");

  display.setCursor(valueX, y);

  int8_t preset =
    getLCRFeedbackPresetIndex(lcrSettings.feedbackResistance);

  if (preset >= 0)
    display.print(feedbackPresets[preset].label);
  else
    display.print("--");

  // Derived measurement count.
  const LCRRect &countRow = lcrLayout.sweepSetupRows[5];

  y = countRow.y + (countRow.h - 8) / 2;

  display.setCursor(leftX, y);
  display.print("Measurements");

  display.setCursor(valueX, y);

  // Display the number of measurements derived from the active Sweep mode.
  if (lcrSweepSettings.mode == LCR_SWEEP_LINEAR) {
    display.print(
      calculateLinearSweepPointCount(lcrSweepSettings)
    );
  } else {
    display.print(
      calculateLogSweepPointCount(lcrSweepSettings)
    );
  }
}


// Draw a rectangular selector button with a centered text label.
// Selected controls use the highlight color, while disabled controls are
// visually muted and cannot be selected by their touch handlers.
void drawLCRSelectorButton(const LCRRect &rect,
                           const char *label,
                           bool selected,
                           bool enabled = true)
{
  uint16_t color;

  if (!enabled)
    color = TFT_DARKGREY;
  else if (selected)
    color = HIGHCOLOR;
  else
    color = TXTCOLOR;

  // Clear the complete button before redrawing it. Selector labels and states
  // can change dynamically, so this prevents pixels from a previous longer
  // label or highlighted state from remaining visible.
  display.fillRect(
    rect.x,
    rect.y,
    rect.w,
    rect.h,
    BGCOLOR
  );

  display.drawRect(rect.x, rect.y, rect.w, rect.h, color);

  display.drawRect( rect.x, rect.y, rect.w, rect.h, color);

  display.setTextSize(1);
  display.setTextColor(color, BGCOLOR);

  int16_t textWidth = strlen(label) * 6;
  int16_t textX = rect.x + (rect.w - textWidth) / 2;
  int16_t textY = rect.y + (rect.h - 8) / 2;

  display.setCursor(textX, textY);
  display.print(label);
}


// Draw the Sweep Results quantity selector.
// The currently displayed quantity is highlighted and all available plot
// choices are generated from the shared Sweep plot preset table.
void drawLCRSweepPlotSelector()
{
  const LCRRect &r = lcrLayout.selector;

  display.fillRect( r.x, r.y, r.w, r.h, BGCOLOR);

  display.setTextSize(1);
  display.setTextColor(TXTCOLOR, BGCOLOR);

  const char *title = "Select Plot";
  int16_t titleWidth = strlen(title) * 6;

  display.setCursor( r.x + (r.w - titleWidth) / 2, r.y + r.h * 7 / 100);

  display.print(title);

  for (uint8_t i = 0;
       i < SWEEP_PLOT_PRESET_COUNT;
       i++) {

    bool selected = lcrSweepPlotType == sweepPlotPresets[i].type;

    drawLCRSelectorButton(
      lcrLayout.sweepPlotPresets[i],
      sweepPlotPresets[i].label,
      selected
    );
  }

  drawLCRSelectorButton( lcrLayout.selectorCancel, "Cancel", false);
}



// Draw the Sweep-mode selector over the Sweep Setup screen.
// The currently active mode is highlighted so the existing configuration
// remains visible before the user makes a selection.
void drawLCRSweepModeSelector()
{
  const LCRRect &r = lcrLayout.selector;

  display.fillRect(
    r.x,
    r.y,
    r.w,
    r.h,
    BGCOLOR
  );

  display.setTextSize(1);
  display.setTextColor(TXTCOLOR, BGCOLOR);

  const char *title = "Select Sweep Mode";

  int16_t titleWidth = strlen(title) * 6;

  display.setCursor(
    r.x + (r.w - titleWidth) / 2,
    r.y + r.h * 7 / 100
  );

  display.print(title);

  drawLCRSelectorButton(
    lcrLayout.sweepModePresets[0],
    "Linear",
    lcrSweepSettings.mode == LCR_SWEEP_LINEAR
  );

  drawLCRSelectorButton(
    lcrLayout.sweepModePresets[1],
    "Log",
    lcrSweepSettings.mode == LCR_SWEEP_LOG
  );

  drawLCRSelectorButton(
    lcrLayout.selectorCancel,
    "Cancel",
    false
  );
}


// Draw the linear Sweep-step selector.
// The current step is highlighted and all button labels and values come
// directly from the Sweep-step preset table.
void drawLCRSweepStepSelector()
{
  const LCRRect &r = lcrLayout.selector;

  display.fillRect(
    r.x,
    r.y,
    r.w,
    r.h,
    BGCOLOR
  );

  display.setTextSize(1);
  display.setTextColor(TXTCOLOR, BGCOLOR);

  const char *title = "Select Sweep Step";

  int16_t titleWidth = strlen(title) * 6;

  display.setCursor(
    r.x + (r.w - titleWidth) / 2,
    r.y + r.h * 7 / 100
  );

  display.print(title);

  for (uint8_t i = 0;
       i < SWEEP_STEP_PRESET_COUNT;
       i++) {

    bool selected = lcrSweepSettings.stepFrequency == sweepStepPresets[i].value;

    drawLCRSelectorButton(
      lcrLayout.sweepStepPresets[i],
      sweepStepPresets[i].label,
      selected
    );
  }

  drawLCRSelectorButton( lcrLayout.selectorCancel, "Cancel", false);
}



// Draw the logarithmic Sweep-density selector.
// The selected points-per-decade value is highlighted and all available
// choices come directly from the Sweep-density preset table.
void drawLCRSweepDensitySelector()
{
  const LCRRect &r = lcrLayout.selector;

  display.fillRect( r.x, r.y, r.w, r.h, BGCOLOR);

  display.setTextSize(1);
  display.setTextColor(TXTCOLOR, BGCOLOR);

  const char *title = "Select Points/Decade";

  int16_t titleWidth = strlen(title) * 6;

  display.setCursor(
    r.x + (r.w - titleWidth) / 2,
    r.y + r.h * 7 / 100
  );

  display.print(title);

  for (uint8_t i = 0;
       i < SWEEP_DENSITY_PRESET_COUNT;
       i++) {

    bool selected =
      lcrSweepSettings.pointsPerDecade ==
      sweepDensityPresets[i].value;

    drawLCRSelectorButton(
      lcrLayout.sweepDensityPresets[i],
      sweepDensityPresets[i].label,
      selected
    );
  }

  drawLCRSelectorButton(
    lcrLayout.selectorCancel,
    "Cancel",
    false
  );
}


// Draw the interactive Sweep action footer used by Sweep Setup.
void drawLCRSweepFooter()
{
  const LCRRect &r = lcrLayout.footer;

  display.fillRect( r.x, r.y, r.w, r.h, BGCOLOR);
  display.drawFastHLine( r.x, r.y, r.w, GRIDCOLOR);

  const char *label = "Sweep";

  display.setTextSize(1);
  display.setTextColor(TXTCOLOR, BGCOLOR);

  int16_t textWidth = strlen(label) * 6;

  display.setCursor(
    r.x + (r.w - textWidth) / 2,
    r.y + (r.h - 8) / 2
  );

  display.print(label);
}


// Draw the Sweep Running interface.
// Dynamic Sweep content is rendered through the Sweep sprite, while the
// Cancel footer remains static for the duration of acquisition.
void drawLCRSweepRunning()
{
  const LCRRect &content = lcrLayout.content;
  const LCRRect &footer = lcrLayout.footer;

  display.fillRect( content.x, content.y, content.w, content.h, BGCOLOR);
  display.fillRect( footer.x, footer.y, footer.w, footer.h, BGCOLOR);
  display.drawFastHLine( footer.x, footer.y, footer.w, GRIDCOLOR);

  display.setTextSize(1);
  display.setTextColor(TXTCOLOR, BGCOLOR);

  const char *cancelLabel = "Cancel";

  int16_t cancelWidth = strlen(cancelLabel) * 6;

  display.setCursor(
    footer.x +
      (footer.w - cancelWidth) / 2,
    footer.y + (footer.h - 8) / 2
  );

  display.print(cancelLabel);

  updateLCRSweepRunningDisplay();
}



// Render all dynamic Sweep progress information into an off-screen sprite.
// The completed content region is transferred to the TFT in one operation,
// eliminating visible erase/redraw flicker during Sweep execution.
void updateLCRSweepRunningDisplay()
{
  if (lcrSweepExecution.totalPoints == 0)
    return;

  const LCRRect &content = lcrLayout.content;
  const LCRRect &progress = lcrLayout.sweepProgress;
  uint32_t completed = lcrSweepExecution.currentPoint;
  uint32_t total = lcrSweepExecution.totalPoints;

  lcrSweepSprite.fillSprite(LCR_SPRITE_BLACK);

  lcrSweepSprite.setTextSize(1);
  lcrSweepSprite.setTextColor(LCR_SPRITE_WHITE, LCR_SPRITE_BLACK);

  //
  // Title
  //

  const char *title = "Running Sweep";
  int16_t titleWidth = strlen(title) * 6;
  lcrSweepSprite.setCursor( (content.w - titleWidth) / 2, content.h * 8 / 100);
  lcrSweepSprite.print(title);

  //
  // Progress bar
  //

  int16_t progressX = progress.x - content.x;
  int16_t progressY = progress.y - content.y;
  lcrSweepSprite.drawRect(
    progressX,
    progressY,
    progress.w,
    progress.h,
    LCR_SPRITE_WHITE
  );

  int16_t innerW = progress.w - 2;

  int16_t fillW =
    static_cast<int16_t>(
      static_cast<uint64_t>(innerW) *
      completed / total
    );

  if (fillW > 0) {
    lcrSweepSprite.fillRect(
      progressX + 1,
      progressY + 1,
      fillW,
      progress.h - 2,
      LCR_SPRITE_CYAN
    );
  }

  //
  // Point count
  //

  char buffer[40];

  snprintf(
    buffer,
    sizeof(buffer),
    "%lu / %lu",
    static_cast<unsigned long>(completed),
    static_cast<unsigned long>(total)
  );

  int16_t textTop = progressY + progress.h + 12;
  int16_t width = strlen(buffer) * 6;

  lcrSweepSprite.setCursor( (content.w - width) / 2, textTop);
  lcrSweepSprite.print(buffer);

  //
  // Current frequency
  //

  LCRFormattedValue frequency =
    formatFrequency(
      lcrSweepExecution.currentFrequency
    );

  snprintf(
    buffer,
    sizeof(buffer),
    "Current: %s %s",
    frequency.value,
    frequency.unit
  );

  width = strlen(buffer) * 6;

  lcrSweepSprite.setCursor( (content.w - width) / 2, textTop + 20);
  lcrSweepSprite.print(buffer);

  //
  // Estimated remaining time
  //

  uint32_t elapsed = millis() - lcrSweepExecution.startTime;
  uint32_t remainingMs = 0;

  if (completed > 0 && completed < total) {
    uint32_t averagePointMs = elapsed / completed;
    remainingMs = averagePointMs * (total - completed);
  }

  if (completed == 0) {
    snprintf( buffer, sizeof(buffer), "Remaining: --");
  } else {
    snprintf(
      buffer,
      sizeof(buffer),
      "Remaining: %.1f s",
      remainingMs / 1000.0f
    );
  }

  width = strlen(buffer) * 6;

  lcrSweepSprite.setCursor( (content.w - width) / 2, textTop + 40);
  lcrSweepSprite.print(buffer);

  //
  // Push the completed Running display to the TFT.
  //

  lcrSweepSprite.pushSprite( content.x, content.y);
}


// Draw the Sweep Results screen after acquisition completes.
// Setup returns to Sweep configuration, while Sweep immediately repeats
// the acquisition using the current configuration.
void drawLCRSweepResults()
{
  const LCRRect &content = lcrLayout.content;
  const LCRRect &footer = lcrLayout.footer;

  display.fillRect(
    content.x,
    content.y,
    content.w,
    content.h,
    BGCOLOR
  );

  display.fillRect(
    footer.x,
    footer.y,
    footer.w,
    footer.h,
    BGCOLOR
  );

  display.setTextSize(1);
  display.setTextColor(TXTCOLOR, BGCOLOR);

  // Draw the interactive plot-selection control above the Results graph.
  drawLCRSweepPlotControl();

  // Draw the completed Sweep impedance-magnitude trace.
  drawLCRSweepPlot();

  // Footer separator.
  display.drawFastHLine(
    footer.x,
    footer.y,
    footer.w,
    GRIDCOLOR
  );

  // Separator between Setup and Sweep.
  display.drawFastVLine(
    lcrLayout.sweepResultsSweepButton.x,
    footer.y + 3,
    footer.h - 6,
    GRIDCOLOR
  );

  // Setup action.
  const char *setupLabel = "Setup";

  int16_t setupWidth = strlen(setupLabel) * 6;

  display.setCursor(
    lcrLayout.sweepResultsSetupButton.x +
      (lcrLayout.sweepResultsSetupButton.w - setupWidth) / 2,
    footer.y + (footer.h - 8) / 2
  );

  display.print(setupLabel);

  // Sweep action.
  const char *sweepLabel = "Sweep";

  int16_t sweepWidth = strlen(sweepLabel) * 6;

  display.setCursor(
    lcrLayout.sweepResultsSweepButton.x +
      (lcrLayout.sweepResultsSweepButton.w - sweepWidth) / 2,
    footer.y + (footer.h - 8) / 2
  );

  display.print(sweepLabel);
}


// Draw LCR analyzer configuration controls.
//
// Rref and voltage PGA each have independent Auto/Manual ownership. Current
// PGA is currently manual-only because no current-PGA autoranger exists.
void drawLCRSettings()
{
  const char *labels[] = {
    "Auto",
    "Manual"
  };

  display.setTextSize(1);
  display.setTextColor(TXTCOLOR, BGCOLOR);

  //
  // Rref selection mode
  //

  const LCRRect &rangeRow = lcrLayout.settingsRows[0];

  display.setCursor(
    rangeRow.x + 8,
    rangeRow.y + rangeRow.h / 2 - 4
  );

  display.print("RRef Select Mode");

  for (uint8_t i = 0; i < 2; i++) {
    const LCRRect &button = lcrLayout.rangeModeButtons[i];

    bool selected =
      (i == 0 && lcrSettings.autoRange) ||
      (i == 1 && !lcrSettings.autoRange);

    display.fillRect(
      button.x,
      button.y + 4,
      button.w,
      button.h - 8,
      BGCOLOR
    );

    uint16_t color = selected ? TFT_CYAN : TXTCOLOR;

    if (selected) {
      display.drawRect(
        button.x,
        button.y + 4,
        button.w,
        button.h - 8,
        TFT_CYAN
      );
    }

    display.setTextColor(color, BGCOLOR);

    int16_t textWidth = strlen(labels[i]) * 6;

    display.setCursor(
      button.x + (button.w - textWidth) / 2,
      button.y + button.h / 2 - 4
    );

    display.print(labels[i]);
  }

  //
  // Voltage-PGA selection mode
  //

  const LCRRect &voltageRow = lcrLayout.settingsRows[1];

  display.setTextColor(TXTCOLOR, BGCOLOR);

  display.setCursor(
    voltageRow.x + 8,
    voltageRow.y + voltageRow.h / 2 - 4
  );

  display.print("V-PGA Select Mode");

  for (uint8_t i = 0; i < 2; i++) {
    const LCRRect &button =
      lcrLayout.voltagePgaModeButtons[i];

    bool selected =
      (i == 0 && lcrSettings.autoVoltagePga) ||
      (i == 1 && !lcrSettings.autoVoltagePga);

    display.fillRect(
      button.x,
      button.y + 4,
      button.w,
      button.h - 8,
      BGCOLOR
    );

    uint16_t color = selected ? TFT_CYAN : TXTCOLOR;

    if (selected) {
      display.drawRect(
        button.x,
        button.y + 4,
        button.w,
        button.h - 8,
        TFT_CYAN
      );
    }

    display.setTextColor(color, BGCOLOR);

    int16_t textWidth = strlen(labels[i]) * 6;

    display.setCursor(
      button.x + (button.w - textWidth) / 2,
      button.y + button.h / 2 - 4
    );

    display.print(labels[i]);
  }

  //
  // Current-PGA selection mode
  //

  const LCRRect &currentRow = lcrLayout.settingsRows[2];

  display.setTextColor(TXTCOLOR, BGCOLOR);

  display.setCursor(
    currentRow.x + 8,
    currentRow.y + currentRow.h / 2 - 4
  );

  display.print("I-PGA Select Mode");

  const char *manualLabel = "Manual";
  int16_t manualWidth = strlen(manualLabel) * 6;

  display.setTextColor(TFT_CYAN, BGCOLOR);

  display.setCursor(
    currentRow.x + currentRow.w - manualWidth - 8,
    currentRow.y + currentRow.h / 2 - 4
  );

  display.print(manualLabel);

  //
  // About / network information
  //

  const LCRRect &aboutRow = lcrLayout.settingsRows[3];

  display.setTextColor(TXTCOLOR, BGCOLOR);

  display.setCursor(
    aboutRow.x + 8,
    aboutRow.y + aboutRow.h / 2 - 4
  );

  display.print("About");

  const char *viewLabel = "View";
  int16_t viewWidth = strlen(viewLabel) * 6;

  display.setCursor(
    aboutRow.x + aboutRow.w - viewWidth - 8,
    aboutRow.y + aboutRow.h / 2 - 4
  );

  display.print(viewLabel);

  display.setTextColor(TXTCOLOR, BGCOLOR);
}


// Draw the common LCR analyzer header.
// The header provides a Back control and identifies the active instrument.
// Its dimensions are derived entirely from the calculated screen layout.
void drawLCRHeader()
{
  const LCRRect &r = lcrLayout.header;

  display.fillRect(r.x, r.y, r.w, r.h, BGCOLOR);

  // Bottom separator.
  display.drawFastHLine( r.x, r.y + r.h - 1, r.w, GRIDCOLOR);

  display.setTextSize(1);
  display.setTextColor(TXTCOLOR, BGCOLOR);

  // Draw the Back label centered inside its actual touch region so the
  // visible control accurately represents the area that responds to touch.
  const LCRRect &back = lcrLayout.backButton;
  const char *backLabel = "< Back";

  int16_t backWidth = strlen(backLabel) * 6;
  int16_t backX = back.x + (back.w - backWidth) / 2;
  int16_t backY = back.y + (back.h - 8) / 2;

  display.setCursor(backX, backY);
  display.print(backLabel);

  // Instrument title.
  const char *title = "LCR ANALYZER";
  int16_t titleWidth = strlen(title) * 6;
  int16_t titleX = r.x + (r.w - titleWidth) / 2;
  int16_t titleY = r.y + (r.h - 8) / 2;

  display.setCursor(titleX, titleY);
  display.print(title);
}



// Draw the four top-level LCR analyzer tabs. The selected tab uses the same
// outlined treatment as selected Settings controls for a clear active state.
void drawLCRTabs()
{
  const LCRRect &r = lcrLayout.tabs;

  const char *tabLabels[] = {
    "Measure",
    "Sweep",
    "Cal",
    "Settings"
  };

  const int16_t tabCount = 4;

  display.fillRect(r.x, r.y, r.w, r.h, BGCOLOR);
  display.setTextSize(1);

  for (int16_t i = 0; i < tabCount; i++) {
    const LCRRect &button = lcrLayout.tabButtons[i];
    bool selected = (i == static_cast<int16_t>(lcrTab));

    // Match the selected-option treatment used by Settings Range Mode.
    uint16_t textColor = selected ? TFT_CYAN : TXTCOLOR;

    if (selected) {
      display.drawRect(
        button.x + 2,
        button.y + 3,
        button.w - 4,
        button.h - 6,
        TFT_CYAN
      );
    }

    display.setTextColor(textColor, BGCOLOR);

    int16_t textWidth = strlen(tabLabels[i]) * 6;
    int16_t textX = button.x + (button.w - textWidth) / 2;
    int16_t textY = button.y + (button.h - 8) / 2;

    display.setCursor(textX, textY);
    display.print(tabLabels[i]);

    if (i < tabCount - 1) {
      display.drawFastVLine(
        button.x + button.w - 1,
        button.y + 3,
        button.h - 6,
        GRIDCOLOR
      );
    }
  }

  display.drawFastHLine(r.x, r.y + r.h - 1, r.w, GRIDCOLOR);
  display.setTextColor(TXTCOLOR, BGCOLOR);
}


// Draw the static labels for measurement context and operating state.
// Measurement values themselves are not drawn here; they are refreshed
// separately by updateLCRDisplay().
void drawMeasureScreen()
{
  const LCRRect &context = lcrLayout.context;

  display.setTextSize(1);
  display.setTextColor(TXTCOLOR, BGCOLOR);

  int16_t leftX = context.x + context.w * 5 / 100;
  int16_t rightX = context.x + context.w * 55 / 100;

  // Keep operating-state rows together near the top of the context region.
  const int16_t rowSpacing = 10;
  int16_t row1Y = context.y + 2;
  int16_t row2Y = row1Y + rowSpacing;

  display.setCursor(leftX, row1Y);
  display.print("FREQ:");

  // Rref identifies the active reference-resistance measurement range.
  display.setCursor(rightX, row1Y);
  display.print("Rref:");

  display.setCursor(leftX, row2Y);
  display.print("V PGA:");

  display.setCursor(rightX, row2Y);
  display.print("I PGA:");
}


// Draw the Measure-tab soft keys using the same calculated rectangles
// used for touch detection. The third key reflects the current LIVE/HOLD
// measurement state.
void drawMeasureSoftKeys()
{
  const char *labels[] = {
    "Freq",
    lcrSettings.autoRange ? "Rref (Auto)" : "Rref",
    lcrMeasureState == LCR_MEASURE_LIVE ? "LIVE" : "HOLD",
    "More"
  };

  display.fillRect(
    lcrLayout.footer.x,
    lcrLayout.footer.y,
    lcrLayout.footer.w,
    lcrLayout.footer.h,
    BGCOLOR
  );

  display.drawFastHLine(
    lcrLayout.footer.x,
    lcrLayout.footer.y,
    lcrLayout.footer.w,
    GRIDCOLOR
  );

  display.setTextSize(1);

  for (int16_t i = 0; i < 4; i++) {
    const LCRRect &r = lcrLayout.measureSoftKeys[i];

    int16_t textWidth = strlen(labels[i]) * 6;
    int16_t textX = r.x + (r.w - textWidth) / 2;
    int16_t textY = r.y + (r.h - 8) / 2;

    if (strcmp(labels[i], "LIVE") == 0)
      display.setTextColor(TFT_GREEN, BGCOLOR);
    else if (strcmp(labels[i], "HOLD") == 0)
      display.setTextColor(TFT_RED, BGCOLOR);
    else
      display.setTextColor(TXTCOLOR, BGCOLOR);
    display.setCursor(textX, textY);
    display.print(labels[i]);

    if (i < 3) {
      display.drawFastVLine( r.x + r.w - 1, r.y + 3, r.h - 6, GRIDCOLOR);
    }
  }
}


// Return the frequency associated with the currently active selector target.
// This lets the shared selector highlight the correct value for Measure,
// Sweep Start, or Sweep Stop without duplicating selector code.
uint32_t getLCRSelectedFrequency()
{
  switch (lcrFrequencyTarget) {
    case LCR_FREQ_SWEEP_START:
      return lcrSweepSettings.startFrequency;

    case LCR_FREQ_SWEEP_STOP:
      return lcrSweepSettings.stopFrequency;

    case LCR_FREQ_MEASURE:
    default:
      return lcrSettings.frequency;
  }
}



// Determine whether a frequency preset is valid for the setting currently
// being edited. Sweep Start must remain below Stop, and Sweep Stop must
// remain above Start. Measure frequency has no Sweep-range restriction.
bool isLCRFrequencyPresetEnabled(uint32_t frequency)
{
  switch (lcrFrequencyTarget) {
    case LCR_FREQ_SWEEP_START:
      return frequency <
        lcrSweepSettings.stopFrequency;

    case LCR_FREQ_SWEEP_STOP:
      return frequency >
        lcrSweepSettings.startFrequency;

    case LCR_FREQ_MEASURE:
    default:
      return true;
  }
}


// Store a selected frequency in the setting currently being edited.
// Measure-frequency changes resume LIVE acquisition, while Sweep settings
// return to the Sweep Setup screen for further configuration.
void setLCRSelectedFrequency(uint32_t frequency)
{
  switch (lcrFrequencyTarget) {
    case LCR_FREQ_SWEEP_START:
      lcrSweepSettings.startFrequency = frequency;
      break;

    case LCR_FREQ_SWEEP_STOP:
      lcrSweepSettings.stopFrequency = frequency;
      break;

    case LCR_FREQ_MEASURE:
    default:
      lcrSettings.frequency = frequency;
      lcrMeasureState = LCR_MEASURE_LIVE;
      break;
  }
}

// Draw the frequency preset selector over the active screen.
// The current value for the setting being edited is highlighted.
void drawLCRFrequencySelector()
{
  const LCRRect &r = lcrLayout.selector;

  display.fillRect(
    r.x,
    r.y,
    r.w,
    r.h,
    BGCOLOR
  );

  display.setTextSize(1);
  display.setTextColor(TXTCOLOR, BGCOLOR);

  // Select a title that identifies which frequency setting is being edited.
  // The shared frequency selector is used by Measure, Sweep Start, and
  // Sweep Stop, so its title should provide the appropriate context.
  const char *title;

  switch (lcrFrequencyTarget) {
    case LCR_FREQ_SWEEP_START:
      title = "Select Sweep Start";
      break;

    case LCR_FREQ_SWEEP_STOP:
      title = "Select Sweep Stop";
      break;

    case LCR_FREQ_MEASURE:
    default:
      title = "Select Frequency";
      break;
  }

  int16_t titleWidth = strlen(title) * 6;

  display.setCursor(
    r.x + (r.w - titleWidth) / 2,
    r.y + r.h * 7 / 100
  );

  display.print(title);

  // Draw frequency presets using the validity rules for the setting currently
  // being edited. Invalid Sweep limits remain visible but are disabled.
  for (uint8_t i = 0; i < FREQUENCY_PRESET_COUNT; i++) {
    bool selected =
      getLCRSelectedFrequency() ==
      frequencyPresets[i].value;

    bool enabled =
      isLCRFrequencyPresetEnabled(
        frequencyPresets[i].value
      );

    drawLCRSelectorButton(
      lcrLayout.frequencyPresets[i],
      frequencyPresets[i].label,
      selected,
      enabled
    );
  }

  drawLCRSelectorButton(
    lcrLayout.selectorCancel,
    "Cancel",
    false
  );
}


// Draw the Measure More menu.
//
// Additional Measure controls that do not require permanent footer space
// are presented here. Current and voltage PGA gain controls are kept
// independent so both measurement paths can eventually be ranged
// independently.
void drawLCRMoreSelector()
{
  const LCRRect &r = lcrLayout.selector;

  display.fillRect(
    r.x,
    r.y,
    r.w,
    r.h,
    BGCOLOR
  );

  display.setTextSize(1);
  display.setTextColor(TXTCOLOR, BGCOLOR);

  const char *title = "More";
  int16_t titleWidth = strlen(title) * 6;

  display.setCursor(
    r.x + (r.w - titleWidth) / 2,
    r.y + r.h * 7 / 100
  );

  display.print(title);

  char currentLabel[24];
  char voltageLabel[24];

  // Show the active PGA gains directly in the More menu so their current
  // settings are visible without opening either gain selector.
  snprintf(
    currentLabel,
    sizeof(currentLabel),
    "I-Gain: %s",
    getLCRPGAGainLabel(lcrSettings.currentPgaGain)
  );

  snprintf(
    voltageLabel,
    sizeof(voltageLabel),
    "V-Gain: %s",
    getLCRPGAGainLabel(lcrSettings.voltagePgaGain)
  );

  // Each PGA control is independently enabled according to who currently
  // owns its gain selection. Current PGA remains manual-only for now.
  bool currentPgaEditable = true;
  bool voltagePgaEditable = !lcrSettings.autoVoltagePga;

  drawLCRSelectorButton(
    lcrLayout.morePresets[0],
    currentLabel,
    false,
    currentPgaEditable
  );

  // Automatic V-PGA owns the voltage gain when enabled. The current
  // automatic selection remains visible, but manual editing is disabled.
  drawLCRSelectorButton(
    lcrLayout.morePresets[1],
    voltageLabel,
    false,
    voltagePgaEditable
  );

  drawLCRSelectorButton(
    lcrLayout.morePresets[2],
    "Scope",
    false
  );

  drawLCRSelectorButton(
    lcrLayout.selectorCancel,
    "Exit",
    false
  );
}


// Draw the shared PGA gain selector.
//
// The same selector is used for both current and voltage measurement paths.
// lcrPGATarget identifies which PGA is being edited.
void drawLCRPGASelector()
{
  const LCRRect &r = lcrLayout.selector;

  display.fillRect(
    r.x,
    r.y,
    r.w,
    r.h,
    BGCOLOR
  );

  display.setTextSize(1);
  display.setTextColor(TXTCOLOR, BGCOLOR);

  const char *title =
    lcrPGATarget == LCR_PGA_TARGET_CURRENT
      ? "Current PGA Gain"
      : "Voltage PGA Gain";

  int16_t titleWidth = strlen(title) * 6;

  display.setCursor(
    r.x + (r.w - titleWidth) / 2,
    r.y + r.h * 7 / 100
  );

  display.print(title);

  const char *labels[] = {
    "1x",
    "5x",
    "25x",
    "101x"
  };

  LCRPGAGain selectedGain =
    lcrPGATarget == LCR_PGA_TARGET_CURRENT
      ? lcrSettings.currentPgaGain
      : lcrSettings.voltagePgaGain;

  for (uint8_t i = 0; i < 4; i++) {
    bool selected =
      selectedGain == static_cast<LCRPGAGain>(i);

    drawLCRSelectorButton(
      lcrLayout.pgaPresets[i],
      labels[i],
      selected
    );
  }

  drawLCRSelectorButton(
    lcrLayout.selectorCancel,
    "Cancel",
    false
  );
}


// Draw the reference-resistor preset selector over the Measure screen.
// The currently selected reference is highlighted, while the shared
// selector geometry keeps drawing and touch targets synchronized.
void drawLCRFeedbackSelector()
{
  const LCRRect &r = lcrLayout.selector;

  // Clear the Measure content and footer occupied by the selector.
  display.fillRect(
    r.x,
    r.y,
    r.w,
    r.h,
    BGCOLOR
  );

  display.setTextSize(1);
  display.setTextColor(TXTCOLOR, BGCOLOR);

  // Draw selector title.
  const char *title = "Select Range";
  int16_t titleWidth = strlen(title) * 6;

  display.setCursor(
    r.x + (r.w - titleWidth) / 2,
    r.y + r.h * 7 / 100
  );

  display.print(title);

  // Draw each reference preset directly from the shared preset table.
  for (uint8_t i = 0; i < FEEDBACK_PRESET_COUNT; i++) {
    bool selected =
      lcrSettings.feedbackResistance ==
      feedbackPresets[i].effectiveResistance;

    drawLCRSelectorButton(
      lcrLayout.feedbackPresets[i],
      feedbackPresets[i].label,
      selected
    );
  }

  // Draw the common selector Cancel button.
  drawLCRSelectorButton(
    lcrLayout.selectorCancel,
    "Cancel",
    false
  );
}


// Close the PGA selector and return to the Measure More menu.
void returnToLCRMoreSelector()
{
  lcrUIState = LCR_UI_MORE_SELECT;

  publishLCRWebUIState();
  drawLCRMoreSelector();
}


// Close the shared feedback-range selector and restore the screen that
// originally opened it.
void returnFromLCRFeedbackSelector()
{
  if (lcrRangeTarget == LCR_RANGE_MEASURE) {
    returnToLCRMeasureScreen();
    return;
  }

  lcrUIState = LCR_UI_NORMAL;
  drawLCRScreen();
}


// Close the active Measure selector and restore the Measure screen.
// When HOLD is active, the preserved measurement is immediately redrawn;
// LIVE instead marks the display dirty for the next acquisition cycle.
void returnToLCRMeasureScreen()
{
  lcrUIState = LCR_UI_NORMAL;

  // Publish the navigation change immediately so the browser returns
  // from any Measure selector at the same time as the physical TFT.
  publishLCRWebUIState();

  drawLCRScreen();

  if (lcrMeasureState == LCR_MEASURE_HOLD) {
    updateLCRDisplay(
      lcrMeasurement,
      lcrSettings
    );

    lcrDisplayDirty = false;
  } else {
    lcrDisplayDirty = true;
  }
}


// Draw the state of one calibration-standard capture.
//
// EMPTY displays "---". During a multi-frequency acquisition the number of
// completed anchors is shown so the user can see definite forward progress.
// A completed standard is displayed prominently in green.
void drawLCRCalibrationCaptureState(
  int16_t x,
  int16_t y,
  const LCRCalibrationStandardCapture &capture)
{
  display.setTextSize(1);

  switch (capture.state) {
    case LCR_CAL_CAPTURE_CAPTURING:
      display.setTextColor(HIGHCOLOR, BGCOLOR);

      display.setCursor(x, y);
      display.print(capture.completedPoints);
      display.print("/");
      display.print(LCR_FREQUENCY_CALIBRATION_COUNT);
      break;

    case LCR_CAL_CAPTURE_VALID:
      display.setTextColor(TFT_GREEN, BGCOLOR);
      display.setTextSize(2);

      display.setCursor(x, y - 3);
      display.print("OK");
      break;

    case LCR_CAL_CAPTURE_ERROR:
      display.setTextColor(TFT_RED, BGCOLOR);

      display.setCursor(x, y);
      display.print("Error");
      break;

    default:
      display.setTextColor(TXTCOLOR, BGCOLOR);

      display.setCursor(x, y);
      display.print("---");
      break;
  }

  // Restore normal Calibration-screen text settings for subsequent fields.
  display.setTextSize(1);
  display.setTextColor(TXTCOLOR, BGCOLOR);
}


// Draw the complete runtime calibration workflow.
//
// V-PGA characterization is performed first so O/S/L acquisition can select
// and normalize the best usable voltage-PGA gain at every frequency anchor.
void drawLCRCalibration()
{
  const LCRRect &content = lcrLayout.content;
  constexpr int16_t CAL_Y_OFFSET = 4;

  display.fillRect(
    content.x,
    content.y,
    content.w,
    content.h,
    BGCOLOR
  );

  display.setTextSize(1);
  display.setTextColor(TXTCOLOR, BGCOLOR);

  //
  // Voltage-PGA characterization
  //

  display.setCursor(
    content.x + 8,
    content.y + CAL_Y_OFFSET + 11
  );
  display.print("V-PGA Characterize");

  display.setCursor(
    content.x + 142,
    content.y + CAL_Y_OFFSET + 11
  );

  if (lcrPgaCharacterizationActive) {
    display.setTextColor(HIGHCOLOR, BGCOLOR);
    display.print(lcrPgaCharacterizationProgress);
    display.print("/");
    display.print(LCR_FREQUENCY_CALIBRATION_COUNT);
  }
  else if (lcrPgaCharacterizationValid) {
    display.setTextColor(TFT_GREEN, BGCOLOR);
    display.print("Ready");
  }
  else {
    display.setTextColor(TXTCOLOR, BGCOLOR);
    display.print("---");
  }

  drawLCRSelectorButton(
    getLCRCalibrationButton(1),
    lcrPgaCharacterizationActive ? "Cancel" : "Capture",
    false
  );

  //
  // Calibration-standard captures
  //

  display.setTextColor(TXTCOLOR, BGCOLOR);
  display.setCursor(
    content.x + 8,
    content.y + CAL_Y_OFFSET + 47
  );
  display.print("Calibration Standards");

  //
  // OPEN
  //

  display.setCursor(
    content.x + 8,
    content.y + CAL_Y_OFFSET + 68
  );
  display.print("OPEN");

  drawLCRCalibrationCaptureState(
    content.x + 145,
    content.y + CAL_Y_OFFSET + 68,
    lcrCalibrationOpen
  );

  drawLCRSelectorButton(
    getLCRCalibrationButton(2),
    lcrCalibrationOpen.state == LCR_CAL_CAPTURE_CAPTURING ?
      "Cancel" : "Capture",
    false,
    lcrPgaCharacterizationValid
  );

  //
  // SHORT
  //

  display.setCursor(
    content.x + 8,
    content.y + CAL_Y_OFFSET + 106
  );
  display.print("SHORT");

  drawLCRCalibrationCaptureState(
    content.x + 145,
    content.y + CAL_Y_OFFSET + 106,
    lcrCalibrationShort
  );

  drawLCRSelectorButton(
    getLCRCalibrationButton(3),
    lcrCalibrationShort.state == LCR_CAL_CAPTURE_CAPTURING ?
      "Cancel" : "Capture",
    false,
    lcrPgaCharacterizationValid
  );

  //
  // LOAD
  //

  display.setCursor(
    content.x + 8,
    content.y + CAL_Y_OFFSET + 144
  );
  display.print("LOAD");

  //
  // The known LOAD resistance is displayed directly on the LOAD standard
  // row. Touching the value opens the existing LOAD-value editor.
  //

  LCRFormattedValue formatted;

  if (lcrCalibrationLoadResistance >= 1000000.0f) {
    formatted = formatEngineeringValue(
      lcrCalibrationLoadResistance,
      1.0e-6f,
      "MOhm",
      3
    );
  }
  else if (lcrCalibrationLoadResistance >= 1000.0f) {
    formatted = formatEngineeringValue(
      lcrCalibrationLoadResistance,
      1.0e-3f,
      "kOhm",
      3
    );
  }
  else {
    formatted = formatEngineeringValue(
      lcrCalibrationLoadResistance,
      1.0f,
      "Ohm",
      2
    );
  }

  display.setTextColor(HIGHCOLOR, BGCOLOR);
  display.setCursor(
    content.x + 48,
    content.y + CAL_Y_OFFSET + 144
  );
  display.print(formatted.value);
  display.print(" ");
  display.print(formatted.unit);

  drawLCRCalibrationCaptureState(
    content.x + 145,
    content.y + CAL_Y_OFFSET + 144,
    lcrCalibrationLoad
  );

  drawLCRSelectorButton(
    getLCRCalibrationButton(4),
    lcrCalibrationLoad.state == LCR_CAL_CAPTURE_CAPTURING ?
      "Cancel" : "Capture",
    false,
    lcrPgaCharacterizationValid
  );

  //
  // Save
  //

  bool ready =
    lcrPgaCharacterizationValid &&
    lcrCalibrationOpen.state == LCR_CAL_CAPTURE_VALID &&
    lcrCalibrationShort.state == LCR_CAL_CAPTURE_VALID &&
    lcrCalibrationLoad.state == LCR_CAL_CAPTURE_VALID;

  drawLCRSelectorButton(
    getLCRCalibrationButton(5),
    lcrRuntimeCalibrationValid ? "Saved" : "Save",
    lcrRuntimeCalibrationValid,
    ready
  );
}


// Draw project, team, and network information.
//
// The IP address is added separately once Core 1 publishes the active
// network address to the LCR UI state.
void drawLCRAbout()
{
  const LCRRect &content = lcrLayout.content;
  const LCRRect &footer = lcrLayout.footer;

  char ipAddress[16];

  for (uint8_t i = 0; i < sizeof(ipAddress); i++) {
    ipAddress[i] = lcrNetworkIPAddress[i];

    if (ipAddress[i] == '\0')
      break;
  }

  ipAddress[sizeof(ipAddress) - 1] = '\0';

  display.fillRect(
    content.x,
    content.y,
    content.w,
    content.h,
    BGCOLOR
  );

  display.fillRect(
    footer.x,
    footer.y,
    footer.w,
    footer.h,
    BGCOLOR
  );

  display.setTextSize(1);
  display.setTextColor(TXTCOLOR, BGCOLOR);

  //
  // Project title
  //

  const char *title = "PicoLCR";
  int16_t titleWidth = strlen(title) * 6;

  display.setCursor(
    content.x + (content.w - titleWidth) / 2,
    content.y + 8
  );

  display.print(title);

  //
  // Team
  //

  display.setTextColor(TFT_CYAN, BGCOLOR);
  display.setCursor(content.x + 8, content.y + 28);
  display.print("ASU Capstone Team");

  display.setTextColor(TXTCOLOR, BGCOLOR);

  display.setCursor(content.x + 8, content.y + 45);
  display.print("Pennelope Suazo");

  display.setCursor(content.x + 168, content.y + 45);
  display.print("Alexander Martin");

  display.setCursor(content.x + 8, content.y + 61);
  display.print("David Rock");

  display.setCursor(content.x + 168, content.y + 61);
  display.print("Traver Johnson");

  display.setCursor(content.x + 8, content.y + 77);
  display.print("Chris Wadsworth");

  //
  // Team mentor
  //

  display.setTextColor(TFT_CYAN, BGCOLOR);
  display.setCursor(content.x + 8, content.y + 101);
  display.print("Team Mentor");

  display.setTextColor(TXTCOLOR, BGCOLOR);
  display.setCursor(content.x + 8, content.y + 117);
  display.print("John Clayton");

  //
  // Network
  //

  display.setTextColor(TFT_CYAN, BGCOLOR);
  display.setCursor(content.x + 8, content.y + 145);
  display.print("IP:");

  display.setTextColor(TXTCOLOR, BGCOLOR);
  display.setCursor(content.x + 32, content.y + 145);

  if (ipAddress[0] != '\0')
    display.print(ipAddress);
  else
    display.print("Not connected");

  //
  // License
  //

  display.setCursor(content.x + 8, content.y + 160);
  display.print("GPLv3");

  //
  // Back
  //

  const char *backLabel = "Back";
  int16_t backWidth = strlen(backLabel) * 6;

  display.setTextColor(TFT_CYAN, BGCOLOR);

  display.setCursor(
    footer.x + (footer.w - backWidth) / 2,
    footer.y + (footer.h - 8) / 2
  );

  display.print(backLabel);
}

// Draw the complete static LCR analyzer interface.
// Common navigation is drawn first, followed by content belonging to the
// currently selected top-level analyzer tab.
void drawLCRScreen()
{
  display.fillScreen(BGCOLOR);

  drawLCRTabs();

  switch (lcrTab) {
    case LCR_TAB_MEASURE:
      drawMeasureScreen();
      drawMeasureSoftKeys();
      break;

    case LCR_TAB_SWEEP:
      switch (lcrSweepState) {
        case LCR_SWEEP_SETUP:
          drawLCRSweepSetup();
          drawLCRSweepFooter();
          break;

        case LCR_SWEEP_RUNNING:
          drawLCRSweepRunning();
          break;

        case LCR_SWEEP_RESULTS:
          drawLCRSweepResults();
          break;
      }
      break;

    case LCR_TAB_CALIBRATION:
      // NumberPad temporarily owns the complete display while the LOAD standard
      // is being edited. Otherwise draw the normal Calibration screen.
      if (lcrCalibrationEditingLoad &&
          numberPadIsActive()) {
        drawNumberPad();
      } else {
        drawLCRCalibration();
      }
      break;

    case LCR_TAB_SETTINGS:
      if (lcrUIState == LCR_UI_ABOUT)
        drawLCRAbout();
      else
        drawLCRSettings();
      break;
  }
}



// Update all dynamic fields on the Measure tab.
// Static labels and navigation remain untouched so continuous measurement
// updates do not require redrawing the complete interface.
void updateLCRDisplay(const MeasurementPoint &m,
                      const MeasurementSettings &settings)
{
  drawLCRPrimaryMeasurement(m);
  drawLCRSecondaryMeasurement(m);
  drawLCRImpedanceMeasurement(m);
  drawLCRMeasurementContext(m, settings);
}



