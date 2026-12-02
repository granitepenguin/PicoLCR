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

#include "NumberPad.h"


// Maximum number of characters the user may enter.
//
// Separators used only for display are not stored in this buffer.
constexpr uint8_t NUMBER_PAD_BUFFER_SIZE = 20;

// Number-pad geometry for the 320x240 instrument display.
//
// The title and editable value occupy the upper portion of the screen.
// Four columns of large touch targets fill the center, with Cancel and OK
// controls spanning the bottom row.
//
// Keeping all geometry here allows drawing and touch handling to use exactly
// the same button boundaries.
constexpr int16_t NUMBER_PAD_MARGIN = 6;

constexpr int16_t NUMBER_PAD_TITLE_Y = 6;

constexpr int16_t NUMBER_PAD_VALUE_X = 6;
constexpr int16_t NUMBER_PAD_VALUE_Y = 23;
constexpr int16_t NUMBER_PAD_VALUE_W = 308;
constexpr int16_t NUMBER_PAD_VALUE_H = 31;

// Four keypad rows fit above the action buttons with a visible gap between
// the decimal/zero row and Cancel/OK. Keeping those touch regions separate
// prevents a low touch on "." from accidentally accepting the entry.
constexpr int16_t NUMBER_PAD_GRID_X = 6;
constexpr int16_t NUMBER_PAD_GRID_Y = 60;

constexpr int16_t NUMBER_PAD_BUTTON_W = 74;
constexpr int16_t NUMBER_PAD_BUTTON_H = 34;
constexpr int16_t NUMBER_PAD_BUTTON_GAP = 4;

// Keep a generous vertical separation between the bottom numeric row and the
// action buttons. This reduces accidental Cancel/OK presses when entering 0
// or a decimal value near the bottom of the keypad.
constexpr int16_t NUMBER_PAD_ACTION_Y = 220;
constexpr int16_t NUMBER_PAD_ACTION_W = 152;
constexpr int16_t NUMBER_PAD_ACTION_H = 20;

// True until the user performs the first editing action after NumberPad opens.
//
// The initial value is displayed for reference, but the first numeric entry
// replaces it. This matches normal calculator-style numeric-entry behavior
// and avoids requiring the user to press Clear before entering a new value.
static bool numberPadReplaceInitialValue = false;

// Current number-pad configuration.
//
// The caller's configuration is copied when the number pad opens so the
// caller does not need to keep the original structure alive.
static NumberPadConfig numberPadConfig;


// Plain numeric text currently being edited.
//
// Examples:
//   "9770"
//   "9770."
//   "9770.25"
//
// Thousands separators are never stored here.
static char numberPadBuffer[NUMBER_PAD_BUFFER_SIZE];


// Current state of the reusable number-pad widget.
static bool numberPadActive = false;

static NumberPadResult numberPadResult = NUMBER_PAD_CANCELLED;


// Numeric value produced after the user successfully selects OK.
static float numberPadValue = 0.0f;


// Copy the initial numeric value into the editable text buffer.
//
// The decimalPlaces setting controls how many decimal digits are initially
// displayed. Trailing zeros subsequently entered by the user remain intact
// because editing is performed on the string rather than on the float.
static void initializeNumberPadBuffer()
{
  uint8_t places = numberPadConfig.allowDecimal
    ? numberPadConfig.decimalPlaces
    : 0;

  snprintf(
    numberPadBuffer,
    sizeof(numberPadBuffer),
    "%.*f",
    places,
    numberPadConfig.initialValue
  );
}


// Build the text displayed in the number-pad value field.
//
// The editable buffer remains unchanged. If digit grouping is enabled,
// commas are inserted only into this output string.
//
// Examples:
//   "9770"       -> "9,770"
//   "1000000.5"  -> "1,000,000.5"
//   "1000."      -> "1,000."
//
// Preserving the original fractional text is important because a trailing
// decimal point or trailing zero represents meaningful editing state.
static void formatNumberPadDisplay(char *output, size_t outputSize)
{
  if (outputSize == 0)
    return;

  output[0] = '\0';

  if (!numberPadConfig.useDigitGrouping) {
    snprintf(output, outputSize, "%s", numberPadBuffer);
    return;
  }

  const char *decimal = strchr(numberPadBuffer, '.');

  size_t integerLength;

  if (decimal != nullptr)
    integerLength = decimal - numberPadBuffer;
  else
    integerLength = strlen(numberPadBuffer);

  size_t outputIndex = 0;

  for (size_t i = 0; i < integerLength; i++) {
    size_t digitsRemaining = integerLength - i;

    if (outputIndex + 1 >= outputSize)
      break;

    output[outputIndex++] = numberPadBuffer[i];

    if (digitsRemaining > 1 &&
        ((digitsRemaining - 1) % 3) == 0) {
      if (outputIndex + 1 >= outputSize)
        break;

      output[outputIndex++] = ',';
    }
  }

  // Copy the decimal point and fractional portion exactly as entered.
  if (decimal != nullptr) {
    while (*decimal != '\0' && outputIndex + 1 < outputSize)
      output[outputIndex++] = *decimal++;
  }

  output[outputIndex] = '\0';
}


// Return the number of fractional digits currently stored after the decimal
// point. A value with no decimal point has zero fractional digits.
static uint8_t getNumberPadFractionDigits()
{
  const char *decimal = strchr(numberPadBuffer, '.');

  if (decimal == nullptr)
    return 0;

  return strlen(decimal + 1);
}


// Append one numeric digit to the editable buffer.
//
// The first numeric entry after opening NumberPad replaces the displayed
// initial value. Subsequent digits are appended normally.
static void appendNumberPadDigit(char digit)
{
  // Replace the caller-provided initial value when the user begins typing.
  if (numberPadReplaceInitialValue) {
    numberPadBuffer[0] = digit;
    numberPadBuffer[1] = '\0';
    numberPadReplaceInitialValue = false;
    return;
  }

  size_t length = strlen(numberPadBuffer);

  // Always reserve one byte for the terminating null character.
  if (length >= sizeof(numberPadBuffer) - 1)
    return;

  const char *decimal = strchr(numberPadBuffer, '.');

  // Once editing is in the fractional portion, honor the caller's configured
  // maximum number of decimal places.
  if (decimal != nullptr &&
      getNumberPadFractionDigits() >= numberPadConfig.decimalPlaces) {
    return;
  }

  numberPadBuffer[length] = digit;
  numberPadBuffer[length + 1] = '\0';
}


// Append a decimal point to the editable value.
//
// The first decimal entry after opening NumberPad replaces the configured
// initial value with "0." so the initial value behaves as selected text.
// During normal editing, only one decimal point is permitted.
static void appendNumberPadDecimal()
{
  if (!numberPadConfig.allowDecimal)
    return;

  // The initial displayed value is treated as selected. Beginning a new
  // entry with the decimal key therefore starts a fresh value at "0.".
  if (numberPadReplaceInitialValue) {
    numberPadBuffer[0] = '0';
    numberPadBuffer[1] = '.';
    numberPadBuffer[2] = '\0';
    numberPadReplaceInitialValue = false;
    return;
  }

  // A numeric value may contain only one decimal point.
  if (strchr(numberPadBuffer, '.') != nullptr)
    return;

  size_t length = strlen(numberPadBuffer);

  if (length >= sizeof(numberPadBuffer) - 1)
    return;

  // An empty edit buffer becomes "0." rather than beginning with a bare
  // decimal point.
  if (length == 0) {
    numberPadBuffer[0] = '0';
    numberPadBuffer[1] = '.';
    numberPadBuffer[2] = '\0';
    return;
  }

  numberPadBuffer[length] = '.';
  numberPadBuffer[length + 1] = '\0';
}


// Remove the final entered character.
//
// If the initial value has not yet been edited, Backspace begins editing by
// removing its final character. Subsequent presses continue normally.
static void backspaceNumberPad()
{
  numberPadReplaceInitialValue = false;

  size_t length = strlen(numberPadBuffer);

  if (length == 0)
    return;

  numberPadBuffer[length - 1] = '\0';
}


// Clear the editable value completely.
//
// Clear begins a fresh edit and leaves NumberPad open. The next digit or
// decimal point therefore operates on the empty buffer rather than restoring
// or replacing the original configured value.
static void clearNumberPad()
{
  numberPadBuffer[0] = '\0';
  numberPadReplaceInitialValue = false;
}


void openNumberPad(const NumberPadConfig &config)
{
  numberPadConfig = config;

  numberPadValue = config.initialValue;
  numberPadResult = NUMBER_PAD_ACTIVE;
  numberPadActive = true;

  initializeNumberPadBuffer();

  // Treat the configured initial value as selected. The first digit or
  // decimal entry replaces it rather than appending to the existing value.
  numberPadReplaceInitialValue = true;

  drawNumberPad();
}


bool numberPadIsActive()
{
  return numberPadActive;
}


NumberPadResult getNumberPadResult()
{
  return numberPadResult;
}


float getNumberPadValue()
{
  return numberPadValue;
}

// Copy the current NumberPad presentation state without exposing its private
// editing buffer or configuration to callers.
void getNumberPadDisplayState(NumberPadDisplayState &state)
{
  state.active = numberPadActive;

  snprintf(
    state.title,
    sizeof(state.title),
    "%s",
    numberPadConfig.title != nullptr ?
      numberPadConfig.title : ""
  );

  snprintf(
    state.units,
    sizeof(state.units),
    "%s",
    numberPadConfig.units != nullptr ?
      numberPadConfig.units : ""
  );

  formatNumberPadDisplay(
    state.value,
    sizeof(state.value)
  );

  state.allowDecimal = numberPadConfig.allowDecimal;
}

// Redraw only the editable value field.
//
// Numeric editing changes only this region, so avoiding a complete screen
// redraw makes keypad entry faster and prevents unrelated instrument drawing
// from interfering with the static NumberPad controls.
static void drawNumberPadValue()
{
  char formatted[32];

  formatNumberPadDisplay(
    formatted,
    sizeof(formatted)
  );

  // Clear only the inside of the value field. Leave its border and all
  // keypad controls untouched.
  display.fillRect(
    NUMBER_PAD_VALUE_X + 1,
    NUMBER_PAD_VALUE_Y + 1,
    NUMBER_PAD_VALUE_W - 2,
    NUMBER_PAD_VALUE_H - 2,
    BGCOLOR
  );

  display.setTextSize(2);
  display.setTextColor(HIGHCOLOR, BGCOLOR);

  int16_t valueWidth = strlen(formatted) * 12;
  int16_t unitsWidth = 0;

  // Units are display-only metadata supplied by the caller.
  if (numberPadConfig.units != nullptr &&
      numberPadConfig.units[0] != '\0') {

    unitsWidth =
      12 + strlen(numberPadConfig.units) * 12;
  }

  int16_t totalWidth = valueWidth + unitsWidth;

  int16_t valueX =
    NUMBER_PAD_VALUE_X +
    (NUMBER_PAD_VALUE_W - totalWidth) / 2;

  display.setCursor(
    valueX,
    NUMBER_PAD_VALUE_Y + 8
  );

  display.print(formatted);

  if (unitsWidth > 0) {
    display.print(" ");
    display.print(numberPadConfig.units);
  }
}


// Draw one number-pad button using the same simple outlined-control style
// used elsewhere in the instrument UI.
//
// NumberPad owns its geometry and drawing so this reusable widget does not
// depend on LCR-specific rectangle or selector types.
static void drawNumberPadButton(
  int16_t x,
  int16_t y,
  int16_t w,
  int16_t h,
  const char *label,
  uint16_t color)
{
  display.drawRect(x, y, w, h, color);

  // Key labels use the larger built-in text size because these controls are
  // intended primarily for touchscreen input rather than dense information.
  display.setTextSize(2);
  display.setTextColor(color, BGCOLOR);

  int16_t textWidth = strlen(label) * 12;
  int16_t textHeight = 16;

  int16_t textX = x + (w - textWidth) / 2;
  int16_t textY = y + (h - textHeight) / 2;

  display.setCursor(textX, textY);
  display.print(label);
}


// Labels for the four-column numeric keypad.
//
// The numeric keys follow the conventional calculator/10-key arrangement.
// Zero and the decimal point occupy the bottom positions beneath 2 and 3,
// which keeps numeric entry familiar while leaving the fourth column
// available for editing controls.
static const char *const numberPadKeys[4][4] = {
  { "7", "8", "9", "<" },
  { "4", "5", "6", "C" },
  { "1", "2", "3", ""  },
  { "",  "0", ".", ""  }
};


// Draw the complete NumberPad screen.
//
// Static controls are drawn only when the complete widget needs to be
// displayed. Individual editing operations redraw only the value field.
void drawNumberPad()
{
  // NumberPad owns the full display while active. The calling screen is
  // responsible for redrawing itself after the NumberPad closes.
  display.fillScreen(BGCOLOR);

  // Draw the caller-provided title centered at the top of the display.
  display.setTextSize(1);
  display.setTextColor(TXTCOLOR, BGCOLOR);

  int16_t titleWidth = strlen(numberPadConfig.title) * 6;
  int16_t titleX = (320 - titleWidth) / 2;

  display.setCursor(titleX, NUMBER_PAD_TITLE_Y);
  display.print(numberPadConfig.title);

  // Outline the editable value field so it remains visually distinct from
  // the keypad controls below it.
  display.drawRect(
    NUMBER_PAD_VALUE_X,
    NUMBER_PAD_VALUE_Y,
    NUMBER_PAD_VALUE_W,
    NUMBER_PAD_VALUE_H,
    TXTCOLOR
  );

  // Draw the current numeric text inside the value field.
  drawNumberPadValue();

  // Draw each populated numeric/editing key from the shared geometry.
  for (uint8_t row = 0; row < 4; row++) {
    for (uint8_t column = 0; column < 4; column++) {

      const char *label = numberPadKeys[row][column];

      if (label[0] == '\0')
        continue;

      // Hide the decimal-point key when the caller requires integer-only
      // entry while keeping the rest of the keypad geometry unchanged.
      if (label[0] == '.' &&
          label[1] == '\0' &&
          !numberPadConfig.allowDecimal) {
        continue;
      }

      int16_t x =
        NUMBER_PAD_GRID_X +
        column * (NUMBER_PAD_BUTTON_W + NUMBER_PAD_BUTTON_GAP);

      int16_t y =
        NUMBER_PAD_GRID_Y +
        row * (NUMBER_PAD_BUTTON_H + NUMBER_PAD_BUTTON_GAP);

      drawNumberPadButton(
        x,
        y,
        NUMBER_PAD_BUTTON_W,
        NUMBER_PAD_BUTTON_H,
        label,
        TXTCOLOR
      );
    }
  }

  // Cancel discards the private edit buffer without changing the caller's
  // original value.
  drawNumberPadButton(
    NUMBER_PAD_MARGIN,
    NUMBER_PAD_ACTION_Y,
    NUMBER_PAD_ACTION_W,
    NUMBER_PAD_ACTION_H,
    "Cancel",
    TXTCOLOR
  );

  // Highlight OK as the affirmative action.
  drawNumberPadButton(
    162,
    NUMBER_PAD_ACTION_Y,
    NUMBER_PAD_ACTION_W,
    NUMBER_PAD_ACTION_H,
    "OK",
    HIGHCOLOR
  );
}


// Return true when one touchscreen coordinate lies inside a rectangular
// control. Drawing and touch handling use the same geometry constants so the
// visible button and its active touch area remain aligned.
static bool numberPadTouchInside(
  uint16_t touchX,
  uint16_t touchY,
  int16_t x,
  int16_t y,
  int16_t w,
  int16_t h)
{
  return touchX >= x &&
         touchX < x + w &&
         touchY >= y &&
         touchY < y + h;
}


// Process one touchscreen press while NumberPad owns the display.
//
// The project's existing touchscreen layer already converts the FT6206 input
// into one normalized 320x240 press, so this function only needs to determine
// which visible NumberPad control was selected.
NumberPadResult handleNumberPadTouch(uint16_t x, uint16_t y)
{
  if (!numberPadActive)
    return numberPadResult;

  // Check the numeric and editing keys using the same row/column geometry
  // used by drawNumberPad().
  for (uint8_t row = 0; row < 4; row++) {
    for (uint8_t column = 0; column < 4; column++) {

      const char *label = numberPadKeys[row][column];

      if (label[0] == '\0')
        continue;

      if (label[0] == '.' &&
          label[1] == '\0' &&
          !numberPadConfig.allowDecimal) {
        continue;
      }

      int16_t keyX =
        NUMBER_PAD_GRID_X +
        column * (NUMBER_PAD_BUTTON_W + NUMBER_PAD_BUTTON_GAP);

      int16_t keyY =
        NUMBER_PAD_GRID_Y +
        row * (NUMBER_PAD_BUTTON_H + NUMBER_PAD_BUTTON_GAP);

      if (!numberPadTouchInside(
            x,
            y,
            keyX,
            keyY,
            NUMBER_PAD_BUTTON_W,
            NUMBER_PAD_BUTTON_H)) {
        continue;
      }

      // Numeric labels contain exactly one digit.
      if (label[0] >= '0' && label[0] <= '9') {
        appendNumberPadDigit(label[0]);
      }
      else if (label[0] == '.') {
        appendNumberPadDecimal();
      }
      else if (label[0] == '<') {
        backspaceNumberPad();
      }
      else if (label[0] == 'C') {
        clearNumberPad();
      }

      // Editing changes only the numeric value. Avoid clearing and rebuilding the
      // complete keypad for every digit, decimal, backspace, or Clear operation.
      drawNumberPadValue();

      return NUMBER_PAD_ACTIVE;
    }
  }

  // Cancel discards the private edit buffer without changing the value that
  // was supplied by the caller when NumberPad opened.
  if (numberPadTouchInside(
        x,
        y,
        NUMBER_PAD_MARGIN,
        NUMBER_PAD_ACTION_Y,
        NUMBER_PAD_ACTION_W,
        NUMBER_PAD_ACTION_H)) {

    numberPadResult = NUMBER_PAD_CANCELLED;
    numberPadActive = false;

    return numberPadResult;
  }

  // OK converts and validates the completed edit. An empty buffer is not a
  // valid value and therefore leaves NumberPad open for correction.
  if (numberPadTouchInside(
        x,
        y,
        162,
        NUMBER_PAD_ACTION_Y,
        NUMBER_PAD_ACTION_W,
        NUMBER_PAD_ACTION_H)) {

    if (numberPadBuffer[0] == '\0')
      return NUMBER_PAD_ACTIVE;

    float value = strtof(numberPadBuffer, nullptr);

    // Invalid out-of-range entries remain on screen so the user can edit
    // them rather than silently clipping the requested value.
    if (value < numberPadConfig.minimumValue ||
        value > numberPadConfig.maximumValue) {
      return NUMBER_PAD_ACTIVE;
    }

    numberPadValue = value;
    numberPadResult = NUMBER_PAD_ACCEPTED;
    numberPadActive = false;

    return numberPadResult;
  }

  return NUMBER_PAD_ACTIVE;
}

