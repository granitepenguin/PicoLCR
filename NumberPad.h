#ifndef NUMBER_PAD_H
#define NUMBER_PAD_H

#include <Arduino.h>


// Result returned by the number pad after user interaction.
//
// ACTIVE means the user is still editing.
// ACCEPTED means OK was selected and a valid value is available.
// CANCELLED means the user discarded the edit.
enum NumberPadResult
{
  NUMBER_PAD_ACTIVE,
  NUMBER_PAD_ACCEPTED,
  NUMBER_PAD_CANCELLED
};


// Describes how one number-pad instance behaves.
//
// The widget itself has no knowledge of what the value represents. The
// caller supplies the title, units, legal range, and formatting rules.
struct NumberPadConfig
{
  const char *title;
  const char *units;

  float initialValue;
  float minimumValue;
  float maximumValue;

  uint8_t decimalPlaces;

  bool allowDecimal;
  bool useDigitGrouping;
};


// Open the number pad using the supplied configuration.
//
// The initial value is copied into an internal edit buffer. Editing that
// buffer does not modify the caller's setting until OK is selected.
void openNumberPad(const NumberPadConfig &config);


// Return true while the number pad owns the display and touchscreen.
bool numberPadIsActive();


// Draw the complete number-pad screen.
void drawNumberPad();


// Process one normalized 320x240 touchscreen press.
//
// x and y must already be transformed into display coordinates by the
// project's existing touchscreen code.
NumberPadResult handleNumberPadTouch(uint16_t x, uint16_t y);


// Return the current result state.
NumberPadResult getNumberPadResult();


// Return the accepted numeric value.
//
// This should only be consumed after getNumberPadResult() returns
// NUMBER_PAD_ACCEPTED.
float getNumberPadValue();

#endif
