# Source Reference

This reference maps the RC3 project files to their primary responsibilities. It is intentionally a subsystem map rather than a line-by-line API dump.

## PicoLCR-specific files

### `LCR.h`

Public LCR types, shared cross-core structures, UI state, layout structures, calibration payload definitions, and function declarations.

Important types include:

- `MeasurementPoint`, `MeasurementSettings`
- `SweepPoint`, `SweepSettings`, `SweepExecution`
- `LCRWebMeasurement`, `LCRWebUIState`, `LCRWebSweepProgress`, `LCRWebSweepResult`
- `LCRTab`, `LCRMeasureState`, `LCRSweepState`, `LCRUIState`
- `LCRLayout`, `LCRRect`
- `LCRCapturePlan`, `LCRPhasor`
- calibration capture/coefficient/persistence structures

### `LCR.ino`

Main LCR implementation. Major groups:

**Web publication**
- `publishLCRWebMeasurement()`
- `publishLCRWebUIState()`
- `publishLCRWebSweepProgress()`
- `publishLCRWebSweepResult()`

**Sweep**
- `startLCRSweep()`
- `updateLCRSweep()`
- `finishLCRSweep()`
- `cancelLCRSweep()`
- `drawLCRSweepPlot()` and related plot helpers

**Measurement/calibration**
- `hardwareMeasurement()`
- `measureImpedance()`
- `calculateLCREquivalentModel()`
- `getLCRCalibration()`
- `applyLCRCalibration()`
- `calculateLCRCalibration()`
- `captureLCRCalibrationStandard()`
- `runLCRPGACharacterizationTest()`

**Acquisition/DSP**
- `calculateLCRCapturePlan()`
- `captureLCRRawTest()`
- `calculateLCRGoertzel()`
- `calculateLCRCaptureStats()`
- `measureLCRHardwareImpedance()`

**Hardware controls**
- `setLCRGeneratorFrequency()`
- `selectLCRVoltagePGAGain()`
- `selectLCRCurrentPGAGain()`
- `selectLCRFeedbackPreset()`

**Instrument lifecycle/UI**
- `enterLCRMode()` / `exitLCRMode()`
- `updateLCR()`
- `handleLCRInputTouch()`
- layout calculators
- tab/selector/calibration/settings/About drawing and touch handlers

### `NumberPad.h` / `NumberPad.ino`

Reusable numeric-entry widget with validation, display formatting, touch handling, and browser-display-state export.

### `AD9833_Driver.h`

Small AD9833 SPI driver used by the LCR excitation path. Its provenance/licensing was still being investigated during the documentation pass; preserve the file's existing status until the original source is confirmed.

## Main/inherited instrument files

### `GOscillo_ft6206.ino`

Primary sketch and inherited Scope instrument. RC3 additions include:

- 192 MHz LCR system-clock setup;
- FT6206 initialization;
- early LCR sprite reservation;
- LCR generator initialization;
- instrument-mode dispatch;
- delayed EEPROM save before LCR early-return;
- ADC ownership restoration on LCR exit;
- mirrored USB/UART debug output.

### `WebTask.ino`

Core 1 HTTP/WebSocket application and complete browser UI. Contains inherited Scope form handlers plus LCR canvas rendering, state snapshot reads, JSON publication, `/webui.js`, and capture-window isolation.

### `gui_ft6206.ino`

Inherited Scope touchscreen/menu UI, extended with LCR instrument selection and current touchscreen-oriented navigation.

### `adc_dma.ino`

Scope ADC/DMA acquisition support. Existing file comments credit Raspberry Pi Pico examples and Alex Wulff; preserve upstream attribution.

### `DDS_PWM.ino`, `pwm.ino`, `freqduty.ino`, `mag.ino`, `table.ino`

Inherited Scope signal-generator, PWM, frequency/duty analysis, magnification/interpolation, and waveform-table functionality. Preserve their existing upstream attribution notices where present.

## Repository metadata

### `README.md`

Project overview and licensing/attribution section.

### `LICENSE`

GNU General Public License version 3.

### `NOTICE`

PicoLCR derivative-work and upstream-attribution notice.

## Generated major-function index

The following index is generated from RC3 top-level function definitions and is useful for source navigation.

### `LCR.ino`

```text
line 553  void openLCRCalibrationLoadEditor()
line 575  void publishLCRWebMeasurement(const MeasurementPoint &measurement,
line 614  void publishLCRWebUIState()
line 764  void publishLCRWebSweepProgress()
line 777  void publishLCRWebSweepResult(uint16_t index)
line 811  void updateLCRWebSweepResults()
line 977  float getLCRSweepPlotValue(const SweepPoint &point)
line 1177  void formatLCRSweepAxisNumber(char *buffer,
line 1210  void formatLCRSweepCursorValue(char *buffer, size_t bufferSize,
line 1227  int16_t calculateLCRSweepPlotX(uint32_t frequency)
line 1267  uint16_t findNearestLCRSweepPoint(int16_t touchX)
line 1291  int16_t calculateLCRSweepPlotY(float value, const SweepPlotRange &range)
line 1327  LCRRect getLCRCalibrationButton(uint8_t index)
line 1393  void drawLCRSweepPlotControl()
line 1465  void drawLCRSweepPlotLabels(const SweepPlotRange &range)
line 1709  void drawLCRSweepLogGrid()
line 1795  void drawLCRSweepPlot()
line 1949  bool acquireLCRSweepPoint(uint32_t frequency)
line 1972  bool startLCRSweep()
line 2023  LCRSweepPlotType getLCRPrimarySweepPlotType()
line 2063  void finishLCRSweep()
line 2088  void cancelLCRSweep()
line 2109  void updateLCRSweep()
line 2192  void calculateLCREquivalentModel(MeasurementPoint &measurement)
line 2289  MeasurementPoint simulatedMeasurement(const MeasurementSettings &settings);
line 2290  MeasurementPoint hardwareMeasurement(const MeasurementSettings &settings);
line 2296  MeasurementPoint simulatedMeasurement(const MeasurementSettings &settings)
line 2367  uint32_t checksumLCRCalibration(
line 2386  bool hasValidLCRCalibration()
line 2416  bool loadLCRCalibration()
line 2478  bool saveLCRCalibration()
line 2548  LCRCalibrationCoefficients getLCRFrequencyCalibration(uint32_t frequency)
line 2638  bool getLCRVoltagePGAPairCorrection(
line 2700  bool getLCRVoltagePGACorrection(
line 2760  LCRCalibrationCoefficients getLCRCalibration(
line 2790  LCRPhasor applyLCRCalibration(
line 2821  bool solveLCRCalibrationAnchor(
line 2895  bool calculateLCRCalibration()
line 3023  void clearLCRCalibrationStandard(
line 3047  void clearLCRVoltagePGACorrections()
line 3080  LCRRect getLCRCalibrationCaptureButton(
line 3106  bool checkLCRCalibrationCancel(
line 3138  bool checkLCRCalibrationButtonCancel(
line 3168  LCRCaptureUsability classifyLCRCapture(
line 3202  bool areLCRCalibrationCapturesTooSimilar(
line 3262  bool validateLCRCalibrationStandardSeparation(
line 3323  bool captureLCRCalibrationStandard(
line 3731  MeasurementPoint hardwareMeasurement(const MeasurementSettings &settings)
line 4030  MeasurementPoint measureImpedance(const MeasurementSettings &settings)
line 4048  void enterLCRMode()
line 4128  void exitLCRMode()
line 4161  void handleLCRInputTouch(uint16_t x, uint16_t y)
line 4342  void processLCRWebTouch()
line 4373  void processLCRWebModeRequest()
line 4395  void updateLCR()
line 4510  void clearValueField(int x, int y, int width = 120)
line 4519  void initializeLCRGenerator()
line 4546  void configureLCRAdcClock()
line 4583  void initializeLCRCapture()
line 4618  LCRCapturePlan calculateLCRCapturePlan(uint32_t frequency)
line 4748  void printLCRCaptureFailureState(uint32_t frequency,
line 4886  void beginLCRCaptureWindow()
line 4893  void endLCRCaptureWindow()
line 4901  bool captureLCRRawTest(uint32_t frequency, LCRCapturePlan &plan)
line 5117  void printLCRCaptureRate(const LCRCapturePlan &plan)
line 5138  float magnitudeLCRPhasor(const LCRPhasor &p)
line 5145  LCRPhasor rotateLCRPhasor(const LCRPhasor &p, float theta)
line 5158  LCRPhasor subtractLCRPhasor(const LCRPhasor &a, const LCRPhasor &b)
line 5173  LCRPhasor multiplyLCRPhasor(const LCRPhasor &a, const LCRPhasor &b)
line 5188  LCRPhasor divideLCRPhasor(const LCRPhasor &a, const LCRPhasor &b)
line 5203  LCRPhasor scaleLCRPhasor(const LCRPhasor &p, float scale)
line 5210  LCRPhasor scaleLCRCalibrationPhasor(
line 5223  float phaseLCRPhasor(const LCRPhasor &p)
line 5230  float normalizeLCRPhase(float phase)
line 5243  float meanLCRCaptureChannel(uint16_t sampleCount, uint8_t offset)
line 5256  LCRPhasor calculateLCRGoertzel(uint16_t sampleCount, uint8_t offset,
line 5304  float lcrPhasorAmplitude(const LCRPhasor &p, uint16_t sampleCount)
line 5315  LCRCaptureStats calculateLCRCaptureStats(uint8_t offset,
line 5345  void printLCRRawTest(const LCRCapturePlan &plan)
line 5428  void printLCRGoertzelTest(const LCRCapturePlan &plan)
line 5509  void runLCRChannelMatchTest()
line 5543  void runLCRPGACharacterizationTest()
line 5973  void printLCRChannelMatchTest(uint32_t frequency)
line 6044  bool measureLCRHardwareImpedance( uint32_t frequency,
line 6315  void setLCRGeneratorFrequency(uint32_t frequency)
line 6336  void setLCRPGAGain(uint8_t pinA,
line 6372  void selectLCRVoltagePGAGain(LCRPGAGain gain)
line 6390  void selectLCRCurrentPGAGain(LCRPGAGain gain)
line 6434  float getLCRPGAGainValue(LCRPGAGain gain)
line 6455  void setLCRVoltagePGAGain(LCRPGAGain gain)
line 6466  void setLCRCurrentPGAGain(LCRPGAGain gain)
line 6483  void setLCRFeedbackRange(uint8_t muxChannel)
line 6494  void selectLCRFeedbackPreset(uint8_t presetIndex)
line 6517  int8_t getLCRFeedbackPresetIndex(float feedbackResistance)
line 6533  void testLCRGeneratorFrequency(uint32_t frequency)
line 6546  void testLCRVoltagePGAGain(LCRPGAGain gain)
line 6559  void initializeLCRValueSprite()
line 6604  bool reserveLCRMeasureSprite()
line 6615  bool reserveLCRSweepSprite()
line 6652  void calculateLCRLayout()
line 6692  void calculateMeasureLayout()
line 6731  void calculateSweepLayout()
line 6832  uint32_t calculateLinearSweepPointCount(const SweepSettings &settings)
line 6849  uint32_t calculateLogSweepPointCount(const SweepSettings &settings)
line 6877  uint32_t calculateSweepPointCount(const SweepSettings &settings)
line 6889  uint32_t calculateLinearSweepFrequency(const SweepSettings &settings,
line 6907  uint32_t calculateLogSweepFrequency(const SweepSettings &settings,
line 6933  uint32_t calculateSweepFrequency(const SweepSettings &settings,
line 6954  bool isLCRSweepConfigurationValid(const SweepSettings &settings)
line 6989  void calculateSelectorLayout()
line 7034  void calculateSelectorButtonGrid(LCRRect *buttons, uint8_t count)
line 7107  void calculateFrequencySelectorLayout()
line 7118  void calculateFeedbackSelectorLayout()
line 7129  void calculateMoreSelectorLayout()
line 7140  void calculatePGASelectorLayout()
line 7152  void calculateSweepModeSelectorLayout()
line 7163  void calculateSweepStepSelectorLayout()
line 7174  void calculateSweepDensitySelectorLayout()
line 7185  void calculateSweepPlotSelectorLayout()
line 7198  void calculateSettingsLayout()
line 7265  void initializeLCR()
line 7316  bool pointInLCRRect(uint16_t x, uint16_t y, const LCRRect &rect)
line 7331  LCRFormattedValue formatEngineeringValue(float value,
line 7348  LCRFormattedValue formatCapacitance(float farads)
line 7371  LCRFormattedValue formatInductance(float henries)
line 7390  LCRFormattedValue formatImpedance(float ohms)
line 7409  LCRFormattedValue formatFrequency(uint32_t frequencyHz)
line 7437  void printLCRFrequency(uint32_t frequencyHz)
line 7450  void makeLCRAxisLabel(char *buffer,
line 7471  void handleLCRTabTouch(uint16_t x, uint16_t y)
line 7519  void handleMeasureSoftKeyTouch(uint16_t x, uint16_t y)
line 7579  void handleLCRFrequencySelectorTouch(uint16_t x, uint16_t y)
line 7643  void handleLCRMoreSelectorTouch(uint16_t x, uint16_t y)
line 7683  void handleLCRPGASelectorTouch(uint16_t x, uint16_t y)
line 7718  void handleLCRFeedbackSelectorTouch(uint16_t x, uint16_t y)
line 7750  void handleLCRSweepSetupTouch(uint16_t x, uint16_t y)
line 7812  void handleLCRSweepFooterTouch(uint16_t x, uint16_t y)
line 7828  void handleLCRSweepRunningTouch(uint16_t x, uint16_t y)
line 7844  void handleLCRSweepResultsTouch(uint16_t x, uint16_t y)
line 7886  void handleLCRCalibrationTouch(uint16_t x, uint16_t y)
line 8006  void handleLCRSettingsTouch(uint16_t x, uint16_t y)
line 8061  void handleLCRAboutTouch(uint16_t x, uint16_t y)
line 8074  void handleLCRSweepModeSelectorTouch(uint16_t x, uint16_t y)
line 8112  void handleLCRSweepStepSelectorTouch(uint16_t x, uint16_t y)
line 8136  void handleLCRSweepDensitySelectorTouch(uint16_t x, uint16_t y)
line 8160  void handleLCRSweepPlotSelectorTouch(uint16_t x, uint16_t y)
line 8188  uint8_t lcrTextScale(uint8_t baseSize)
line 8205  void drawLCRCenteredText(const LCRRect &rect, int16_t y,
line 8228  void drawLCRCenteredMeasurement(const LCRRect &rect, int16_t y,
line 8261  void drawLCRSpriteMeasurement(int16_t width, int16_t height,
line 8299  void drawLCRPrimaryMeasurement(const MeasurementPoint &m)
line 8365  void drawLCRSecondaryMeasurement(const MeasurementPoint &m)
line 8495  void drawLCRImpedanceMeasurement(const MeasurementPoint &m)
line 8574  void drawLCRMeasurementContext(const MeasurementPoint &m,
line 8647  void drawLCRSweepSetup()
line 8773  void drawLCRSelectorButton(const LCRRect &rect,
line 8817  void drawLCRSweepPlotSelector()
line 8854  void drawLCRSweepModeSelector()
line 8903  void drawLCRSweepStepSelector()
line 8950  void drawLCRSweepDensitySelector()
line 8994  void drawLCRSweepFooter()
line 9020  void drawLCRSweepRunning()
line 9052  void updateLCRSweepRunningDisplay()
line 9189  void drawLCRSweepResults()
line 9267  void drawLCRSettings()
line 9443  void drawLCRHeader()
line 9481  void drawLCRTabs()
line 9541  void drawMeasureScreen()
line 9574  void drawMeasureSoftKeys()
line 9626  uint32_t getLCRSelectedFrequency()
line 9646  bool isLCRFrequencyPresetEnabled(uint32_t frequency)
line 9667  void setLCRSelectedFrequency(uint32_t frequency)
line 9688  void drawLCRFrequencySelector()
line 9766  void drawLCRMoreSelector()
line 9849  void drawLCRPGASelector()
line 9912  void drawLCRFeedbackSelector()
line 9962  void returnToLCRMoreSelector()
line 9973  void returnFromLCRFeedbackSelector()
line 9988  void returnToLCRMeasureScreen()
line 10016  void drawLCRCalibrationCaptureState(
line 10066  void drawLCRCalibration()
line 10265  void drawLCRAbout()
line 10394  void drawLCRScreen()
line 10448  void updateLCRDisplay(const MeasurementPoint &m,
```

### `WebTask.ino`

```text
line 52  void handleRoot(void) {
line 84  void handle_ch1_mode() {
line 99  void handle_ch2_mode() {
line 114  void handle_rate() {
line 132  void handle_range1() {
line 150  void handle_range2() {
line 168  void handle_trigger_mode() {
line 187  void handle_trig_ch() {
line 200  void handle_trig_edge() {
line 213  void handle_trig_level() {
line 223  void handle_run_hold() {
line 236  void handle_ch_offset1() {
line 259  void handle_ch_offset2() {
line 282  void handle_wave_fft() {
line 295  void handle_pwm_onoff() {
line 311  void handle_dds_onoff() {
line 324  void handle_wave_select() {
line 333  void handle_dds_freq() {
line 341  void handle_pwm_duty() {
line 351  void handle_pwm_freq() {
line 361  void handle_instrument_mode()
line 384  void handle_lcr_touch()
line 3799  String getWebTemplateValue(const String &key)
line 3885  void sendWebUIScript()
line 3911  void index_html(void *pvParameters)
line 3972  void handleNotFound(void) {
line 3976  void setup1() {
line 4063  bool readLCRWebMeasurement(LCRWebMeasurement &snapshot)
line 4108  bool readLCRWebUIState(LCRWebUIState &snapshot)
line 4220  bool readLCRWebSweepProgress(LCRWebSweepProgress &snapshot)
line 4244  bool readLCRWebSweepResult(LCRWebSweepResult &snapshot)
line 4289  void sendLCRWebMeasurement(const LCRWebMeasurement &measurement)
line 4367  void sendLCRWebUIState(const LCRWebUIState &state)
line 4519  void sendLCRWebSweepProgress(const LCRWebSweepProgress &progress)
line 4554  void sendLCRWebSweepResult(const LCRWebSweepResult &result)
line 4624  void loop1() {
```

### `NumberPad.ino`

```text
line 292  void openNumberPad(const NumberPadConfig &config)
line 310  bool numberPadIsActive()
line 316  NumberPadResult getNumberPadResult()
line 322  float getNumberPadValue()
line 329  void getNumberPadDisplayState(NumberPadDisplayState &state)
line 464  void drawNumberPad()
line 575  NumberPadResult handleNumberPadTouch(uint16_t x, uint16_t y)
```

### `GOscillo_ft6206.ino`

```text
line 82  void stopScopeAdc();
line 83  void restoreScopeAdc();
line 260  bool ensureLCRSystemClock()
line 274  void setup(){
line 356  void DrawGrid() {
line 373  void DrawGrid() {
line 399  void DrawText() {
line 433  void draw_trig_level(int color) { // draw trig_lv mark
line 445  void fcount_disp() {
line 455  void display_range(byte rng) {
line 459  void display_rate(void) {
line 463  void display_mode(byte chmode) {
line 467  void display_trig_mode(void) {
line 471  void display_ac(byte pin) {
line 475  void DrawGrid(int x) {
line 484  void ClearAndDrawGraph() {
line 522  void ClearAndDrawDot(int i) {
line 548  void scaleDataArray(byte ad_ch, int trig_point)
line 648  void set_trigger_ad() {
line 658  void loop() {
line 805  void draw_screen() {
line 834  void measure_frequency(int ch) {
line 868  void measure_voltage(int ch) {
line 896  void sample_dual_us(unsigned int r) { // dual channel. r > 67
line 930  void sample_dual_ms(unsigned int r) { // dual channel. r > 500
line 951  void plotFFT() {
line 984  void draw_scale() {
line 1019  float freqhref() {
line 1024  void led_on(void) {
line 1028  void led_off(void) {
line 1032  void led_on(void) {
line 1036  void led_off(void) {
line 1042  void saveEEPROM() {                   // Save the setting value in EEPROM after waiting a while after the button operation.
line 1083  void set_default() {
line 1113  void loadEEPROM() { // Read setting values from EEPROM (abnormal values will be corrected to default)
```

