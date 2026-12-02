/*
 * Modified for PicoLCR, 2026.
 * Modifications Copyright (C) 2026 David Rock
 *
 * PicoLCR is derived from RaspberryPiPicoWTFTOscilloscope:
 * https://github.com/siliconvalley4066/RaspberryPiPicoWTFTOscilloscope
 *
 * This file is distributed as part of PicoLCR under the GNU General
 * Public License, version 3. See LICENSE for the complete license terms.
 *
 * Existing upstream copyright and attribution notices are preserved below.
 */

#ifdef ARDUINO_RASPBERRY_PI_PICO_W
#include <WiFi.h>
#include <WebServer.h>
#include <WebSocketsServer.h> // arduinoWebSockets library
#include <LEAmDNS.h>

// True only while LCR owns a timing-critical ADC/DMA capture window.
extern volatile bool lcrCaptureWindowActive;

// Tracks the most recent LCR measurement sequence processed by Core 1.
// A changed sequence indicates that Core 0 has published a new snapshot.
uint32_t lastLCRWebSequence = 0;

// Tracks the most recent LCR UI-state snapshot processed by the web task.
uint32_t lastLCRWebUISequence = 0;

// Tracks the last Sweep-progress snapshot sent by Core 1.
uint32_t lastLCRWebSweepSequence = 0;

// Tracks the last Sweep-result snapshot sent by Core 1.
uint32_t lastLCRWebResultSequence = 0;

WebServer server(80);
WebSocketsServer webSocket = WebSocketsServer(81);

// WiFi information
//#define WIFI_ACCESS_POINT
#ifndef WIFI_ACCESS_POINT
const char* ssid = "your_ssid";
const char* pass = "your_password";
#else
const char* apssid = "picolcr";
const char* password = "12345678";
const IPAddress ip(192, 168, 11, 11);
const IPAddress subnet(255, 255, 255, 0);
#endif

// Initial Screen
void handleRoot(void) {
//  xTaskCreatePinnedToCore(index_html, "IndexProcess", 4096, NULL, 1, NULL, PRO_CPU_NUM); //Core 0でタスク開始

  if (server.method() == HTTP_POST) {
    Serial.println(server.argName(0));
    handle_instrument_mode();
    handle_rate();
    handle_range1();
    handle_range2();
    handle_trigger_mode();
    handle_trig_ch();
    handle_trig_edge();
    handle_trig_level();
    handle_run_hold();
    handle_lcr_touch();
    handle_ch1_mode();
    handle_ch_offset1();
    handle_ch2_mode();
    handle_ch_offset2();
    handle_wave_fft();
    handle_pwm_onoff();
    handle_dds_onoff();
    handle_wave_select();
    handle_dds_freq();
    handle_pwm_duty();
    handle_pwm_freq();
    saveTimer = 5000;     // set EEPROM save timer to 5 second
    return;
  }
  index_html(NULL);
}

void handle_ch1_mode() {
  String val = server.arg("ch1_mode");
  if (val != NULL) {
    Serial.println(val);
    if (val == "chon") {
      ch0_mode = MODE_ON;       // CH1 ON
    } else if (val == "chinv") {
      ch0_mode = MODE_INV;      // CH1 INV
    } else if (val == "choff") {
      ch0_mode = MODE_OFF;      // CH1 OFF
    }
    server.send(200, "text/html", "OK");  // response 200, send OK
  }
}

void handle_ch2_mode() {
  String val = server.arg("ch2_mode");
  if (val != NULL) {
    Serial.println(val);
    if (val == "chon") {
      ch1_mode = MODE_ON;       // CH2 ON
    } else if (val == "chinv") {
      ch1_mode = MODE_INV;      // CH2 INV
    } else if (val == "choff") {
      ch1_mode = MODE_OFF;      // CH2 OFF
    }
    server.send(200, "text/html", "OK");  // response 200, send OK
  }
}

void handle_rate() {
  String val = server.arg("rate");
  if (val != NULL) {
    int nrate = rate;
    Serial.println(val);
    if (val == "1") {
      wrate = 3;    // fast
      if (rate > RATE_MIN) nrate = rate - 1;
    } else if (val == "0") {
      wrate = 7;    // slow
      if (rate < RATE_MAX) nrate = rate + 1;
    }
    String strrate;
    strrate = Rates[nrate];
    server.send(200, "text/html", strrate+((nrate > RATE_DMA)?"":((nrate > RATE_MAG)?" DMA":" MAG")));  // response 200, send OK
  }
}

void handle_range1() {
  String val = server.arg("range1");
  if (val != NULL) {
    Serial.println(val);
    if (val == "1") {
      updown_ch0range(3);  // range1 up
    } else if (val == "0") {
      updown_ch0range(7);  // range1 down
    }
    String ch1acdc;
    if (digitalRead(CH0DCSW) == LOW)    // DC/AC input
      ch1acdc = "AC ";
    else
      ch1acdc = "DC ";
    server.send(200, "text/html", ch1acdc + Ranges[range0]);  // response 200, send OK
  }
}

void handle_range2() {
  String val = server.arg("range2");
  if (val != NULL) {
    Serial.println(val);
    if (val == "1") {
      updown_ch1range(3);  // range2 up
    } else if (val == "0") {
      updown_ch1range(7);  // range2 down
    }
    String ch2acdc;
    if (digitalRead(CH1DCSW) == LOW)    // DC/AC input
      ch2acdc = "AC ";
    else
      ch2acdc = "DC ";
    server.send(200, "text/html", ch2acdc + Ranges[range1]);  // response 200, send OK
  }
}

void handle_trigger_mode() {
  String val = server.arg("trigger_mode");
  if (val != NULL) {
    Serial.println(val);
    if (val == "0") {
      trig_mode = 0;  // Auto
    } else if (val == "1") {
      trig_mode = 1;  // Normal
    } else if (val == "2") {
      trig_mode = 2;  // Scan
    } else if (val == "3") {
      trig_mode = 3;  // Once
    }
    if (trig_mode != TRIG_ONE)
      Start = true;
    server.send(200, "text/html", "OK");  // response 200, send OK
  }
}

void handle_trig_ch() {
  String val = server.arg("trig_ch");
  if (val != NULL) {
    Serial.println(val);
    if (val == "ch1") {
      trig_ch = ad_ch0;
    } else if (val == "ch2") {
      trig_ch = ad_ch1;
    }
    server.send(200, "text/html", "OK");  // response 200, send OK
  }
}

void handle_trig_edge() {
  String val = server.arg("trig_edge");
  if (val != NULL) {
    Serial.println(val);
    if (val == "down") {
      trig_edge = TRIG_E_DN;  // trigger fall
    } else if (val == "up") {
      trig_edge = TRIG_E_UP;  // trigger rise
    }
    server.send(200, "text/html", "OK");  // response 200, send OK
  }
}

void handle_trig_level() {
  String val = server.arg("trig_lvl");
  if (val != NULL) {
    Serial.println(val);
    trig_lv = val.toInt();
    set_trigger_ad();
    server.send(200, "text/html", "OK");  // response 200, send OK
  }
}

void handle_run_hold() {
  String val = server.arg("run_hold");
  if (val == "run") {
    Serial.println(val);
    Start = true;
    server.send(200, "text/html", "OK");  // response 200, send OK
  } else if (val == "hold") {
    Serial.println(val);
    Start = false;
    server.send(200, "text/html", "OK");  // response 200, send OK
  }
}

void handle_ch_offset1() {
  if (server.hasArg("reset1")) {
    Serial.println("reset1");
    if (server.arg("reset1").equals("1")) {
      if (digitalRead(CH0DCSW) == LOW)    // DC/AC input
        ch0_off = ac_offset[range0];
      else
        ch0_off = 0;
    }
    server.send(200, "text/html", "OK");  // response 200, send OK
  } else if (server.hasArg("offset1")) {
    String val = server.arg("offset1");
    if (val != NULL) {
//      Serial.println(val);
      long offset = val.toInt();
      ch0_off = (4096 * offset)/VREF[range0];
      if (digitalRead(CH0DCSW) == LOW)    // DC/AC input
        ch0_off += ac_offset[range0];
    }
    server.send(200, "text/html", "OK");  // response 200, send OK
  }
}

void handle_ch_offset2() {
  if (server.hasArg("reset2")) {
    Serial.println("reset2");
    if (server.arg("reset2").equals("2")) {
      if (digitalRead(CH1DCSW) == LOW)    // DC/AC input
        ch1_off = ac_offset[range1];
      else
        ch1_off = 0;
    }
    server.send(200, "text/html", "OK");  // response 200, send OK
  } else if (server.hasArg("offset2")) {
    String val = server.arg("offset2");
    if (val != NULL) {
//      Serial.println(val);
      long offset = val.toInt();
      ch1_off = (4096 * offset)/VREF[range1];
      if (digitalRead(CH1DCSW) == LOW)    // DC/AC input
        ch1_off += ac_offset[range1];
    }
    server.send(200, "text/html", "OK");  // response 200, send OK
  }
}

void handle_wave_fft() {
  String val = server.arg("wavefft");
  if (val != NULL) {
    Serial.println(val);
    if (val == "wave") {
      wfft = false;
    } else if (val == "fft") {
      wfft = true;
    }
    server.send(200, "text/html", "OK");  // response 200, send OK
  }
}

void handle_pwm_onoff() {
  String val = server.arg("pwm_on");
  if (val != NULL) {
    Serial.println(val);
    if (val == "on") {
      update_frq(0);
      pulse_start();
      pulse_mode = true;
    } else if (val == "off") {
      pulse_close();
      pulse_mode = false;
    }
    server.send(200, "text/html", "OK");  // response 200, send OK
  }
}

void handle_dds_onoff() {
  String val = server.arg("dds_on");
  if (val != NULL) {
    Serial.println(val);
    if (val == "on") {
      wdds = true;
    } else if (val == "off") {
      wdds = false;
    }
    server.send(200, "text/html", "OK");  // response 200, send OK
  }
}

void handle_wave_select() {
  String val = server.arg("wave_select");
  if (val != NULL) {
    Serial.println(val);
    server.send(200, "text/html", "OK");  // response 200, send OK
    set_wave(val.toInt());
  }
}

void handle_dds_freq() {
  String val = server.arg("dfreq");
  if (val != NULL) {
    Serial.println(val);
    server.send(200, "text/html", String(set_freq((float)val.toFloat()), 2)); // response 200, send OK
  }
}

void handle_pwm_duty() {
  String val = server.arg("duty");
  if (val != NULL) {
    Serial.println(val);
    duty = constrain(round(val.toFloat() * 2.56), 0, 255);
    setduty();
    server.send(200, "text/html", String(duty*100.0/256.0, 1)); // response 200, send OK
  }
}

void handle_pwm_freq() {
  String val = server.arg("wfreq");
  if (val != NULL) {
    Serial.println(val);
    set_pulse_frq(val.toFloat());
    server.send(200, "text/html", String(pulse_frq())); // response 200, send OK
  }
}

// Queue a browser instrument-mode request for processing on Core 0.
void handle_instrument_mode()
{
  if (!server.hasArg("instrument_mode"))
    return;

  String mode = server.arg("instrument_mode");

  if (mode == "scope")
    lcrWebModeRequest.mode = MODE_SCOPE;
  else if (mode == "lcr")
    lcrWebModeRequest.mode = MODE_LCR;
  else
    return;

  // Publish the request only after the requested mode has been written.
  lcrWebModeRequest.pending = true;

  server.send(200, "text/plain", "OK");
}


// Queue one logical 320x240 canvas touch for the LCR task on Core 0.
// WebTask only publishes the request; Core 0 owns all LCR UI state changes.
void handle_lcr_touch()
{
  if (!server.hasArg("lcr_x") || !server.hasArg("lcr_y"))
    return;

  int32_t x = server.arg("lcr_x").toInt();
  int32_t y = server.arg("lcr_y").toInt();

  if (x < 0 || x >= 320 || y < 0 || y >= 240) {
    server.send(400, "text/plain", "Invalid LCR touch");
    return;
  }

  //
  // Write coordinates first and publish the pending flag last so Core 0
  // cannot observe a partially written request.
  //
  lcrWebTouch.x = static_cast<uint16_t>(x);
  lcrWebTouch.y = static_cast<uint16_t>(y);
  lcrWebTouch.pending = true;

  server.send(200, "text/plain", "OK");
}

static const char webUIScript[] = R"=====(
var ws = new WebSocket('ws://' + window.location.hostname + ':81/');
ws.binaryType = 'arraybuffer';

// Request the current instrument state whenever the WebSocket reconnects.
ws.onopen = function() {
  ws.send('sync');
};

// Retains the latest LCR front-panel state received from the instrument.
var lcrUIState = null;

// Retains the latest Sweep progress received from the instrument.
var lcrSweepProgress = null;

// Retains completed Sweep points for local Results plotting.
var lcrSweepResults = [];

// Retains the latest measurement so Measure can be restored after a selector.
var lcrMeasurement = null;

// Format a raw SI value using compact engineering prefixes for the LCR view.
function formatEngineering(value, unit) {
  var magnitude = Math.abs(value);
  var scale = 1;
  var prefix = '';

  if (magnitude >= 1e6) {
    scale = 1e6;
    prefix = 'M';
  }
  else if (magnitude >= 1e3) {
    scale = 1e3;
    prefix = 'k';
  }
  else if (magnitude >= 1) {
    scale = 1;
  }
  else if (magnitude >= 1e-3) {
    scale = 1e-3;
    prefix = 'm';
  }
  else if (magnitude >= 1e-6) {
    scale = 1e-6;
    prefix = 'u';
  }
  else if (magnitude >= 1e-9) {
    scale = 1e-9;
    prefix = 'n';
  }
  else if (magnitude >= 1e-12) {
    scale = 1e-12;
    prefix = 'p';
  }

  return (value / scale).toFixed(2) + ' ' + prefix + unit;
}


// Format frequency using the same compact engineering style as the instrument.
function formatLCRFrequency(frequency) {
  return formatEngineering(frequency, 'Hz');
}

// Draw text centered horizontally within a logical canvas region.
function drawLCRCenteredText(ctx, text, x, y, width) {
  var metrics = ctx.measureText(text);
  ctx.fillText(text, x + (width - metrics.width) / 2, y);
}


// Convert the calibrated effective TIA feedback resistance into the
// user-facing physical range label used by the TFT controls.
function formatLCRRange(feedbackResistance) {
  if (feedbackResistance < 500)
    return '100 Ohm';

  if (feedbackResistance < 5000)
    return '1 kOhm';

  if (feedbackResistance < 50000)
    return '10 kOhm';

  return '100 kOhm';
}


// Convert the calibrated effective TIA feedback resistance into the
// nominal preset value used by the browser Range selector.
function getLCRRangePresetValue(feedbackResistance) {
  if (feedbackResistance < 500)
    return 100;

  if (feedbackResistance < 5000)
    return 1000;

  if (feedbackResistance < 50000)
    return 10000;

  return 100000;
}


// Convert a browser pointer position into the LCR panel's logical 320x240
// coordinate system regardless of the canvas's current displayed size.
function getLCRCanvasPosition(canvas, event) {
  var rect = canvas.getBoundingClientRect();

  var x = (event.clientX - rect.left) * 320 / rect.width;
  var y = (event.clientY - rect.top) * 240 / rect.height;

  return {
    x: Math.floor(x),
    y: Math.floor(y)
  };
}


// Request an instrument change while leaving hardware ownership to Core 0.
async function selectInstrument(mode) {
  try {
    var form = new FormData();
    form.append('instrument_mode', mode);

    await fetch("/", {
      method: "POST",
      body: form
    });
  }
  catch (error) {
    console.log(error);
  }
}

// Convert a canvas click into logical LCR coordinates and send the discrete
// touch event to the instrument while retaining console output for debugging.
async function handleLCRCanvasPointer(event) {
  var canvas = document.getElementById('lcr-canvas');

  if (!canvas) {
    return;
  }

  var position = getLCRCanvasPosition(canvas, event);

  console.log(
    'LCR canvas touch: x=' + position.x + ' y=' + position.y
  );

  try {
    var form = new FormData();

    form.append('lcr_x', position.x);
    form.append('lcr_y', position.y);

    const response = await fetch('/', {
      method: 'POST',
      body: form
    });

    if (!response.ok) {
      console.log('LCR touch request failed');
    }
  }
  catch (error) {
    console.log(error);
  }
}


// Draw the common LCR tab bar at the top of the virtual front panel.
function drawLCRHeaderAndTabs(ctx, activeTab) {
  const width = 320;
  const tabsH = 33;

  const textColor = '#e8f6ff';
  const gridColor = '#606060';
  const highlightColor = '#00ffff';

  // Clear the complete tab bar before drawing the new active state so the
  // previous tab's cyan selection outline does not remain on the canvas.
  ctx.fillStyle = '#000000';
  ctx.fillRect(0, 0, width, tabsH);

  var tabs = ['Measure', 'Sweep', 'Cal', 'Settings'];
  var tabW = width / tabs.length;

  ctx.font = '12px monospace';
  ctx.textBaseline = 'middle';

  for (var i = 0; i < tabs.length; i++) {
    var x = i * tabW;
    var selected = (i === activeTab);

    // Match the TFT selected-tab treatment with a cyan outline.
    if (selected) {
      ctx.strokeStyle = highlightColor;
      ctx.lineWidth = 1;
      ctx.strokeRect(
        x + 2,
        3,
        tabW - 4,
        tabsH - 6
      );
    }

    ctx.fillStyle = selected ? highlightColor : textColor;

    drawLCRCenteredText(
      ctx,
      tabs[i],
      x,
      tabsH / 2,
      tabW
    );

    if (i < tabs.length - 1) {
      ctx.strokeStyle = gridColor;
      ctx.lineWidth = 1;
      ctx.beginPath();
      ctx.moveTo(x + tabW, 3);
      ctx.lineTo(x + tabW, tabsH - 3);
      ctx.stroke();
    }
  }

  // Draw the separator below the tab bar.
  ctx.strokeStyle = gridColor;
  ctx.lineWidth = 1;
  ctx.beginPath();
  ctx.moveTo(0, tabsH - 1);
  ctx.lineTo(width, tabsH - 1);
  ctx.stroke();
}


// Draw the read-only LCR Measure screen on the 320x240 virtual front panel.
function drawLCRMeasureCanvas(message) {
  var canvas = document.getElementById('lcr-canvas');

  if (!canvas || !canvas.getContext) {
    return;
  }

  var ctx = canvas.getContext('2d');

  // Render the 320x240 logical front panel at 3x physical resolution so
  // browser text and line drawing remain crisp when the canvas is enlarged.
  const renderScale = 3;

  ctx.setTransform(renderScale, 0, 0, renderScale, 0, 0);

  const width = 320;
  const height = 240;

  const tabsH = 33;
  const footerH = 28;

  const contentY = tabsH;
  const contentH = height - tabsH - footerH;
  const footerY = height - footerH;

  // Match the physical Measure-screen layout.
  const primaryH = Math.floor(contentH * 37 / 100);
  const secondaryH = Math.floor(contentH * 25 / 100);
  const impedanceH = Math.floor(contentH * 20 / 100);

  const secondaryY = contentY + primaryH;
  const impedanceY = secondaryY + secondaryH;
  const contextY = impedanceY + impedanceH;
  const contextH = contentH - primaryH - secondaryH - impedanceH;

  const textColor = '#e8f6ff';
  const gridColor = '#606060';
  const highlightColor = '#ffff00';
  const backgroundColor = '#000000';

  ctx.fillStyle = backgroundColor;
  ctx.fillRect(0, 0, width, height);

  // Draw the common tab bar with Measure as the active tab.
  drawLCRHeaderAndTabs(ctx, 0);

  //
  // Determine the primary DUT type using the same +/-10 degree threshold
  // currently used by the physical Measure display.
  //
  var phaseThreshold = 10.0;
  var primaryValue;

  var measurementOL = message.status === 1;

  // Use the series-equivalent value for the primary reactive measurement.
  if (measurementOL) {
    primaryValue = 'OL';
  }
  else if (message.phase < -phaseThreshold) {
    primaryValue = formatEngineering(message.seriesCapacitance, 'F');
  }
  else if (message.phase > phaseThreshold) {
    primaryValue = formatEngineering(message.seriesInductance, 'H');
  }
  else {
    primaryValue = formatEngineering(message.resistance, 'Ohm');
  }

  //
  // Primary component value.
  //
  ctx.fillStyle = textColor;
  ctx.font = 'bold 28px monospace';
  drawLCRCenteredText(
    ctx,
    primaryValue,
    0,
    contentY + primaryH / 2,
    width
  );

  //
  // Series/parallel equivalent model.
  //
  var leftLabelX = 8;
  var leftValueX = 58;
  var rightLabelX = 170;
  var rightValueX = 218;

  // Use fixed row spacing so additional region height becomes block padding.
  // Keep equivalent-model rows compact with a small visual gap.
  var row1Y = secondaryY + 5;
  var row2Y = row1Y + 12;
  var row3Y = row2Y + 12;

  ctx.font = '11px monospace';
  ctx.fillStyle = textColor;
  ctx.textBaseline = 'middle';

  // Show the appropriate reactive equivalent model for the measured DUT.
  if (measurementOL) {
    ctx.fillText('Cs/Ls', leftLabelX, row1Y);
    ctx.fillText('--', leftValueX, row1Y);
    ctx.fillText('Cp/Lp', leftLabelX, row2Y);
    ctx.fillText('--', leftValueX, row2Y);
  }
  else if (message.reactance < 0.0) {
    ctx.fillText('Cs', leftLabelX, row1Y);
    ctx.fillText(
      formatEngineering(message.seriesCapacitance, 'F'),
      leftValueX,
      row1Y
    );

    ctx.fillText('Cp', leftLabelX, row2Y);
    ctx.fillText(
      formatEngineering(message.parallelCapacitance, 'F'),
      leftValueX,
      row2Y
    );
  }
  else if (message.reactance > 0.0) {
    ctx.fillText('Ls', leftLabelX, row1Y);
    ctx.fillText(
      formatEngineering(message.seriesInductance, 'H'),
      leftValueX,
      row1Y
    );

    ctx.fillText('Lp', leftLabelX, row2Y);
    ctx.fillText(
      formatEngineering(message.parallelInductance, 'H'),
      leftValueX,
      row2Y
    );
  }
  else {
    ctx.fillText('Cs/Ls', leftLabelX, row1Y);
    ctx.fillText('--', leftValueX, row1Y);
    ctx.fillText('Cp/Lp', leftLabelX, row2Y);
    ctx.fillText('--', leftValueX, row2Y);
  }

  ctx.fillText('Rs', rightLabelX, row1Y);
  ctx.fillText(
    measurementOL ? '--' :
      formatEngineering(message.seriesResistance, 'Ohm'),
    rightValueX,
    row1Y
  );

  ctx.fillText('Rp', rightLabelX, row2Y);
  ctx.fillText(
    measurementOL ? '--' :
      formatEngineering(message.parallelResistance, 'Ohm'),
    rightValueX,
    row2Y
  );

  ctx.fillText('Q', leftLabelX, row3Y);
  ctx.fillText(
    measurementOL ? '--' : message.q.toFixed(3),
    leftValueX,
    row3Y
  );

  ctx.fillText('D', rightLabelX, row3Y);
  ctx.fillText(
    measurementOL ? '--' : message.dissipation.toFixed(4),
    rightValueX,
    row3Y
  );

  //
  // Fundamental complex impedance.
  //
  // Keep the complex-impedance rows readable without spreading the block.
  var impedanceRow1Y = impedanceY + 4;
  var impedanceRow2Y = impedanceRow1Y + 12;

  ctx.fillText('|Z|', leftLabelX, impedanceRow1Y);
  ctx.fillText(
    measurementOL ? '--' : formatEngineering(message.impedance, 'Ohm'),
    leftValueX,
    impedanceRow1Y
  );

  ctx.fillText('Phase', rightLabelX, impedanceRow1Y);
  ctx.fillText(
    measurementOL ? '--' : message.phase.toFixed(2) + ' deg',
    rightValueX,
    impedanceRow1Y
  );

  ctx.fillText('R', leftLabelX, impedanceRow2Y);
  ctx.fillText(
    measurementOL ? '--' : formatEngineering(message.resistance, 'Ohm'),
    leftValueX,
    impedanceRow2Y
  );

  ctx.fillText('X', rightLabelX, impedanceRow2Y);
  ctx.fillText(
    measurementOL ? '--' : formatEngineering(message.reactance, 'Ohm'),
    rightValueX,
    impedanceRow2Y
  );


  //
  // Measurement operating state.
  //
// Keep the operating-state rows together with clear vertical separation.
  var contextRow1Y = contextY + 4;
  var contextRow2Y = contextRow1Y + 12;

  ctx.fillText('FREQ:', 16, contextRow1Y);
  ctx.fillText(formatLCRFrequency(message.frequency), 70, contextRow1Y);

  ctx.fillText('Rref:', 176, contextRow1Y);
  ctx.fillText(
    formatEngineering(message.feedbackResistance, 'Ohm'),
    224,
    contextRow1Y
  );

  var gainLabels = [
    '1x',
    '5x',
    '25x',
    '101x'
  ];

  var gainLabels = [
    '1x',
    '5x',
    '25x',
    '101x'
  ];

  // Display the nominal PGA selections from the retained UI-state enums.
  // Measurement messages contain calibrated/effective gain values instead.
  var voltageGain = '?';
  var currentGain = '?';

  if (lcrUIState !== null) {
    voltageGain =
      gainLabels[lcrUIState.voltagePgaGain] || '?';

    currentGain =
      gainLabels[lcrUIState.currentPgaGain] || '?';
  }

  ctx.fillText('V PGA:', 16, contextRow2Y);
  ctx.fillText(voltageGain, 70, contextRow2Y);

  ctx.fillText('I PGA:', 176, contextRow2Y);
  ctx.fillText(currentGain, 224, contextRow2Y);


  //
  // Measure soft keys. These use the same four equal-width regions as the
  // physical footer so browser touches map directly to TFT controls.
  //

  // Auto ranging owns the TIA feedback selection, so identify the Range
  // control as automatic just as the physical TFT does.
  var rangeLabel =
  (lcrUIState !== null && lcrUIState.autoRange)
    ? 'Rref (Auto)'
    : 'Rref';

  var softKeys = [
    'Freq',
    rangeLabel,
    message.state === 0 ? 'LIVE' : 'HOLD',
    'More'
  ];

  var softKeyW = width / softKeys.length;

  ctx.strokeStyle = gridColor;
  ctx.beginPath();
  ctx.moveTo(0, footerY);
  ctx.lineTo(width, footerY);
  ctx.stroke();

  ctx.font = '12px monospace';

  for (var i = 0; i < softKeys.length; i++) {
    if (softKeys[i] === 'LIVE') {
      ctx.fillStyle = '#00ff00';
    }
    else if (softKeys[i] === 'HOLD') {
      ctx.fillStyle = '#ff3030';
    }
    else {
      ctx.fillStyle = textColor;
    }

    // The Auto range label is longer than the other soft-key labels.
    // Reduce only this label slightly so it remains inside its button.
    if (softKeys[i] === 'Rref (Auto)')
      ctx.font = '10px monospace';
    else
      ctx.font = '12px monospace';

    drawLCRCenteredText(
      ctx,
      softKeys[i],
      i * softKeyW,
      footerY + footerH / 2,
      softKeyW
    );

    if (i < softKeys.length - 1) {
      ctx.strokeStyle = gridColor;
      ctx.beginPath();
      ctx.moveTo((i + 1) * softKeyW, footerY + 3);
      ctx.lineTo((i + 1) * softKeyW, height - 3);
      ctx.stroke();
    }
  }
}


// Draw the Sweep Setup screen using the same geometry as the TFT.
function drawLCRSweepSetupCanvas(message) {
  var canvas = document.getElementById('lcr-canvas');
  var ctx = canvas.getContext('2d');

  var content = {
    x: 0,
    y: 33,
    w: 320,
    h: 179
  };

  var footer = {
    x: 0,
    y: 212,
    w: 320,
    h: 28
  };

  var verticalPadding = 8;
  var rowsY = content.y + verticalPadding;
  var rowsH = content.h - verticalPadding * 2;

  var rowH = Math.floor(rowsH / 6);
  var leftX = content.x + Math.floor(content.w * 10 / 100);
  var valueX = content.x + Math.floor(content.w * 55 / 100);

  //
  // Clear the content and footer.
  //
  ctx.fillStyle = '#000000';
  ctx.fillRect(content.x, content.y, content.w, content.h);
  ctx.fillRect(footer.x, footer.y, footer.w, footer.h);

  // Draw the common header with Sweep as the active tab.
  drawLCRHeaderAndTabs(ctx, 1);

  ctx.fillStyle = '#ffffff';
  ctx.font = '14px monospace';
  ctx.textAlign = 'left';
  ctx.textBaseline = 'middle';

  //
  // Match calculateSweepLayout(). The final row consumes the remainder.
  //
  var rows = [];

  for (var i = 0; i < 6; i++) {
    var y = rowsY + i * rowH;
    var h = i === 5 ? rowsH - rowH * i : rowH;

    rows.push({
      x: content.x,
      y: y,
      w: content.w,
      h: h
    });
  }

  //
  // Start frequency.
  //
  ctx.fillText('Start', leftX, rows[0].y + rows[0].h / 2);
  ctx.fillText(
    formatLCRFrequency(message.sweepStartFrequency),
    valueX,
    rows[0].y + rows[0].h / 2
  );

  //
  // Stop frequency.
  //
  ctx.fillText('Stop', leftX, rows[1].y + rows[1].h / 2);
  ctx.fillText(
    formatLCRFrequency(message.sweepStopFrequency),
    valueX,
    rows[1].y + rows[1].h / 2
  );

  //
  // Sweep mode.
  //
  ctx.fillText('Mode', leftX, rows[2].y + rows[2].h / 2);
  ctx.fillText(
    message.sweepMode === 0 ? 'Linear' : 'Log',
    valueX,
    rows[2].y + rows[2].h / 2
  );

  //
  // Linear step or logarithmic density.
  //
  if (message.sweepMode === 0) {
    ctx.fillText('Step', leftX, rows[3].y + rows[3].h / 2);
    ctx.fillText(
      formatLCRFrequency(message.sweepStepFrequency),
      valueX,
      rows[3].y + rows[3].h / 2
    );
  } else {
    ctx.fillText('Points/Dec', leftX, rows[3].y + rows[3].h / 2);
    ctx.fillText(
      String(message.sweepPointsPerDecade),
      valueX,
      rows[3].y + rows[3].h / 2
    );
  }

  //
  // TIA feedback range.
  //
  ctx.fillText(
    message.autoRange ? 'RRef (Auto)' : 'RRef (Manual)',
    leftX,
    rows[4].y + rows[4].h / 2
  );

  ctx.fillText(
    formatLCRRange(message.feedbackResistance),
    valueX,
    rows[4].y + rows[4].h / 2
  );

  //
  // Derived measurement count.
  //
  ctx.fillText('Measurements', leftX, rows[5].y + rows[5].h / 2);
  ctx.fillText(
    String(message.sweepMeasurementCount),
    valueX,
    rows[5].y + rows[5].h / 2
  );

  //
  // Sweep action footer.
  //
  ctx.strokeStyle = '#ffffff';
  ctx.lineWidth = 1;
  ctx.strokeRect(footer.x, footer.y, footer.w, footer.h);

  ctx.textAlign = 'center';
  ctx.fillText(
    'Sweep',
    footer.x + footer.w / 2,
    footer.y + footer.h / 2
  );

  ctx.textAlign = 'left';
}


// Draw the Sweep Running screen using the same geometry as the TFT.
function drawLCRSweepRunningCanvas(progress) {
  var canvas = document.getElementById('lcr-canvas');
  var ctx = canvas.getContext('2d');

  var content = {
    x: 0,
    y: 33,
    w: 320,
    h: 179
  };

  var footer = {
    x: 0,
    y: 212,
    w: 320,
    h: 28
  };

  var progressBar = {
    x: 32,
    y: 89,
    w: 256,
    h: 19
  };

  // Clear the dynamic content and footer.
  ctx.fillStyle = '#000000';
  ctx.fillRect(content.x, content.y, content.w, content.h);
  ctx.fillRect(footer.x, footer.y, footer.w, footer.h);

  // Draw the common header with Sweep as the active tab.
  drawLCRHeaderAndTabs(ctx, 1);
 
  ctx.fillStyle = '#ffffff';
  ctx.strokeStyle = '#ffffff';
  ctx.font = '14px monospace';
  ctx.textAlign = 'center';
  ctx.textBaseline = 'middle';
  ctx.lineWidth = 1;

  // Running-state title.
  ctx.fillText('Running Sweep', 160, 61);

  // Progress-bar outline.
  ctx.strokeRect(
    progressBar.x,
    progressBar.y,
    progressBar.w,
    progressBar.h
  );

  // Fill the completed portion of the progress bar.
  var innerW = progressBar.w - 2;
  var fillW = 0;

  if (progress.totalPoints > 0) {
    fillW = Math.floor(
      innerW * progress.currentPoint / progress.totalPoints
    );
  }

  if (fillW > 0) {
    ctx.fillStyle = '#00ffff';
    ctx.fillRect(
      progressBar.x + 1,
      progressBar.y + 1,
      fillW,
      progressBar.h - 2
    );
  }

  ctx.fillStyle = '#ffffff';

  // Display completed and total Sweep points.
  ctx.fillText(
    progress.currentPoint + ' / ' + progress.totalPoints,
    160,
    120
  );

  // Display the frequency of the most recently completed point.
  ctx.fillText(
    'Current: ' + formatLCRFrequency(progress.currentFrequency),
    160,
    140
  );

  // Match the TFT estimated-remaining-time calculation.
  var remainingMs = 0;

  if (progress.currentPoint > 0 &&
      progress.currentPoint < progress.totalPoints) {

    var averagePointMs =
      Math.floor(progress.elapsedMs / progress.currentPoint);

    remainingMs =
      averagePointMs * (progress.totalPoints - progress.currentPoint);
  }

  var remainingText = 'Remaining: --';

  if (progress.currentPoint > 0) {
    remainingText =
      'Remaining: ' + (remainingMs / 1000).toFixed(1) + ' s';
  }

  ctx.fillText(remainingText, 160, 160);

  // Match the TFT separator above the Cancel footer.
  ctx.strokeStyle = '#555555';
  ctx.beginPath();
  ctx.moveTo(footer.x, footer.y);
  ctx.lineTo(footer.x + footer.w, footer.y);
  ctx.stroke();

  // Cancel occupies the complete footer touch region.
  ctx.fillStyle = '#ffffff';
  ctx.fillText('Cancel', 160, footer.y + footer.h / 2);

  ctx.textAlign = 'left';
}


// Return the stored Sweep value associated with one Results plot type.
function getLCRSweepResultValue(point, plotType) {
  switch (plotType) {
    case 1:
      return point.phase;

    case 2:
      return point.resistance;

    case 3:
      return point.reactance;

    case 4:
      return point.seriesResistance;

    case 5:
      return point.parallelResistance;

    case 6:
      return point.q;

    case 7:
      return point.dissipation;

    case 8:
      return point.seriesCapacitance;

    case 9:
      return point.parallelCapacitance;

    case 10:
      return point.seriesInductance;

    case 11:
      return point.parallelInductance;

    case 0:
    default:
      return point.impedance;
  }
}


// Return the label, engineering divisor, and unit for a Results plot.
function getLCRSweepPlotInfo(plotType, minimum, maximum) {
  var labels = [
    '|Z|', 'Phase', 'R', 'X',
    'Rs', 'Rp', 'Q', 'D',
    'Cs', 'Cp', 'Ls', 'Lp'
  ];

  var largest = Math.max(Math.abs(minimum), Math.abs(maximum));
  var info = {
    label: labels[plotType] || '|Z|',
    divisor: 1,
    unit: 'Ohm'
  };

  // Series and parallel capacitance use the same engineering units.
  if (plotType === 8 || plotType === 9) {
    if (largest < 1e-9) {
      info.divisor = 1e-12;
      info.unit = 'pF';
    }
    else if (largest < 1e-6) {
      info.divisor = 1e-9;
      info.unit = 'nF';
    }
    else if (largest < 1e-3) {
      info.divisor = 1e-6;
      info.unit = 'uF';
    }
    else {
      info.unit = 'F';
    }

    return info;
  }

  // Series and parallel inductance use the same engineering units.
  if (plotType === 10 || plotType === 11) {
    if (largest < 1e-6) {
      info.divisor = 1e-9;
      info.unit = 'nH';
    }
    else if (largest < 1e-3) {
      info.divisor = 1e-6;
      info.unit = 'uH';
    }
    else if (largest < 1) {
      info.divisor = 1e-3;
      info.unit = 'mH';
    }
    else {
      info.unit = 'H';
    }

    return info;
  }

  // Phase, Q, and D do not use engineering prefixes.
  if (plotType === 1) {
    info.unit = 'deg';
    return info;
  }

  if (plotType === 6 || plotType === 7) {
    info.unit = '';
    return info;
  }

  // Impedance and resistance quantities use Ohm engineering prefixes.
  if (largest >= 1e6) {
    info.divisor = 1e6;
    info.unit = 'MOhm';
  }
  else if (largest >= 1e3) {
    info.divisor = 1e3;
    info.unit = 'kOhm';
  }

  return info;
}


// Format Sweep-axis values using the same precision rules as the TFT.
function formatLCRSweepAxisNumber(value) {
  var magnitude = Math.abs(value);

  if (magnitude >= 100)
    return value.toFixed(0);

  if (magnitude >= 10)
    return value.toFixed(1);

  return value.toFixed(2);
}


// Draw completed Sweep results using the same geometry and scaling as the TFT.
function drawLCRSweepResultsCanvas(message) {
  var canvas = document.getElementById('lcr-canvas');

  if (!canvas || !canvas.getContext)
    return;

  var ctx = canvas.getContext('2d');

  const width = 320;
  const content = { x: 0, y: 33, w: 320, h: 179 };
  const footer = { x: 0, y: 212, w: 320, h: 28 };

  const textColor = '#e8f6ff';
  const gridColor = '#606060';
  // Match the TFT HIGHCOLOR used for the Sweep trace.
  const highlightColor = '#00ffff';
  const backgroundColor = '#000000';

  // Calculate the same Results geometry used by the TFT.
  const controlH = Math.floor(content.h * 15 / 100);
  const plotLeft = Math.floor(content.w * 16 / 100);
  const plotRight = Math.floor(content.w * 5 / 100);
  const plotTop = Math.floor(content.h * 8 / 100);
  const plotBottom = Math.floor(content.h * 12 / 100);

  const plotAreaY = content.y + controlH;
  const plotAreaH = content.h - controlH;

  const plot = {
    x: content.x + plotLeft,
    y: plotAreaY + plotTop,
    w: content.w - plotLeft - plotRight,
    h: plotAreaH - plotTop - plotBottom
  };

  // Clear the previous screen contents.
  ctx.fillStyle = backgroundColor;
  ctx.fillRect(content.x, content.y, content.w, content.h);
  ctx.fillRect(footer.x, footer.y, footer.w, footer.h);

  drawLCRHeaderAndTabs(ctx, 1);

  // Draw the Results plot-selection strip.
  ctx.strokeStyle = gridColor;
  ctx.strokeRect(content.x, content.y, content.w, controlH);

  var plotType = message.sweepPlotType || 0;
  var plotLabels = [
    '|Z|', 'Phase', 'R', 'X',
    'Rs', 'Rp', 'Q', 'D',
    'Cs', 'Cp', 'Ls', 'Lp'
  ];

  ctx.fillStyle = textColor;
  ctx.font = '12px monospace';
  ctx.textAlign = 'left';
  ctx.textBaseline = 'middle';

  // Draw the selector down-arrow.
  var arrowX = content.x + content.w - 12;
  var arrowY = content.y + controlH / 2 - 1;

  ctx.beginPath();
  ctx.moveTo(arrowX - 3, arrowY - 2);
  ctx.lineTo(arrowX, arrowY + 1);
  ctx.lineTo(arrowX + 3, arrowY - 2);
  ctx.stroke();

  // Draw the plot boundary and horizontal midpoint.
  ctx.strokeStyle = gridColor;
  ctx.strokeRect(plot.x, plot.y, plot.w, plot.h);

  ctx.beginPath();
  ctx.moveTo(plot.x + 1, plot.y + Math.floor(plot.h / 2));
  ctx.lineTo(plot.x + plot.w - 1, plot.y + Math.floor(plot.h / 2));
  ctx.stroke();

  if (lcrSweepResults.length > 0) {
    var minimum = null;
    var maximum = null;

    // Determine the range from valid retained points.
    for (var i = 0; i < lcrSweepResults.length; i++) {
      var point = lcrSweepResults[i];

      if (!point || !point.valid)
        continue;

      var value = getLCRSweepResultValue(point, plotType);

      if (minimum === null || value < minimum)
        minimum = value;

      if (maximum === null || value > maximum)
        maximum = value;
    }

    if (minimum !== null && maximum !== null) {
      // Expand a constant range using the same rule as the TFT.
      if (maximum - minimum <= 0) {
        var constantPadding = Math.abs(maximum) * 0.05;

        if (constantPadding < 0.01)
          constantPadding = 0.01;

        minimum -= constantPadding;
        maximum += constantPadding;
      }

      // Add the TFT's normal 8-percent plot padding.
      var span = maximum - minimum;
      var padding = span * 0.08;

      minimum -= padding;
      maximum += padding;

      // Match the TFT by keeping derived magnitude-only quantities non-negative.
      if ((plotType === 0 ||
           plotType === 4 || plotType === 5 ||
           plotType === 6 || plotType === 7 ||
           plotType === 8 || plotType === 9 ||
           plotType === 10 || plotType === 11) &&
          minimum < 0) {

        minimum = 0;
      }

      var info = getLCRSweepPlotInfo(plotType, minimum, maximum);

      // Match the TFT status strip when a Sweep point is selected.
      var controlLabel = 'Plot: ' + plotLabels[plotType];

      if (message.sweepCursorActive &&
          message.sweepCursorIndex < lcrSweepResults.length) {

        var selectedPoint = lcrSweepResults[message.sweepCursorIndex];

        if (selectedPoint) {
          var frequencyText = formatLCRFrequency(selectedPoint.frequency);
          var valueText = 'NO DATA';

          if (selectedPoint.valid) {
            var selectedValue =
              getLCRSweepResultValue(selectedPoint, plotType);

            valueText =
              formatLCRSweepAxisNumber(selectedValue / info.divisor) +
              info.unit;
          }

          controlLabel =
            plotLabels[plotType] + '   ' +
            frequencyText + '   ' +
            valueText;
        }
      }

      // Draw the plot name or selected-point status in the control strip.
      ctx.fillStyle = textColor;
      ctx.font = '12px monospace';
      ctx.textAlign = 'left';
      ctx.textBaseline = 'middle';

      ctx.fillText(
        controlLabel,
        content.x + 8,
        content.y + controlH / 2
      );

      var midpoint = (minimum + maximum) / 2;

      // Draw the common Y-axis engineering unit.
      if (info.unit.length > 0) {
        ctx.fillStyle = textColor;
        ctx.textBaseline = 'alphabetic';
        ctx.fillText('(' + info.unit + ')', plot.x, plot.y - 2);
      }

      // Draw maximum, midpoint, and minimum Y labels.
      ctx.textAlign = 'right';
      ctx.textBaseline = 'middle';

      ctx.fillText(
        formatLCRSweepAxisNumber(maximum / info.divisor),
        plot.x - 3,
        plot.y + 4
      );

      ctx.fillText(
        formatLCRSweepAxisNumber(midpoint / info.divisor),
        plot.x - 3,
        plot.y + plot.h / 2
      );

      ctx.fillText(
        formatLCRSweepAxisNumber(minimum / info.divisor),
        plot.x - 3,
        plot.y + plot.h - 4
      );

      var start = message.sweepStartFrequency;
      var stop = message.sweepStopFrequency;

      // Convert a Sweep frequency into the same X coordinate as the TFT.
      var calculateX = function(frequency) {
        var position;

        if (message.sweepMode === 1) {
          var logStart = Math.log10(start);
          var logStop = Math.log10(stop);

          position =
            (Math.log10(frequency) - logStart) / (logStop - logStart);
        }
        else {
          position = (frequency - start) / (stop - start);
        }

        position = Math.max(0, Math.min(1, position));

        return plot.x + position * (plot.w - 1);
      };

      // Draw logarithmic major and minor grid divisions to match the TFT.
      if (message.sweepMode === 1) {
        const minorGridColor = '#282828';

        // Begin with the power of ten at or below the Sweep start.
        var decade = 1;

        while (decade <= start / 10)
          decade *= 10;

        while (decade <= stop) {
          // Draw minor divisions at 2 through 9 times the current decade.
          for (var multiplier = 2; multiplier <= 9; multiplier++) {
            var frequency = decade * multiplier;

            if (frequency <= start || frequency >= stop)
              continue;

            var minorX = calculateX(frequency);

            ctx.strokeStyle = minorGridColor;
            ctx.beginPath();
            ctx.moveTo(minorX, plot.y + 1);
            ctx.lineTo(minorX, plot.y + plot.h - 1);
            ctx.stroke();
          }

          // Draw the major decade line.
          if (decade > start && decade < stop) {
            var decadeX = calculateX(decade);

            ctx.strokeStyle = gridColor;
            ctx.beginPath();
            ctx.moveTo(decadeX, plot.y + 1);
            ctx.lineTo(decadeX, plot.y + plot.h - 1);
            ctx.stroke();
          }

          // Label every major decade contained within the Sweep range.
          if (decade >= start && decade <= stop) {
            var frequencyLabel;

            if (decade >= 1000000)
              frequencyLabel = (decade / 1000000) + 'M';
            else if (decade >= 1000)
              frequencyLabel = (decade / 1000) + 'k';
            else
              frequencyLabel = decade.toString();

            var labelX = calculateX(decade);

            ctx.fillStyle = textColor;
            ctx.textAlign = 'center';
            ctx.textBaseline = 'top';

            ctx.fillText(
              frequencyLabel,
              labelX,
              plot.y + plot.h + 4
            );
          }

          decade *= 10;
        }
      }
      else {
        // Linear sweeps use a vertical midpoint reference.
        ctx.strokeStyle = gridColor;
        ctx.beginPath();
        ctx.moveTo(plot.x + plot.w / 2, plot.y + 1);
        ctx.lineTo(plot.x + plot.w / 2, plot.y + plot.h - 1);
        ctx.stroke();
      }

      // Draw valid points as one connected trace.
      ctx.strokeStyle = highlightColor;
      ctx.fillStyle = highlightColor;

      var previousValid = false;
      var previousX = 0;
      var previousY = 0;

      for (var i = 0; i < lcrSweepResults.length; i++) {
        var point = lcrSweepResults[i];

        if (!point)
          continue;

        var x = calculateX(point.frequency);

        // Mark failed acquisitions and break the connected trace.
        if (!point.valid) {
          ctx.strokeStyle = '#ff0000';
          ctx.beginPath();
          ctx.moveTo(x, plot.y + plot.h - 5);
          ctx.lineTo(x, plot.y + plot.h - 1);
          ctx.stroke();

          ctx.strokeStyle = highlightColor;
          previousValid = false;
          continue;
        }

        var value = getLCRSweepResultValue(point, plotType);
        var position = (value - minimum) / (maximum - minimum);

        position = Math.max(0, Math.min(1, position));

        var y = plot.y + plot.h - 1 -
          position * (plot.h - 1);

        // Make every individual valid measurement visible.
        ctx.fillRect(Math.round(x), Math.round(y), 1, 1);

        if (previousValid) {
          ctx.beginPath();
          ctx.moveTo(previousX, previousY);
          ctx.lineTo(x, y);
          ctx.stroke();
        }

        previousX = x;
        previousY = y;
        previousValid = true;
      }

      // Draw the TFT-style vertical inspection cursor at the selected point.
      if (message.sweepCursorActive &&
          message.sweepCursorIndex < lcrSweepResults.length) {

        var cursorPoint = lcrSweepResults[message.sweepCursorIndex];

        if (cursorPoint) {
          var cursorX = calculateX(cursorPoint.frequency);

          ctx.strokeStyle = textColor;
          ctx.beginPath();
          ctx.moveTo(cursorX, plot.y + 1);
          ctx.lineTo(cursorX, plot.y + plot.h - 1);
          ctx.stroke();
        }
      }
    }
  }

  // Draw the Results footer.
  ctx.strokeStyle = gridColor;
  ctx.beginPath();
  ctx.moveTo(0, footer.y);
  ctx.lineTo(width, footer.y);
  ctx.moveTo(width / 2, footer.y + 3);
  ctx.lineTo(width / 2, footer.y + footer.h - 3);
  ctx.stroke();

  ctx.fillStyle = textColor;
  ctx.font = '12px monospace';
  ctx.textAlign = 'center';
  ctx.textBaseline = 'middle';

  ctx.fillText('Setup', 80, footer.y + footer.h / 2);
  ctx.fillText('Sweep', 240, footer.y + footer.h / 2);

  ctx.textAlign = 'left';
}


// Draw a modal LCR preset selector using the same geometry as the TFT.
function drawLCRSelector( title,
                          presets,
                          selectedValue,
                          isEnabled,
                          exitLabel
                        ) {
  var canvas = document.getElementById('lcr-canvas');
  var ctx = canvas.getContext('2d');

  // Most selectors retain Cancel. Menus with immediate changes can request
  // Exit instead.
  if (exitLabel === undefined)
    exitLabel = 'Cancel';

  //
  // Match the headerless TFT selector area below the 33-pixel tab bar.
  //
  var selector = {
    x: 0,
    y: 33,
    w: 320,
    h: 207
  };

  //
  // Match the LCR_SELECTOR_* constants in LCR.ino.
  //
  var marginXPercent = 6;
  var gapXPercent = 4;
  var gapYPercent = 6;
  var topPercent = 22;
  var bottomGapPercent = 6;
  var buttonHeightPercent = 13;
  var cancelWidthPercent = 35;
  var cancelHeightPercent = 16;
  var cancelBottomPercent = 5;

  //
  // Match calculateSelectorLayout().
  //
  var cancelW =
    Math.floor(selector.w * cancelWidthPercent / 100);

  var cancelH =
    Math.floor(selector.h * cancelHeightPercent / 100);

  var cancelX =
    selector.x +
    Math.floor((selector.w - cancelW) / 2);

  var cancelY =
    selector.y +
    selector.h -
    cancelH -
    Math.floor(selector.h * cancelBottomPercent / 100);

  //
  // Match calculateSelectorButtonGrid().
  //
  var count = presets.length;
  var columns;

  // Match the TFT selector layout, including the 12-choice Sweep selector.
  if (count <= 3)
    columns = count;
  else if (count === 4)
    columns = 2;
  else if (count <= 9)
    columns = 3;
  else
    columns = 4;

  var rows = Math.floor((count + columns - 1) / columns);

  var marginX =
    Math.floor(selector.w * marginXPercent / 100);

  var gapX =
    Math.floor(selector.w * gapXPercent / 100);

  var gapY =
    Math.floor(selector.h * gapYPercent / 100);

  var gridTop =
    selector.y +
    Math.floor(selector.h * topPercent / 100);

  var gridBottom =
    cancelY -
    Math.floor(selector.h * bottomGapPercent / 100);

  var availableGridH =
    gridBottom - gridTop;

  var buttonW =
    Math.floor(
      (
        selector.w -
        marginX * 2 -
        gapX * (columns - 1)
      ) / columns
    );

  //
  // Firmware uses display.height(), not selector.h, for this limit.
  //
  var maxButtonH =
    Math.floor(240 * buttonHeightPercent / 100);

  var buttonH =
    Math.floor(
      (
        availableGridH -
        gapY * (rows - 1)
      ) / rows
    );

  buttonH = Math.min(buttonH, maxButtonH);

  var actualGridH =
    rows * buttonH +
    (rows - 1) * gapY;

  var centeredGridTop =
    gridTop +
    Math.floor((availableGridH - actualGridH) / 2);

  //
  // Clear the complete selector area.
  //
  ctx.fillStyle = '#000000';
  ctx.fillRect(
    selector.x,
    selector.y,
    selector.w,
    selector.h
  );

  //
  // Selector title.
  //
  ctx.fillStyle = '#ffffff';
  ctx.font = '14px monospace';
  ctx.textAlign = 'center';
  ctx.textBaseline = 'middle';

  ctx.fillText(
    title,
    selector.x + selector.w / 2,
    selector.y + 18
  );

  //
  // Draw preset buttons using the TFT row-centering algorithm.
  //
  for (var i = 0; i < count; i++) {
    var row = Math.floor(i / columns);
    var column = i % columns;

    var itemsInRow =
      Math.min(
        columns,
        count - row * columns
      );

    var rowWidth =
      itemsInRow * buttonW +
      (itemsInRow - 1) * gapX;

    var rowX = selector.x + Math.floor((selector.w - rowWidth) / 2);

    var x = rowX + column * (buttonW + gapX);

    var y = centeredGridTop + row * (buttonH + gapY);

    var selected = selectedValue === presets[i].value;
    var enabled = !isEnabled || isEnabled(presets[i].value);

    var color;

    if (!enabled)
      color = '#555555';
    else if (selected)
      color = '#00ffff';
    else
      color = '#ffffff';

    ctx.strokeStyle = color;
    ctx.fillStyle = color;
    ctx.lineWidth = selected && enabled ? 2 : 1;

    ctx.strokeRect( x, y, buttonW, buttonH);

    // Longer gain-status labels need a smaller font to fit the three-column
    // More menu without changing the normal selector-button appearance.
    if (presets[i].label.indexOf('I-Gain:') === 0 ||
        presets[i].label.indexOf('V-Gain:') === 0) {
      ctx.font = '10px monospace';
    } else {
      ctx.font = '12px monospace';
    }

    ctx.fillText( presets[i].label, x + buttonW / 2, y + buttonH / 2);
  }

  //
  // Selector exit button.
  //
  ctx.strokeStyle = '#ffffff';
  ctx.fillStyle = '#ffffff';
  ctx.lineWidth = 1;

  ctx.strokeRect(
    cancelX,
    cancelY,
    cancelW,
    cancelH
  );

  ctx.fillText(
    exitLabel,
    cancelX + cancelW / 2,
    cancelY + cancelH / 2
  );

  ctx.textAlign = 'left';
}


// Draw the shared frequency selector for the active frequency target.
function drawLCRFrequencySelector(message) {
  var presets = [
    { label: '100 Hz',  value: 100 },
    { label: '1 kHz',   value: 1000 },
    { label: '5 kHz',   value: 5000 },
    { label: '10 kHz',  value: 10000 },
    { label: '20 kHz',  value: 20000 },
    { label: '50 kHz',  value: 50000 },
    { label: '100 kHz', value: 100000 },
    { label: '110 kHz', value: 110000 }
  ];

  var selectedFrequency = message.measureFrequency;

  if (message.frequencyTarget === 1)
    selectedFrequency = message.sweepStartFrequency;
  else if (message.frequencyTarget === 2)
    selectedFrequency = message.sweepStopFrequency;

  var isEnabled = function(frequency) {
    if (message.frequencyTarget === 1)
      return frequency < message.sweepStopFrequency;

    if (message.frequencyTarget === 2)
      return frequency > message.sweepStartFrequency;

    return true;
  };

  drawLCRSelector(
    'Select Frequency',
    presets,
    selectedFrequency,
    isEnabled
  );
}


// Draw the TIA feedback-range selector.
// These values mirror the feedback ranges currently validated on the
// physical instrument during Kelvin hardware bring-up.
function drawLCRFeedbackSelector(message) {
  var presets = [
    { label: '100 Ohm', value: 100 },
    { label: '1 kOhm', value: 1000 },
    { label: '10 kOhm', value: 10000 },
    { label: '100 kOhm', value: 100000 }
  ];

  drawLCRSelector(
    'Select Range',
    presets,
    getLCRRangePresetValue(message.feedbackResistance)
  );
}


// Draw the Sweep mode selector.
function drawLCRSweepModeSelector(message) {
  var presets = [
    { label: 'Linear', value: 0 },
    { label: 'Log',    value: 1 }
  ];

  drawLCRSelector(
    'Select Sweep Mode',
    presets,
    message.sweepMode
  );
}


// Draw the linear Sweep-step selector.
function drawLCRSweepStepSelector(message) {
  var presets = [
    { label: '100 Hz', value: 100 },
    { label: '1 kHz',  value: 1000 },
    { label: '10 kHz', value: 10000 }
  ];

  drawLCRSelector(
    'Select Sweep Step',
    presets,
    message.sweepStepFrequency
  );
}


// Draw the logarithmic Sweep-density selector.
function drawLCRSweepDensitySelector(message) {
  var presets = [
    { label: '10', value: 10 },
    { label: '20', value: 20 },
    { label: '50', value: 50 }
  ];

  drawLCRSelector(
    'Select Points/Decade',
    presets,
    message.sweepPointsPerDecade
  );
}


// Draw the Sweep Results quantity selector using the TFT plot-type IDs.
function drawLCRSweepPlotSelector(message) {
  var presets = [
    { label: '|Z|',   value: 0 },
    { label: 'Phase', value: 1 },
    { label: 'R',     value: 2 },
    { label: 'X',     value: 3 },

    { label: 'Rs',    value: 4 },
    { label: 'Rp',    value: 5 },
    { label: 'Q',     value: 6 },
    { label: 'D',     value: 7 },

    { label: 'Cs',    value: 8 },
    { label: 'Cp',    value: 9 },
    { label: 'Ls',    value: 10 },
    { label: 'Lp',    value: 11 }
  ];

  drawLCRSelector(
    'Select Plot',
    presets,
    message.sweepPlotType
  );
}


// Mirror the active NumberPad on the LCR browser front panel.
//
// NumberPad remains authoritative for editing and validation. This renderer
// uses the same 320x240 geometry so browser touches can be sent directly
// through the normal LCR/NumberPad touch path.
function drawLCRNumberPadCanvas(message) {
  var canvas = document.getElementById('lcr-canvas');

  if (!canvas || !canvas.getContext)
    return;

  var ctx = canvas.getContext('2d');

  const renderScale = 3;

  ctx.setTransform(renderScale, 0, 0, renderScale, 0, 0);

  //
  // Match NumberPad.ino geometry.
  //
  const margin = 6;

  const valueX = 6;
  const valueY = 23;
  const valueW = 308;
  const valueH = 31;

  const gridX = 6;
  const gridY = 60;

  const buttonW = 74;
  const buttonH = 34;
  const buttonGap = 4;

  const actionY = 220;
  const actionW = 152;
  const actionH = 20;

  const textColor = '#ffffff';
  const highColor = '#00ffff';

  ctx.fillStyle = '#000000';
  ctx.fillRect(0, 0, 320, 240);

  //
  // Title.
  //
  ctx.font = '10px monospace';
  ctx.textBaseline = 'middle';
  ctx.textAlign = 'center';
  ctx.fillStyle = textColor;

  ctx.fillText(
    message.numberPadTitle,
    160,
    10
  );

  //
  // Editable value field.
  //
  ctx.strokeStyle = textColor;
  ctx.lineWidth = 1;

  ctx.strokeRect(
    valueX,
    valueY,
    valueW,
    valueH
  );

  ctx.font = '20px monospace';
  ctx.fillStyle = highColor;
  ctx.textAlign = 'center';

  var valueText = message.numberPadValue;

  if (message.numberPadUnits &&
      message.numberPadUnits.length > 0) {
    valueText += ' ' + message.numberPadUnits;
  }

  ctx.fillText(
    valueText,
    valueX + valueW / 2,
    valueY + valueH / 2
  );

  //
  // Numeric/editing keypad.
  //
  var keys = [
    [ '7', '8', '9', '<' ],
    [ '4', '5', '6', 'C' ],
    [ '1', '2', '3', ''  ],
    [ '',  '0', '.', ''  ]
  ];

  ctx.font = '20px monospace';

  for (var row = 0; row < 4; row++) {
    for (var column = 0; column < 4; column++) {
      var label = keys[row][column];

      if (label.length === 0)
        continue;

      if (label === '.' &&
          !message.numberPadAllowDecimal) {
        continue;
      }

      var x =
        gridX +
        column * (buttonW + buttonGap);

      var y =
        gridY +
        row * (buttonH + buttonGap);

      ctx.strokeStyle = textColor;
      ctx.fillStyle = textColor;

      ctx.strokeRect(
        x,
        y,
        buttonW,
        buttonH
      );

      ctx.textAlign = 'center';

      ctx.fillText(
        label,
        x + buttonW / 2,
        y + buttonH / 2
      );
    }
  }

  //
  // Cancel.
  //
  ctx.strokeStyle = textColor;
  ctx.fillStyle = textColor;

  ctx.strokeRect(
    margin,
    actionY,
    actionW,
    actionH
  );

  ctx.textAlign = 'center';

  ctx.fillText(
    'Cancel',
    margin + actionW / 2,
    actionY + actionH / 2
  );

  //
  // OK.
  //
  ctx.strokeStyle = highColor;
  ctx.fillStyle = highColor;

  ctx.strokeRect(
    162,
    actionY,
    actionW,
    actionH
  );

  ctx.fillText(
    'OK',
    162 + actionW / 2,
    actionY + actionH / 2
  );

  ctx.textAlign = 'left';
}


// Draw the LCR Calibration tab using the same geometry and state conventions
// as the physical TFT front panel.
function drawLCRCalibrationCanvas(message) {
  var canvas = document.getElementById('lcr-canvas');

  if (!canvas || !canvas.getContext)
    return;

  var ctx = canvas.getContext('2d');

  // Render the 320x240 logical front panel at 3x physical resolution,
  // matching the other LCR browser screens.
  const renderScale = 3;

  ctx.setTransform(renderScale, 0, 0, renderScale, 0, 0);

  const contentX = 0;
  const contentY = 33;
  const calYOffset = 4;
  const calibrationCount = 14;

  //
  // Clear everything below the tabs. Save intentionally occupies part of
  // the generic footer, matching the TFT Calibration layout.
  //
  ctx.fillStyle = '#000000';
  ctx.fillRect(0, contentY, 320, 240 - contentY);

  drawLCRHeaderAndTabs(ctx, 2);

  ctx.font = '10px monospace';
  ctx.textBaseline = 'middle';

  //
  // Match getLCRCalibrationButton().
  //
  var buttons = [
    {
      x: contentX + 48,
      y: contentY + calYOffset + 134,
      w: 90,
      h: 25
    },
    {
      x: contentX + 220,
      y: contentY + calYOffset + 2,
      w: 92,
      h: 25
    },
    {
      x: contentX + 220,
      y: contentY + calYOffset + 59,
      w: 92,
      h: 25
    },
    {
      x: contentX + 220,
      y: contentY + calYOffset + 97,
      w: 92,
      h: 25
    },
    {
      x: contentX + 220,
      y: contentY + calYOffset + 135,
      w: 92,
      h: 25
    },
    {
      x: contentX + 8,
      y: contentY + calYOffset + 178,
      w: 92,
      h: 25
    }
  ];

  function drawButton(button, label, selected, enabled) {
    var color;

    if (enabled === false)
      color = '#808080';
    else if (selected)
      color = '#00ffff';
    else
      color = '#ffffff';

    ctx.strokeStyle = color;
    ctx.fillStyle = color;
    ctx.lineWidth = 1;

    ctx.strokeRect(
      button.x,
      button.y,
      button.w,
      button.h
    );

    ctx.textAlign = 'center';

    ctx.fillText(
      label,
      button.x + button.w / 2,
      button.y + button.h / 2
    );

    // Calibration labels and status fields are left aligned.
    ctx.textAlign = 'left';
  }

  function drawCaptureState(x, y, state, progress) {
    ctx.textAlign = 'left';

    if (state === 1) {
      ctx.fillStyle = '#00ffff';
      ctx.fillText(
        String(progress) + '/' + String(calibrationCount),
        x,
        y
      );
      return;
    }

    if (state === 2) {
      ctx.fillStyle = '#00ff00';
      ctx.fillText('OK', x, y);
      return;
    }

    if (state === 3) {
      ctx.fillStyle = '#ff0000';
      ctx.fillText('Error', x, y);
      return;
    }

    ctx.fillStyle = '#ffffff';
    ctx.fillText('---', x, y);
  }

  //
  // Voltage-PGA characterization.
  //
  ctx.fillStyle = '#ffffff';
  ctx.textAlign = 'left';

  ctx.fillText(
    'V-PGA Characterize',
    contentX + 8,
    contentY + calYOffset + 15
  );

  if (message.pgaCharacterizationActive) {
    ctx.fillStyle = '#00ffff';

    ctx.fillText(
      String(message.pgaCharacterizationProgress) +
        '/' + String(calibrationCount),
      contentX + 142,
      contentY + calYOffset + 15
    );
  }
  else if (message.pgaCharacterizationValid) {
    ctx.fillStyle = '#00ff00';

    ctx.fillText(
      'Ready',
      contentX + 142,
      contentY + calYOffset + 15
    );
  }
  else {
    ctx.fillStyle = '#ffffff';

    ctx.fillText(
      '---',
      contentX + 142,
      contentY + calYOffset + 15
    );
  }

  drawButton(
    buttons[1],
    message.pgaCharacterizationActive ? 'Cancel' : 'Capture',
    false,
    true
  );

  //
  // Calibration standards heading.
  //
  ctx.fillStyle = '#ffffff';
  ctx.textAlign = 'left';

  ctx.fillText(
    'Calibration Standards',
    contentX + 8,
    contentY + calYOffset + 51
  );

  //
  // OPEN.
  //
  ctx.fillText(
    'OPEN',
    contentX + 8,
    contentY + calYOffset + 72
  );

  drawCaptureState(
    contentX + 145,
    contentY + calYOffset + 72,
    message.calibrationOpenState,
    message.calibrationOpenProgress
  );

  drawButton(
    buttons[2],
    message.calibrationOpenState === 1 ? 'Cancel' : 'Capture',
    false,
    message.pgaCharacterizationValid
  );

  //
  // SHORT.
  //
  ctx.fillStyle = '#ffffff';

  ctx.fillText(
    'SHORT',
    contentX + 8,
    contentY + calYOffset + 110
  );

  drawCaptureState(
    contentX + 145,
    contentY + calYOffset + 110,
    message.calibrationShortState,
    message.calibrationShortProgress
  );

  drawButton(
    buttons[3],
    message.calibrationShortState === 1 ? 'Cancel' : 'Capture',
    false,
    message.pgaCharacterizationValid
  );

  //
  // LOAD and its editable standard value.
  //
  ctx.fillStyle = '#ffffff';

  ctx.fillText(
    'LOAD',
    contentX + 8,
    contentY + calYOffset + 148
  );

  var loadResistance = message.calibrationLoadResistance;
  var loadText;

  if (loadResistance >= 1000000.0) {
    loadText =
      (loadResistance * 1.0e-6).toFixed(3) + ' MOhm';
  }
  else if (loadResistance >= 1000.0) {
    loadText =
      (loadResistance * 1.0e-3).toFixed(3) + ' kOhm';
  }
  else {
    loadText =
      loadResistance.toFixed(2) + ' Ohm';
  }

  ctx.fillStyle = '#00ffff';

  ctx.fillText(
    loadText,
    contentX + 48,
    contentY + calYOffset + 148
  );

  drawCaptureState(
    contentX + 145,
    contentY + calYOffset + 148,
    message.calibrationLoadState,
    message.calibrationLoadProgress
  );

  drawButton(
    buttons[4],
    message.calibrationLoadState === 1 ? 'Cancel' : 'Capture',
    false,
    message.pgaCharacterizationValid
  );

  //
  // Save.
  //
  var ready =
    message.pgaCharacterizationValid &&
    message.calibrationOpenState === 2 &&
    message.calibrationShortState === 2 &&
    message.calibrationLoadState === 2;

  drawButton(
    buttons[5],
    message.runtimeCalibrationValid ? 'Saved' : 'Save',
    message.runtimeCalibrationValid,
    ready
  );

  ctx.textAlign = 'left';
}


// Draw the Measure More menu.
function drawLCRMoreSelector(message) {
  var gainLabels = [
    '1x',
    '5x',
    '25x',
    '101x'
  ];

  var currentGain =
    gainLabels[message.currentPgaGain] || '?';

  var voltageGain =
    gainLabels[message.voltagePgaGain] || '?';

  var presets = [
    { label: 'I-Gain: ' + currentGain, value: 0 },
    { label: 'V-Gain: ' + voltageGain, value: 1 },
    { label: 'Scope', value: 2 }
  ];

  // Each PGA control is independently enabled according to who currently
  // owns its gain selection. Current PGA remains manual-only for now.
  function isMorePresetEnabled(value) {
    switch (value) {
      case 0:  // I-Gain
        return true;

      case 1:  // V-Gain
        return !message.autoVoltagePga;

      case 2:  // Scope
        return true;
    }

    return true;
  }

  drawLCRSelector(
    'More',
    presets,
    -1,
    isMorePresetEnabled,
    'Exit'
  );
}


// Draw the shared current/voltage PGA gain selector.
function drawLCRPGASelector(message) {
  var presets = [
    { label: '1x',   value: 0 },
    { label: '5x',   value: 1 },
    { label: '25x',  value: 2 },
    { label: '101x', value: 3 }
  ];

  var currentTarget = 0;

  if (message.pgaTarget === 0)
    currentTarget = message.currentPgaGain;
  else
    currentTarget = message.voltagePgaGain;

  var title =
    message.pgaTarget === 0
      ? 'I-Gain'
      : 'V-Gain';

  drawLCRSelector(
    title,
    presets,
    currentTarget,
    null,
    'Exit'
  );
}


// Render the latest LCR measurement and select the virtual front-panel view.
function updateLCRMeasureView(message) {
  lcrMeasurement = message;
  //
  // LIVE measurements continue arriving while a selector is open. Retain the
  // data, but do not paint over the active front-panel selector.
  //
  if (lcrUIState === null || lcrUIState.uiState === 0)
    drawLCRMeasureCanvas(message);

  document.getElementById('scope-ui').style.display = 'none';
  document.getElementById('lcr-ui').style.display = 'block';
}


// Draw the LCR Settings tab using the same geometry and selection
// conventions as the physical TFT front panel.
function drawLCRSettingsCanvas(message) {
  var canvas = document.getElementById('lcr-canvas');

  if (!canvas || !canvas.getContext)
    return;

  var ctx = canvas.getContext('2d');

  var content = {
    x: 0,
    y: 33,
    w: 320,
    h: 179
  };

  var footer = {
    x: 0,
    y: 212,
    w: 320,
    h: 28
  };

  //
  // Clear the content and footer.
  //
  ctx.fillStyle = '#000000';
  ctx.fillRect(content.x, content.y, content.w, content.h);
  ctx.fillRect(footer.x, footer.y, footer.w, footer.h);

  // Draw the common header with Settings as the active tab.
  drawLCRHeaderAndTabs(ctx, 3);

  //
  // Match calculateSettingsLayout().
  //
  var rowH = Math.floor(content.h / 4);

  var rows = [];

  for (var i = 0; i < 4; i++) {
    rows.push({
      x: content.x,
      y: content.y + i * rowH,
      w: content.w,
      h: rowH
    });
  }

  var buttonX = content.x + Math.floor(content.w / 2);
  var buttonW = Math.floor(content.w / 4);

  ctx.font = '14px monospace';
  ctx.textBaseline = 'middle';

  //
  // Draw one Auto / Manual settings row using the same geometry and
  // selected-state treatment as the TFT.
  //
  function drawModeRow(row, label, automatic) {
    ctx.fillStyle = '#ffffff';
    ctx.textAlign = 'left';

    ctx.fillText(
      label,
      row.x + 8,
      row.y + row.h / 2
    );

    var buttons = [
      {
        x: buttonX,
        y: row.y,
        w: buttonW,
        h: row.h,
        label: 'Auto',
        selected: automatic
      },
      {
        x: buttonX + buttonW,
        y: row.y,
        w: buttonW,
        h: row.h,
        label: 'Manual',
        selected: !automatic
      }
    ];

    for (var i = 0; i < buttons.length; i++) {
      var button = buttons[i];

      ctx.fillStyle =
        button.selected ? '#00ffff' : '#ffffff';

      ctx.strokeStyle = '#00ffff';
      ctx.lineWidth = 1;

      if (button.selected) {
        ctx.strokeRect(
          button.x,
          button.y + 4,
          button.w,
          button.h - 8
        );
      }

      ctx.textAlign = 'center';

      ctx.fillText(
        button.label,
        button.x + button.w / 2,
        button.y + button.h / 2
      );
    }
  }

  //
  // RRef selection mode.
  //
  drawModeRow(
    rows[0],
    'RRef Select Mode',
    message.autoRange
  );

  //
  // Voltage-PGA selection mode.
  //
  drawModeRow(
    rows[1],
    'V-PGA Select Mode',
    message.autoVoltagePga
  );

  //
  // Current-PGA selection mode.
  //
  // Current PGA does not currently have an automatic-selection algorithm,
  // so match the TFT by displaying Manual as informational state only.
  //
  var currentRow = rows[2];

  ctx.fillStyle = '#ffffff';
  ctx.textAlign = 'left';

  ctx.fillText(
    'I-PGA Select Mode',
    currentRow.x + 8,
    currentRow.y + currentRow.h / 2
  );

  ctx.fillStyle = '#00ffff';
  ctx.textAlign = 'right';

  ctx.fillText(
    'Manual',
    currentRow.x + currentRow.w - 8,
    currentRow.y + currentRow.h / 2
  );

  //
  // About.
  //

  var aboutRow = rows[3];

  ctx.fillStyle = '#ffffff';
  ctx.textAlign = 'left';

  ctx.fillText(
    'About',
    aboutRow.x + 8,
    aboutRow.y + aboutRow.h / 2
  );

  ctx.textAlign = 'right';

  ctx.fillText(
    'View',
    aboutRow.x + aboutRow.w - 8,
    aboutRow.y + aboutRow.h / 2
  );

  ctx.textAlign = 'left';
}


// Draw project, team, and network information to match the TFT About screen.
function drawLCRAboutCanvas(message) {
  var canvas = document.getElementById('lcr-canvas');

  if (!canvas || !canvas.getContext)
    return;

  var ctx = canvas.getContext('2d');

  var content = {
    x: 0,
    y: 33,
    w: 320,
    h: 179
  };

  var footer = {
    x: 0,
    y: 212,
    w: 320,
    h: 28
  };

  ctx.fillStyle = '#000000';
  ctx.fillRect(content.x, content.y, content.w, content.h);
  ctx.fillRect(footer.x, footer.y, footer.w, footer.h);

  drawLCRHeaderAndTabs(ctx, 3);

  ctx.font = '12px monospace';
  ctx.textBaseline = 'middle';

  //
  // Project title.
  //

  ctx.fillStyle = '#ffffff';
  ctx.textAlign = 'center';

  ctx.fillText(
    'PicoLCR',
    content.x + content.w / 2,
    content.y + 12
  );

  //
  // Team.
  //

  ctx.fillStyle = '#00ffff';
  ctx.textAlign = 'left';

  ctx.fillText(
    'ASU Capstone Team',
    content.x + 8,
    content.y + 32
  );

  ctx.fillStyle = '#ffffff';

  ctx.fillText('Pennelope Suazo',   content.x + 8,   content.y + 50);
  ctx.fillText('Alexander Martin',  content.x + 168, content.y + 50);

  ctx.fillText('David Rock',        content.x + 8,   content.y + 66);
  ctx.fillText('Traver Johnson',    content.x + 168, content.y + 66);

  ctx.fillText('Chris Wadsworth',   content.x + 8,   content.y + 82);

  //
  // Team mentor.
  //

  ctx.fillStyle = '#00ffff';

  ctx.fillText(
    'Team Mentor',
    content.x + 8,
    content.y + 106
  );

  ctx.fillStyle = '#ffffff';

  ctx.fillText(
    'John Clayton',
    content.x + 8,
    content.y + 122
  );

  //
  // Network address at the bottom.
  //

  ctx.fillStyle = '#00ffff';

  ctx.fillText(
    'IP:',
    content.x + 8,
    content.y + 150
  );

  ctx.fillStyle = '#ffffff';

  ctx.fillText(
    message.networkIPAddress || 'Not connected',
    content.x + 32,
    content.y + 150
  );

  //
  // License.
  //

  ctx.textAlign = 'right';

  ctx.fillText(
    'GPLv3',
    content.x + content.w - 8,
    content.y + 150
  );

  //
  // Back.
  //

  ctx.fillStyle = '#00ffff';
  ctx.textAlign = 'center';

  ctx.fillText(
    'Back',
    footer.x + footer.w / 2,
    footer.y + footer.h / 2
  );

  ctx.textAlign = 'left';
}


// Store the latest LCR state and render the corresponding virtual front panel.
function updateLCRUIState(message) {
  lcrUIState = message;

  // Receiving LCR UI state means the LCR front panel is active even when
  // HOLD prevents a new measurement from being published.
  document.getElementById('scope-ui').style.display = 'none';
  document.getElementById('lcr-ui').style.display = 'block';

  console.log(
    'LCR front panel: tab=' + message.tab +
    ' uiState=' + message.uiState
  );

  //
  // Frequency selector.
  //
  if (message.uiState === 1) {
    drawLCRFrequencySelector(message);
    return;
  }

  //
  // TIA feedback-range selector.
  //
  if (message.uiState === 2) {
    drawLCRFeedbackSelector(message);
    return;
  }

  //
  // Sweep-mode selector.
  //
  if (message.uiState === 3) {
    drawLCRSweepModeSelector(message);
    return;
  }

  //
  // Linear Sweep-step selector.
  //
  if (message.uiState === 4) {
    drawLCRSweepStepSelector(message);
    return;
  }

  //
  // Logarithmic Sweep-density selector.
  //
  if (message.uiState === 5) {
    drawLCRSweepDensitySelector(message);
    return;
  }

  //
  // Sweep Results plot-quantity selector.
  //
  if (message.uiState === 6) {
    drawLCRSweepPlotSelector(message);
    return;
  }

  //
  // Measure More menu.
  //
  if (message.uiState === 7) {
    drawLCRMoreSelector(message);
    return;
  }

  //
  // Current/voltage PGA gain selector.
  //
  if (message.uiState === 8) {
    drawLCRPGASelector(message);
    return;
  }

  //
  // Settings About screen.
  //
  if (message.uiState === 9) {
    drawLCRAboutCanvas(message);
    return;
  }

  //
  // Sweep Running display. Progress messages provide dynamic contents.
  //
  if (message.uiState === 0 &&
      message.tab === 1 &&
      message.sweepState === 1) {

    if (lcrSweepProgress !== null)
      drawLCRSweepRunningCanvas(lcrSweepProgress);

    return;
  }

  //
  // Sweep Results display.
  //
  if (message.uiState === 0 &&
      message.tab === 1 &&
      message.sweepState === 2) {

    drawLCRSweepResultsCanvas(message);
    return;
  }

  //
  // Normal Sweep Setup display.
  //
  if (message.uiState === 0 &&
      message.tab === 1 &&
      message.sweepState === 0) {

    drawLCRSweepSetupCanvas(message);
    return;
  }

  //
  // Calibration NumberPad.
  //
  if (message.tab === 2 &&
      message.numberPadActive) {

    drawLCRNumberPadCanvas(message);
    return;
  }

  //
  // Normal Calibration display.
  //
  if (message.uiState === 0 &&
      message.tab === 2) {

    drawLCRCalibrationCanvas(message);
    return;
  }

  //
  // Normal Settings display.
  //
  if (message.uiState === 0 &&
      message.tab === 3) {

    drawLCRSettingsCanvas(message);
    return;
  }

  //
  // Normal Measure display.
  //
  if (message.uiState === 0 &&
      message.tab === 0 &&
      lcrMeasurement !== null) {

    drawLCRMeasureCanvas(lcrMeasurement);
    return;
  }
}

ws.onmessage = function(evt) {

  // LCR measurements are sent as JSON text messages. For now, report
  // them to the browser console so the WebSocket transport can be verified
  // before the LCR web interface itself is added.
  if (typeof evt.data === 'string') {
    try {
      var message = JSON.parse(evt.data);

      if (message.type === 'lcr_measure') {
        console.log('LCR measurement:', message);
        updateLCRMeasureView(message);
      }
      else if (message.type === 'lcr_sweep') {
        console.log('LCR Sweep progress:', message);

        // Retain progress for redraws and update the active Running screen.
        lcrSweepProgress = message;

        if (lcrUIState !== null &&
            lcrUIState.tab === 1 &&
            lcrUIState.sweepState === 1) {

          drawLCRSweepRunningCanvas(message);
        }
      }
      else if (message.type === 'lcr_result') {
        // Start a new Results array when the first Sweep point arrives.
        if (message.index === 0)
          lcrSweepResults = new Array(message.pointCount);

        // Store this result at its original Sweep index.
        lcrSweepResults[message.index] = message;

        // Redraw Results when the complete Sweep dataset has arrived.
        if (message.index === message.pointCount - 1 &&
            lcrUIState !== null &&
            lcrUIState.tab === 1 &&
            lcrUIState.sweepState === 2) {

          drawLCRSweepResultsCanvas(lcrUIState);
        }
      }
      else if (message.type === 'lcr_ui') {
        console.log('LCR UI state:', message);
        updateLCRUIState(message);
      }
    }
    catch (error) {
      console.log('WebSocket text message:', evt.data);
    }

    return;
  }

  // Existing oscilloscope and FFT data remain binary and continue through
  // the original waveform rendering path unchanged.
  var wsRecvMsg = evt.data;
  var datas = new Int16Array(wsRecvMsg);
  var cv1 = document.getElementById('cvs1');
  var ctx = cv1.getContext('2d');
  if (!cv1||!cv1.getContext) { return false; }
  var groundW= cv1.getAttribute('width');
  var groundH= cv1.getAttribute('height');
  ctx.fillStyle = "rgb(0,0,0)";
  ctx.fillRect(0,0,groundW,groundH);
  var groundX0= 0; var groundY0= groundH;
  var pichX = 50;
  var cnstH= groundH/4096;
  var pichH = groundH/8;
  const fftsamples = 128;
  const displng = 300;
  const dotpich = (groundW - 1) / displng;
  const fftpich = 512 / fftsamples;
  // A valid binary Scope/FFT frame means the instrument has returned to
  // oscilloscope mode. Restore the Scope web interface when one arrives.
  if (datas.length == (fftsamples + 4) ||
      datas.length == (displng + 2) ||
      datas.length == (displng * 2 + 2)) {

    document.getElementById('lcr-ui').style.display = 'none';
    document.getElementById('scope-ui').style.display = 'block';
  }
  ctx.beginPath();
  ctx.save();
  ctx.strokeStyle = "rgb(128,128,128)";
  ctx.lineWidth = 1;
  for (var i = 0; i < groundW/pichX; i++){
    ctx.moveTo(groundX0+i*pichX, groundY0);
    ctx.lineTo(groundX0+i*pichX, 0);
    for (var j=10; j<50; j=j+10){
      ctx.moveTo(groundX0+i*pichX+j, 4*pichX-5);
      ctx.lineTo(groundX0+i*pichX+j, 4*pichX+5);
    }
  }
  ctx.moveTo(groundX0+groundW-1, groundY0);
  ctx.lineTo(groundX0+groundW-1, 0);
  for (var i = 0; i < groundH/pichH; i++){
    ctx.moveTo(groundX0, groundY0-i*pichH);
    ctx.lineTo(groundW, groundY0-i*pichH);
    for (var j=10; j<50; j=j+10){
      ctx.moveTo(6*pichX-5, groundY0-i*pichH-j);
      ctx.lineTo(6*pichX+5, groundY0-i*pichH-j);
    }
  }
  ctx.moveTo(groundX0, groundY0-i*pichH);
  ctx.lineTo(groundW, groundY0-i*pichH);
  ctx.stroke();
  ctx.restore();
  ctx.save();
  ctx.beginPath();
  ctx.strokeStyle = "rgb(0,255,0)";
  if (datas.length == (fftsamples + 4)) {
    var base = groundY0-cnstH*512;
    for (var i = 1; i < fftsamples; i++){
      ctx.moveTo(groundX0+fftpich*i, base);
      ctx.lineTo(groundX0+fftpich*i, base-cnstH*datas[i]);
    }
    ctx.stroke();
    ctx.strokeStyle = "rgb(192,192,192)";
    ctx.moveTo(0, base); ctx.lineTo(0, base+8);
    ctx.moveTo(8*32, base); ctx.lineTo(8*32, base+8);
    ctx.moveTo(8*64, base); ctx.lineTo(8*64, base+8);
    ctx.textAlign = "left";
    ctx.textBaseline = "bottom";
    ctx.font = "12pt Arial";
    ctx.fillStyle = "rgb(192,192,192)";
    for (var j = 10; j < 80; j += 10){
      ctx.fillText(String(-j)+"dB", 555, 5 * j);
    }
    var nyquist = 1000 * datas[fftsamples] + datas[fftsamples+1];
    ctx.textBaseline = "top";
    ctx.fillText("0Hz", 0, base + 10);
    ctx.textAlign = "center";
    if ((nyquist/2) < 1000)
      ctx.fillText(String(nyquist/2)+"Hz", 8*32, base + 10);
    else
      ctx.fillText(String(nyquist/2000)+"kHz", 8*32, base + 10);
    if (nyquist < 1000)
      ctx.fillText(String(nyquist)+"Hz", 8*64, base + 10);
    else
      ctx.fillText(String(nyquist/1000)+"kHz", 8*64, base + 10);
    var frequency = (10000 * datas[fftsamples+2] + datas[fftsamples+3]) / 100.0;
    document.getElementById("ch1_freq").textContent = String(frequency)+"Hz";
  }
  if (datas.length >= displng && datas[0] >= 0) {
    ctx.moveTo(groundX0, groundY0-cnstH*datas[0]);
    for (var i = 1; i < displng; i++){
      ctx.lineTo(groundX0+dotpich*i, groundY0-cnstH*datas[i]);
    }
    if (datas.length == (displng + 2)) {
      var frequency = (10000 * datas[displng] + datas[displng+1]) / 100.0;
      document.getElementById("ch1_freq").textContent = String(frequency)+"Hz";
    }
  }
  ctx.stroke();
  if (datas.length >= (displng+displng) && datas[displng] >= 0) {
    ctx.beginPath();
    ctx.strokeStyle = "rgb(255,255,0)";
    ctx.moveTo(groundX0, groundY0-cnstH*datas[displng]);
    for (var i = 1; i < displng; i++){
      ctx.lineTo(groundX0+dotpich*i, groundY0-cnstH*datas[i+displng]);
    }
    ctx.stroke();
    var frequency = (10000 * datas[displng+displng] + datas[displng+displng+1]) / 100.0;
    document.getElementById("ch1_freq").textContent = String(frequency)+"Hz";
  }
  ctx.restore();
};
)=====";



// Keep the large web-page template out of the heap. The page is streamed
// directly to the client with runtime placeholders substituted as needed.
static const char webPageTemplate[] = R"=====(
<!DOCTYPE html>
<html>
<head><meta charset="utf-8"><title>Raspberry Pi Pico W Web Oscilloscope</title>
<style>
body {
  background: #fafafa;
  font-family: Arial, sans-serif;
}

canvas {
  display: block;
  background: #ffe;
  margin: 0 auto;
}

/* LCR Measure view. Hidden until an LCR WebSocket message is received. */
/* LCR virtual front panel. The canvas always uses logical 320x240 pixels. */
#lcr-ui {
  display: none;
  text-align: center;
  margin: 20px auto;
}

#lcr-canvas {
  width: min(960px, 95vw);
  height: auto;
  border: 1px solid #404040;
  background: #000;
  image-rendering: auto;
}
#instrument-nav {
  display: flex;
  align-items: center;
  gap: 8px;
  padding: 10px 12px;
  margin-bottom: 12px;
  border-bottom: 1px solid #ccc;
}

#instrument-nav strong {
  margin-right: 12px;
}

#instrument-nav button {
  padding: 6px 16px;
  cursor: pointer;
}
</style>
<script src='/webui.js'></script>
</head>
<script type="text/javascript">
window.addEventListener("load", function () {
  const value_trig_ch = '%TRIGCH%'
  const value_trig_edge = '%TRIGEDGE%'
  const value_ch1_mode = '%CH1MODE%'
  const value_ch2_mode = '%CH2MODE%'
  const value_fft_mode = '%WAVEFFT%'
  const value_run_hold = '%RUNHOLD%'
  const value_pulse_onoff = '%PULSEONOFF%'
  const value_dds_onoff = '%DDSONOFF%'
  var elements = document.getElementsByName("trig_ch");
  var len = elements.length;
  for (let i = 0; i < len; i++){
    console.log(elements.item(i).value);
    if (elements.item(i).value == value_trig_ch){
      elements.item(i).checked = true;
    }
  }
  elements = document.getElementsByName("trig_edge");
  len = elements.length;
  for (let i = 0; i < len; i++){
    console.log(elements.item(i).value);
    if (elements.item(i).value == value_trig_edge){
      elements.item(i).checked = true;
    }
  }
  elements = document.getElementsByName("ch1_mode");
  len = elements.length;
  for (let i = 0; i < len; i++){
    console.log(elements.item(i).value);
    if (elements.item(i).value == value_ch1_mode){
      elements.item(i).checked = true;
    }
  }
  elements = document.getElementsByName("ch2_mode");
  len = elements.length;
  for (let i = 0; i < len; i++){
    console.log(elements.item(i).value);
    if (elements.item(i).value == value_ch2_mode){
      elements.item(i).checked = true;
    }
  }
  elements = document.getElementsByName("wavefft");
  len = elements.length;
  for (let i = 0; i < len; i++){
    console.log(elements.item(i).value);
    if (elements.item(i).value == value_fft_mode){
      elements.item(i).checked = true;
    }
  }
  elements = document.getElementsByName("run_hold");
  len = elements.length;
  for (let i = 0; i < len; i++){
    console.log(elements.item(i).value);
    if (elements.item(i).value == value_run_hold){
      elements.item(i).checked = true;
    }
  }
  elements = document.getElementsByName("pwm_on");
  len = elements.length;
  for (let i = 0; i < len; i++){
    console.log(elements.item(i).value);
    if (elements.item(i).value == value_pulse_onoff){
      elements.item(i).checked = true;
    }
  }
  elements = document.getElementsByName("dds_on");
  len = elements.length;
  for (let i = 0; i < len; i++){
    console.log(elements.item(i).value);
    if (elements.item(i).value == value_dds_onoff){
      elements.item(i).checked = true;
    }
  }
});
async function postform(frameid) {
  try {
    const form = new FormData(document.getElementById(frameid));
    const response = await fetch("/", {
      method: "POST",
      body: form
    });
    if (response.ok) {
      const text = await response.text();
      console.log(text);
    }
  } catch (error) { console.log(error); }
}
async function postrate(i) {
  const output = document.getElementById("rate_area");
  try {
    var form = new FormData()
    form.append('rate', i)
    const response = await fetch("/", {
      method: "POST",
      body: form
    });
    if (response.ok) {
      const text = await response.text();
      output.textContent = text;
      console.log(text);
    }
  } catch (error) { console.log(error); }
}
async function postrange1(i) {
  const output = document.getElementById("range1_area");
  try {
    var form = new FormData()
    form.append('range1', i)
    const response = await fetch("/", {
      method: "POST",
      body: form
    });
    if (response.ok) {
      const text = await response.text();
      output.textContent = text;
      console.log(text);
    }
  } catch (error) { console.log(error); }
}
async function postrange2(i) {
  const output = document.getElementById("range2_area");
  try {
    var form = new FormData()
    form.append('range2', i)
    const response = await fetch("/", {
      method: "POST",
      body: form
    });
    if (response.ok) {
      const text = await response.text();
      output.textContent = text;
      console.log(text);
    }
  } catch (error) { console.log(error); }
}
async function postreset(button_id) {
  try {
    const btn = document.getElementById(button_id);
    var form = new FormData()
    form.append(btn.name, btn.value);
    const response = await fetch("/", {
      method: "POST",
      body: form
    });
    if (response.ok) {
      const text = await response.text();
      console.log(text);
      if (btn.value == '1') {
        document.getElementById("ofsval").value = '0';
      } else {
        document.getElementById("ofsva2").value = '0';
      }
    }
  } catch (error) { console.log(error); }
}
async function post_dfreq() {
  const output = document.getElementById("pfreq");
  try {
    var form = new FormData()
    form.append('dfreq', output.value)
    const response = await fetch("/", {method: "POST", body: form});
    if (response.ok) {
      const text = await response.text();
      output.value = text;
      console.log(text);
    }
  } catch (error) { console.log(error); }
}
async function post_wfreq() {
  const output = document.getElementById("mfreq");
  try {
    var form = new FormData()
    form.append('wfreq', output.value)
    const response = await fetch("/", {method: "POST", body: form});
    if (response.ok) {
      const text = await response.text();
      output.value = text;
      console.log(text);
    }
  } catch (error) { console.log(error); }
}
async function post_duty() {
  const output = document.getElementById("pduty");
  try {
    var form = new FormData()
    form.append('duty', output.value)
    const response = await fetch("/", {method: "POST", body: form});
    if (response.ok) {
      const text = await response.text();
      output.value = text;
      console.log(text);
    }
  } catch (error) { console.log(error); }
}
</script>
<body>

<div id='instrument-nav'>
  <strong>PicoLCR</strong>
  <button type='button' onclick="selectInstrument('scope')">Scope</button>
  <button type='button' onclick="selectInstrument('lcr')">LCR</button>
</div>

<div id='lcr-ui'>
  <canvas id='lcr-canvas' width='960' height='720'
        onclick='handleLCRCanvasPointer(event)'></canvas>
</div>

<div id='scope-ui'>

<h3>Raspberry Pi Pico W Web Oscilloscope ver. 1.33</h3>
<div style='float: left; margin-right: 10px'>
<canvas id='cvs1' width='601' height='401' class='float'></canvas></div>
<form id='rate0'>Rate: <label id="rate_area">%RATE% %REALDMA%</label>
  <button type="button" name='rate' value='1' onclick='postrate(this.value)'>FAST</button>
  <button type="button" name='rate' value='0' onclick='postrate(this.value)'>SLOW</button></form>
<form id='range01'>Range1: <label id="range1_area">%RANGE1% </label>
  <button type="button" name='range1' value='1' onclick='postrange1(this.value)'>UP</button>
  <button type="button" name='range1' value='0' onclick='postrange1(this.value)'>DOWN</button></form>
<form id='range02'>Range2: <label id="range2_area">%RANGE2% </label>
  <button type="button" name='range2' value='1' onclick='postrange2(this.value)'>UP</button>
  <button type="button" name='range2' value='0' onclick='postrange2(this.value)'>DOWN</button></form>
<div class='input-field col s4'>
<form id='trig_mode' onchange='postform(this.id)'><label>Trigger Mode</label>
  <select name='trigger_mode'>
    <option value='0'>Auto</option>
    <option value='1'>Normal</option>
    <option value='2'>Scan</option>
    <option value='3'>Once</option>
  </select></form></div>
<div>
<form id='trigsrc' onchange='postform(this.id)'>
<label>Trigger Source</label>
<label><input type="radio" name="trig_ch" value="ch1">CH1</label>
<label><input type="radio" name="trig_ch" value="ch2">CH2</label>
</form></div>
<div>
<form id='trigedge' onchange='postform(this.id)'>
<label>Trigger Edge</label>
<label><input type="radio" name="trig_edge" value="up">UP</label>
<label><input type="radio" name="trig_edge" value="down">DOWN</label>
</form></div>
<form id='trigger_lvl' oninput='postform(this.id)'><label>Trigger Level</label>
<input type="range" name="trig_lvl" min="0" max="199" step="1" value="%TRIGGLEVEL%"></form>
<div>
<form id='f_run_hold' onchange='postform(this.id)'>
<label><input type="radio" name="run_hold" value="run">RUN</label>
<label><input type="radio" name="run_hold" value="hold">HOLD</label>
</form>
</div>
<hr>
<div>
<form id='waveform1' onchange='postform(this.id)'>
<label>CH1</label>
<label><input type="radio" name="ch1_mode" value="chon">ON</label>
<label><input type="radio" name="ch1_mode" value="chinv">INV</label>
<label><input type="radio" name="ch1_mode" value="choff">OFF</label>
</form>
<form id='offset_1' oninput='postform(this.id)'><label>offset</label>
<input type="range" id='ofsval' name="offset1" min="-100" max="100" step="1" value="%CH1OFFSET%">
<button type="button" id='reset_button1' name='reset1' value='1' onclick='postreset(this.id)'>reset</button></form>
</div>
<div>
<form id='waveform2' onchange='postform(this.id)'>
<label>CH2</label>
<label><input type="radio" name="ch2_mode" value="chon">ON</label>
<label><input type="radio" name="ch2_mode" value="chinv">INV</label>
<label><input type="radio" name="ch2_mode" value="choff">OFF</label>
</form>
<form id='offset_2' oninput='postform(this.id)'><label>offset</label>
<input type="range" id='ofsva2' name="offset2" min="-100" max="100" step="1" value="%CH2OFFSET%">
<button type="button" id='reset_button2' name='reset2' value='2' onclick='postreset(this.id)'>reset</button></form>
</div>
<hr>
<div>
<form id='fft' onchange='postform(this.id)'>
<label></label>
<label><input type="radio" name="wavefft" value="wave">Wave</label>
<label><input type="radio" name="wavefft" value="fft">FFT</label>
</form></div>

<div>
<form id='f_pwm' onchange='postform(this.id)'>
<label>Pulse</label>
<label><input type="radio" name="pwm_on" value="on">on</label>
<label><input type="radio" name="pwm_on" value="off">off</label>
</form>
</div>

<div>
<label>Pulse Frequency 
<input type="number" id='mfreq' name="wfreq" size="8" value="%PULSEFREQ%" onchange='post_wfreq()' />
Hz</label>
</div>

<div>
<label>Pulse Duty 
<input type="number" id='pduty' name="duty" size="4" value="%PULSEDUTY%" onchange='post_duty()' />
%</label>
</div>

<div>
<form id='f_dds' onchange='postform(this.id)'>
<label>Waveform</label>
<label><input type="radio" name="dds_on" value="on">on</label>
<label><input type="radio" name="dds_on" value="off">off</label>
</form>
</div>

<div>
<form id='waveselect' onchange='postform(this.id)'><label>Wave Select</label>
  <select name='wave_select'>
    <option value='0'>sine256</option>
    <option value='1'>saw256</option>
    <option value='2'>revsaw256</option>
    <option value='3'>triangle</option>
    <option value='4'>rect256</option>
    <option value='5'>pulse20</option>
    <option value='6'>pulse10</option>
    <option value='7'>pulse05</option>
    <option value='8'>delta</option>
    <option value='9'>noise</option>
    <option value='10'>gaussian noise</option>
    <option value='11'>ecg</option>
    <option value='12'>sinc5</option>
    <option value='13'>sinc10</option>
    <option value='14'>sinc20</option>
    <option value='15'>sine2 harmonic</option>
    <option value='16'>sine3 harmonic</option>
    <option value='17'>chopped sine</option>
    <option value='18'>sinabs</option>
    <option value='19'>trapezoid</option>
    <option value='20'>step2</option>
    <option value='21'>step4</option>
    <option value='22'>chainsaw</option>
  </select></form></div>

<div>
<label>Wave Frequency 
<input type="number" id='pfreq' name="dfreq" size="8" value="%DDSFREQ%" onchange='post_dfreq()' />
Hz</label>
</div>

<label>CH1 frequency: </label><label id="ch1_freq"></label>

</div>

</body>
</html>
)=====";


// Return the runtime value for one placeholder in the web-page template.
String getWebTemplateValue(const String &key)
{
  if (key == "RATE")
    return Rates[rate];

  if (key == "REALDMA")
    return (rate > RATE_DMA) ? "" : ((rate > RATE_MAG) ? "DMA" : "MAG");

  // Prefix each input range with its current AC/DC coupling state.
  if (key == "RANGE1") {
    String coupling = digitalRead(CH0DCSW) == LOW ? "AC " : "DC ";
    return coupling + Ranges[range0];
  }

  if (key == "RANGE2") {
    String coupling = digitalRead(CH1DCSW) == LOW ? "AC " : "DC ";
    return coupling + Ranges[range1];
  }

  if (key == "TRIGCH")
    return trig_ch == ad_ch0 ? "ch1" : "ch2";

  if (key == "WAVEFORM1")
    return Modes[ch0_mode];

  if (key == "WAVEFORM2")
    return Modes[ch1_mode];

  if (key == "TRIGEDGE")
    return trig_edge == TRIG_E_DN ? "down" : "up";

  if (key == "TRIGGLEVEL")
    return String(trig_lv);

  if (key == "WAVEFFT")
    return fft_mode ? "fft" : "wave";

  if (key == "RUNHOLD")
    return Start ? "run" : "hold";

  if (key == "PULSEONOFF")
    return pulse_mode ? "on" : "off";

  if (key == "DDSONOFF")
    return dds_mode ? "on" : "off";

  if (key == "DDSFREQ")
    return String(dds_freq());

  // Channel modes use the same three-state encoding as the original page.
  if (key == "CH1MODE") {
    if (ch0_mode == MODE_ON)
      return "chon";
    if (ch0_mode == MODE_INV)
      return "chinv";
    return "choff";
  }

  if (key == "CH2MODE") {
    if (ch1_mode == MODE_ON)
      return "chon";
    if (ch1_mode == MODE_INV)
      return "chinv";
    return "choff";
  }

  if (key == "CH1OFFSET")
    return String((ch0_off * VREF[range0]) / 4096);

  if (key == "CH2OFFSET")
    return String((ch1_off * VREF[range1]) / 4096);

  if (key == "PULSEDUTY")
    return String(duty * 100.0 / 256.0, 1);

  if (key == "PULSEFREQ")
    return String(pulse_frq());

  return "";
}


// Stream the large browser UI script directly from its static storage.
//
// The JavaScript contains no runtime template substitutions, so it can be
// sent independently from the much smaller HTML document.
void sendWebUIScript()
{
  constexpr size_t chunkSize = 512;
  char chunk[chunkSize + 1];

  const char *p = webUIScript;

  server.setContentLength(CONTENT_LENGTH_UNKNOWN);
  server.send(200, "application/javascript", "");

  while (*p != '\0') {
    size_t chunkLength = 0;

    while (*p != '\0' && chunkLength < chunkSize)
      chunk[chunkLength++] = *p++;

    chunk[chunkLength] = '\0';
    server.sendContent(chunk);
  }

  // Terminate the chunked HTTP response.
  server.sendContent("");
}


// Stream the web page without allocating the complete template in the heap.
void index_html(void *pvParameters)
{
  constexpr size_t chunkSize = 512;
  char chunk[chunkSize + 1];

  const char *p = webPageTemplate;
  size_t chunkLength = 0;

  server.setContentLength(CONTENT_LENGTH_UNKNOWN);
  server.send(200, "text/html", "");

  while (*p != '\0') {

    // Expand %PLACEHOLDER% tokens while streaming the static template.
    if (*p == '%') {
      const char *end = strchr(p + 1, '%');

      if (end != nullptr) {
        size_t keyLength = static_cast<size_t>(end - p - 1);

        if (keyLength > 0 && keyLength < 32) {
          if (chunkLength > 0) {
            chunk[chunkLength] = '\0';
            server.sendContent(chunk);
            chunkLength = 0;
          }

          char key[32];
          memcpy(key, p + 1, keyLength);
          key[keyLength] = '\0';
          String value = getWebTemplateValue(String(key));
          if (value.length() > 0)
            server.sendContent(value);

          p = end + 1;
          continue;
        }
      }
    }

    chunk[chunkLength++] = *p++;

    // Flush the staging buffer without retaining the complete page in RAM.
    if (chunkLength == chunkSize) {
      chunk[chunkLength] = '\0';
      server.sendContent(chunk);
      chunkLength = 0;
    }
  }

  if (chunkLength > 0) {
    chunk[chunkLength] = '\0';
    server.sendContent(chunk);
  }


  // Terminate the chunked HTTP response.
  server.sendContent("");
}


void handleNotFound(void) {
  server.send(404, "text/plain", "Not Found.");
}

void setup1() {
  Serial.begin(115200);
  // Mirror USB diagnostics on UART0 for external capture and debugging.
  // Use unused GP28 for the transmit-only debug UART so GP0 remains
  // dedicated to the production-board PWM output.
  Serial1.setTX(28);
  Serial1.begin(115200);

//  Serial.printf("CORE0 = %d\n", xPortGetCoreID());
#ifdef WIFI_ACCESS_POINT
  WiFi.disconnect(true);
  delay(1000);
  WiFi.softAP(apssid, password);
  delay(100);
  WiFi.softAPConfig(ip, ip, subnet);
  IPAddress myIP = WiFi.softAPIP();
#else
// Connect to the WiFi access point
  WiFi.begin(ssid, pass);
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
  }
#endif
  // print out the IP address of the Raspberry Pi Pico W
  Debug.print("WiFi Connected. IP = "); Debug.println(WiFi.localIP());
//  Serial.print("WiFi Connected. GW = "); Serial.println(WiFi.gatewayIP());
//  Serial.print("WiFi Connected. DNS = "); Serial.println(WiFi.dnsIP());

  // Publish the active network address for the TFT About screen.
#ifdef WIFI_ACCESS_POINT
  IPAddress activeIP = WiFi.softAPIP();
#else
  IPAddress activeIP = WiFi.localIP();
#endif

  char ipText[16];

  snprintf(
    ipText,
    sizeof(ipText),
    "%u.%u.%u.%u",
    activeIP[0],
    activeIP[1],
    activeIP[2],
    activeIP[3]
  );

  for (uint8_t i = 0; i < sizeof(lcrNetworkIPAddress); i++) {
    lcrNetworkIPAddress[i] = ipText[i];

    if (ipText[i] == '\0')
      break;
  }

  lcrNetworkIPAddress[
    sizeof(lcrNetworkIPAddress) - 1
  ] = '\0';

  if (MDNS.begin("picow")) {
    Serial.println("MDNS responder started");
  }

  server.on("/", handleRoot);
  server.on("/webui.js", HTTP_GET, sendWebUIScript);
  server.onNotFound(handleNotFound);

  server.begin();
  webSocket.begin();

  // Handle browser requests for an immediate copy of the current LCR state.
  webSocket.onEvent(
    [](uint8_t clientNum, WStype_t type, uint8_t *payload, size_t length) {
      if (type != WStype_TEXT)
        return;

      // Force the existing web task to resend its current LCR snapshots.
      if (length == 4 && memcmp(payload, "sync", 4) == 0) {
        lastLCRWebSequence = 0;
        lastLCRWebUISequence = 0;
        lastLCRWebSweepSequence = 0;
      }
    }
  );
}

// Check for a newly published LCR measurement and copy it into local storage.
//
// Core 0 updates the shared snapshot and increments sequence only after all
// measurement fields have been written. Core 1 copies the completed snapshot
// only when a new sequence is observed.
bool readLCRWebMeasurement(LCRWebMeasurement &snapshot)
{
  uint32_t sequence =
    lcrWebMeasurement.sequence;

  if (sequence == lastLCRWebSequence)
    return false;

  snapshot.sequence = sequence;
  snapshot.frequency = lcrWebMeasurement.frequency;
  snapshot.status = lcrWebMeasurement.status;

  // Copy the active TIA feedback resistance into the local snapshot.
  snapshot.feedbackResistance = lcrWebMeasurement.feedbackResistance;

  snapshot.voltagePgaGain = lcrWebMeasurement.voltagePgaGain;
  snapshot.currentPgaGain = lcrWebMeasurement.currentPgaGain;
  snapshot.impedance = lcrWebMeasurement.impedance;
  snapshot.phaseDeg = lcrWebMeasurement.phaseDeg;
  snapshot.resistance = lcrWebMeasurement.resistance;
  snapshot.reactance = lcrWebMeasurement.reactance;
  snapshot.seriesResistance = lcrWebMeasurement.seriesResistance;
  snapshot.seriesCapacitance = lcrWebMeasurement.seriesCapacitance;
  snapshot.seriesInductance = lcrWebMeasurement.seriesInductance;
  snapshot.parallelResistance = lcrWebMeasurement.parallelResistance;
  snapshot.parallelCapacitance = lcrWebMeasurement.parallelCapacitance;
  snapshot.parallelInductance = lcrWebMeasurement.parallelInductance;
  snapshot.q = lcrWebMeasurement.q;
  snapshot.dissipation = lcrWebMeasurement.dissipation;
  snapshot.measureState = lcrWebMeasurement.measureState;

  //
  // Verify that Core 0 did not publish another measurement while this
  // snapshot was being copied.
  //
  if (lcrWebMeasurement.sequence != sequence)
    return false;

  lastLCRWebSequence = sequence;

  return true;
}

// Copy a newly published LCR UI-state snapshot from Core 0.
// A second sequence check rejects a snapshot changed during the copy.
bool readLCRWebUIState(LCRWebUIState &snapshot)
{
  uint32_t sequence = lcrWebUIState.sequence;

  if (sequence == lastLCRWebUISequence)
    return false;

  snapshot.sequence = sequence;
  snapshot.tab = lcrWebUIState.tab;
  snapshot.uiState = lcrWebUIState.uiState;
  snapshot.measureState = lcrWebUIState.measureState;
  snapshot.sweepState = lcrWebUIState.sweepState;
  snapshot.frequencyTarget = lcrWebUIState.frequencyTarget;
  snapshot.measureFrequency = lcrWebUIState.measureFrequency;
  snapshot.feedbackResistance = lcrWebUIState.feedbackResistance;
  snapshot.autoRange = lcrWebUIState.autoRange;
  snapshot.voltagePgaGain = lcrWebUIState.voltagePgaGain;
  snapshot.currentPgaGain = lcrWebUIState.currentPgaGain;
  snapshot.autoVoltagePga = lcrWebUIState.autoVoltagePga;
  snapshot.pgaTarget = lcrWebUIState.pgaTarget;
  snapshot.sweepStartFrequency = lcrWebUIState.sweepStartFrequency;
  snapshot.sweepStopFrequency = lcrWebUIState.sweepStopFrequency;
  snapshot.sweepMode = lcrWebUIState.sweepMode;
  snapshot.sweepStepFrequency = lcrWebUIState.sweepStepFrequency;
  snapshot.sweepPointsPerDecade = lcrWebUIState.sweepPointsPerDecade;
  snapshot.sweepMeasurementCount = lcrWebUIState.sweepMeasurementCount;

  //
  // Copy Network Address info
  //

  for (uint8_t i = 0;
       i < sizeof(snapshot.networkIPAddress);
       i++) {

    snapshot.networkIPAddress[i] =
      lcrWebUIState.networkIPAddress[i];

    if (lcrWebUIState.networkIPAddress[i] == '\0')
      break;
  }

  snapshot.networkIPAddress[
    sizeof(snapshot.networkIPAddress) - 1
  ] = '\0';


  //
  // Copy Calibration-screen state.
  //

  snapshot.calibrationLoadResistance = lcrWebUIState.calibrationLoadResistance;
  snapshot.pgaCharacterizationActive = lcrWebUIState.pgaCharacterizationActive;
  snapshot.pgaCharacterizationValid = lcrWebUIState.pgaCharacterizationValid;
  snapshot.pgaCharacterizationProgress = lcrWebUIState.pgaCharacterizationProgress;
  snapshot.calibrationOpenState = lcrWebUIState.calibrationOpenState;
  snapshot.calibrationOpenProgress = lcrWebUIState.calibrationOpenProgress;
  snapshot.calibrationShortState = lcrWebUIState.calibrationShortState;
  snapshot.calibrationShortProgress = lcrWebUIState.calibrationShortProgress;
  snapshot.calibrationLoadState = lcrWebUIState.calibrationLoadState;
  snapshot.calibrationLoadProgress = lcrWebUIState.calibrationLoadProgress;
  snapshot.runtimeCalibrationValid = lcrWebUIState.runtimeCalibrationValid;

  //
  // Copy active NumberPad presentation state.
  //

  snapshot.numberPadActive =
    lcrWebUIState.numberPadActive;

  for (uint8_t i = 0;
       i < sizeof(snapshot.numberPadTitle);
       i++) {
    snapshot.numberPadTitle[i] =
      lcrWebUIState.numberPadTitle[i];
  }

  for (uint8_t i = 0;
       i < sizeof(snapshot.numberPadUnits);
       i++) {
    snapshot.numberPadUnits[i] =
      lcrWebUIState.numberPadUnits[i];
  }

  for (uint8_t i = 0;
       i < sizeof(snapshot.numberPadValue);
       i++) {
    snapshot.numberPadValue[i] =
      lcrWebUIState.numberPadValue[i];
  }

  snapshot.numberPadAllowDecimal =
    lcrWebUIState.numberPadAllowDecimal;

  // Copy the active Sweep Results quantity selected by Core 0.
  snapshot.sweepPlotType = lcrWebUIState.sweepPlotType;

  // Copy the current Sweep Results inspection cursor.
  snapshot.sweepCursorActive = lcrWebUIState.sweepCursorActive;
  snapshot.sweepCursorIndex = lcrWebUIState.sweepCursorIndex;

  if (lcrWebUIState.sequence != sequence)
    return false;

  lastLCRWebUISequence = sequence;

  return true;
}


// Copy newly published Sweep progress from Core 0.
// A second sequence check rejects a snapshot changed during the copy.
bool readLCRWebSweepProgress(LCRWebSweepProgress &snapshot)
{
  uint32_t sequence = lcrWebSweepProgress.sequence;

  if (sequence == lastLCRWebSweepSequence)
    return false;

  snapshot.sequence = sequence;
  snapshot.currentPoint = lcrWebSweepProgress.currentPoint;
  snapshot.totalPoints = lcrWebSweepProgress.totalPoints;
  snapshot.currentFrequency = lcrWebSweepProgress.currentFrequency;
  snapshot.elapsedMs = lcrWebSweepProgress.elapsedMs;

  if (lcrWebSweepProgress.sequence != sequence)
    return false;

  lastLCRWebSweepSequence = sequence;

  return true;
}


// Copy one newly published Sweep result point from Core 0.
// The pending flag is cleared only after the complete point is copied.
bool readLCRWebSweepResult(LCRWebSweepResult &snapshot)
{
  if (!lcrWebSweepResult.pending)
    return false;

  uint32_t sequence = lcrWebSweepResult.sequence;

  if (sequence == lastLCRWebResultSequence)
    return false;

  snapshot.sequence = sequence;
  snapshot.index = lcrWebSweepResult.index;
  snapshot.pointCount = lcrWebSweepResult.pointCount;
  snapshot.frequency = lcrWebSweepResult.frequency;
  snapshot.valid = lcrWebSweepResult.valid;
  snapshot.impedance = lcrWebSweepResult.impedance;
  snapshot.phaseDeg = lcrWebSweepResult.phaseDeg;
  snapshot.resistance = lcrWebSweepResult.resistance;
  snapshot.reactance = lcrWebSweepResult.reactance;
  snapshot.seriesResistance = lcrWebSweepResult.seriesResistance;
  snapshot.seriesCapacitance = lcrWebSweepResult.seriesCapacitance;
  snapshot.seriesInductance = lcrWebSweepResult.seriesInductance;
  snapshot.parallelResistance = lcrWebSweepResult.parallelResistance;
  snapshot.parallelCapacitance = lcrWebSweepResult.parallelCapacitance;
  snapshot.parallelInductance = lcrWebSweepResult.parallelInductance;
  snapshot.q = lcrWebSweepResult.q;
  snapshot.dissipation = lcrWebSweepResult.dissipation;

  // Reject the copy if Core 0 changed the snapshot while it was read.
  if (lcrWebSweepResult.sequence != sequence)
    return false;

  lastLCRWebResultSequence = sequence;

  // Allow Core 0 to publish the next retained Sweep point.
  lcrWebSweepResult.pending = false;

  return true;
}


// Broadcast one completed LCR measurement to connected web clients.
//
// LCR measurements use JSON text messages so structured instrument data can
// coexist with the existing binary Scope waveform WebSocket protocol.
void sendLCRWebMeasurement(const LCRWebMeasurement &measurement)
{
  String message;

  message.reserve(384);

  message += "{\"type\":\"lcr_measure\"";

  message += ",\"sequence\":";
  message += measurement.sequence;

  message += ",\"frequency\":";
  message += measurement.frequency;

  message += ",\"status\":";
  message += measurement.status;

  // Send the TIA feedback resistance used for this Kelvin measurement.
  message += ",\"feedbackResistance\":";
  message += String(measurement.feedbackResistance, 3);

  message += ",\"voltagePgaGain\":";
  message += String(measurement.voltagePgaGain, 0);

  message += ",\"currentPgaGain\":";
  message += String(measurement.currentPgaGain, 0);

  message += ",\"impedance\":";
  message += String(measurement.impedance, 6);

  message += ",\"phase\":";
  message += String(measurement.phaseDeg, 6);

  message += ",\"resistance\":";
  message += String(measurement.resistance, 6);

  message += ",\"reactance\":";
  message += String(measurement.reactance, 6);

  message += ",\"seriesResistance\":";
  message += String(measurement.seriesResistance, 6);

  message += ",\"seriesCapacitance\":";
  message += String(measurement.seriesCapacitance, 12);

  message += ",\"seriesInductance\":";
  message += String(measurement.seriesInductance, 12);

  message += ",\"parallelResistance\":";
  message += String(measurement.parallelResistance, 6);

  message += ",\"parallelCapacitance\":";
  message += String(measurement.parallelCapacitance, 12);

  message += ",\"parallelInductance\":";
  message += String(measurement.parallelInductance, 12);

  message += ",\"q\":";
  message += String(measurement.q, 6);

  message += ",\"dissipation\":";
  message += String(measurement.dissipation, 6);

  message += ",\"state\":";
  message += measurement.measureState;

  message += "}";

#if LCR_CAPTURE_DEBUG
  Debug.print("WEB TX LCR: ");
  Debug.println(message);
#endif

  webSocket.broadcastTXT(message);
}


// Broadcast the current LCR front-panel navigation state to web clients.
void sendLCRWebUIState(const LCRWebUIState &state)
{
  String message;

  message.reserve(768);

  message += "{\"type\":\"lcr_ui\"";

  message += ",\"sequence\":";
  message += state.sequence;

  message += ",\"tab\":";
  message += state.tab;

  message += ",\"uiState\":";
  message += state.uiState;

  message += ",\"measureState\":";
  message += state.measureState;

  message += ",\"sweepState\":";
  message += state.sweepState;

  message += ",\"frequencyTarget\":";
  message += state.frequencyTarget;

  message += ",\"measureFrequency\":";
  message += state.measureFrequency;

  // Send the TIA feedback resistance represented by the Range control.
  message += ",\"feedbackResistance\":";
  message += String(state.feedbackResistance, 3);

  message += ",\"autoRange\":";
  message += state.autoRange ? "true" : "false";

  message += ",\"voltagePgaGain\":";
  message += state.voltagePgaGain;

  message += ",\"currentPgaGain\":";
  message += state.currentPgaGain;

  message += ",\"autoVoltagePga\":";
  message += state.autoVoltagePga ? "true" : "false";

  message += ",\"pgaTarget\":";
  message += state.pgaTarget;

  message += ",\"networkIPAddress\":\"";
  message += state.networkIPAddress;
  message += "\"";

  message += ",\"sweepStartFrequency\":";
  message += state.sweepStartFrequency;

  message += ",\"sweepStopFrequency\":";
  message += state.sweepStopFrequency;

  message += ",\"sweepMode\":";
  message += state.sweepMode;

  message += ",\"sweepStepFrequency\":";
  message += state.sweepStepFrequency;

  message += ",\"sweepPointsPerDecade\":";
  message += state.sweepPointsPerDecade;

  message += ",\"sweepMeasurementCount\":";
  message += state.sweepMeasurementCount;

  //
  // Send Calibration-screen state.
  //

  message += ",\"calibrationLoadResistance\":";
  message += String(state.calibrationLoadResistance, 3);

  message += ",\"pgaCharacterizationActive\":";
  message += state.pgaCharacterizationActive ? "true" : "false";

  message += ",\"pgaCharacterizationValid\":";
  message += state.pgaCharacterizationValid ? "true" : "false";

  message += ",\"pgaCharacterizationProgress\":";
  message += state.pgaCharacterizationProgress;

  message += ",\"calibrationOpenState\":";
  message += state.calibrationOpenState;

  message += ",\"calibrationOpenProgress\":";
  message += state.calibrationOpenProgress;

  message += ",\"calibrationShortState\":";
  message += state.calibrationShortState;

  message += ",\"calibrationShortProgress\":";
  message += state.calibrationShortProgress;

  message += ",\"calibrationLoadState\":";
  message += state.calibrationLoadState;

  message += ",\"calibrationLoadProgress\":";
  message += state.calibrationLoadProgress;

  message += ",\"runtimeCalibrationValid\":";
  message += state.runtimeCalibrationValid ? "true" : "false";

  //
  // Send active NumberPad presentation state.
  //

  message += ",\"numberPadActive\":";
  message += state.numberPadActive ? "true" : "false";

  message += ",\"numberPadTitle\":\"";
  message += state.numberPadTitle;
  message += "\"";

  message += ",\"numberPadUnits\":\"";
  message += state.numberPadUnits;
  message += "\"";

  message += ",\"numberPadValue\":\"";
  message += state.numberPadValue;
  message += "\"";

  message += ",\"numberPadAllowDecimal\":";
  message += state.numberPadAllowDecimal ? "true" : "false";

  // Send the active Results quantity so the browser matches the TFT plot.
  message += ",\"sweepPlotType\":";
  message += state.sweepPlotType;

  // Send the Results cursor state so the browser matches the TFT.
  message += ",\"sweepCursorActive\":";
  message += state.sweepCursorActive ? "true" : "false";

  message += ",\"sweepCursorIndex\":";
  message += state.sweepCursorIndex;

  message += "}";

#if LCR_CAPTURE_DEBUG
  Debug.print("WEB TX LCR UI: ");
  Debug.println(message);
#endif

  webSocket.broadcastTXT(message);
}


// Broadcast active LCR Sweep progress to web clients.
void sendLCRWebSweepProgress(const LCRWebSweepProgress &progress)
{
  String message;

  message.reserve(160);

  message += "{\"type\":\"lcr_sweep\"";

  message += ",\"sequence\":";
  message += progress.sequence;

  message += ",\"currentPoint\":";
  message += progress.currentPoint;

  message += ",\"totalPoints\":";
  message += progress.totalPoints;

  message += ",\"currentFrequency\":";
  message += progress.currentFrequency;

  message += ",\"elapsedMs\":";
  message += progress.elapsedMs;

  message += "}";

#if LCR_CAPTURE_DEBUG
  Debug.print("WEB TX LCR SWEEP: ");
  Debug.println(message);
#endif

  webSocket.broadcastTXT(message);
}


// Broadcast one retained Sweep result point to connected web clients.
void sendLCRWebSweepResult(const LCRWebSweepResult &result)
{
  String message;

  message.reserve(384);

  message += "{\"type\":\"lcr_result\"";

  message += ",\"sequence\":";
  message += result.sequence;

  message += ",\"index\":";
  message += result.index;

  message += ",\"pointCount\":";
  message += result.pointCount;

  message += ",\"frequency\":";
  message += result.frequency;

  message += ",\"valid\":";
  message += result.valid ? "true" : "false";

  message += ",\"impedance\":";
  message += String(result.impedance, 6);

  message += ",\"phase\":";
  message += String(result.phaseDeg, 6);

  message += ",\"resistance\":";
  message += String(result.resistance, 6);

  message += ",\"reactance\":";
  message += String(result.reactance, 6);

  message += ",\"seriesResistance\":";
  message += String(result.seriesResistance, 6);

  message += ",\"seriesCapacitance\":";
  message += String(result.seriesCapacitance, 10);

  message += ",\"seriesInductance\":";
  message += String(result.seriesInductance, 10);

  message += ",\"parallelResistance\":";
  message += String(result.parallelResistance, 6);

  message += ",\"parallelCapacitance\":";
  message += String(result.parallelCapacitance, 10);

  message += ",\"parallelInductance\":";
  message += String(result.parallelInductance, 10);

  message += ",\"q\":";
  message += String(result.q, 6);

  message += ",\"dissipation\":";
  message += String(result.dissipation, 6);

  message += "}";

#if LCR_CAPTURE_DEBUG
  Debug.print("WEB TX LCR RESULT: ");
  Debug.println(message);
#endif

  webSocket.broadcastTXT(message);
}


void loop1() {
  uint32_t dest;

  //
  // LCR acquisition window
  //
  // Keep core 1 out of the networking/WebSocket application while the
  // timing-critical ADC/DMA record is being acquired. The window lasts only
  // for the raw capture; normal network servicing resumes immediately after.
  //

  // Track how long LCR capture has continuously prevented network servicing.
  static uint32_t captureBlockedSince = 0;

  // Limit stuck-capture warnings to once per second.
  static uint32_t lastCaptureBlockedWarning = 0;

  if (lcrCaptureWindowActive) {
    if (captureBlockedSince == 0)
      captureBlockedSince = millis();

    uint32_t blockedMs = millis() - captureBlockedSince;

    if (blockedMs >= 1000 &&
        millis() - lastCaptureBlockedWarning >= 1000) {
      Debug.print("WARNING: Web task blocked by LCR capture for ");
      Debug.print(blockedMs);
      Debug.println(" ms");
      lastCaptureBlockedWarning = millis();
    }

    delay(1);
    return;
  }

  captureBlockedSince = 0;

  //
  // Forward newly completed LCR measurements to connected web clients.
  //
  LCRWebMeasurement lcrSnapshot;

  if (readLCRWebMeasurement(lcrSnapshot)) {
#if LCR_CAPTURE_DEBUG

    //
    // Optional Core 0 -> Core 1 snapshot diagnostic.
    //

    Debug.print("WEB LCR seq=");
    Debug.print(lcrSnapshot.sequence);

    Debug.print("  f=");
    Debug.print(lcrSnapshot.frequency);

    Debug.print(" Hz  |Z|=");
    Debug.print(lcrSnapshot.impedance);

    Debug.print("  phase=");
    Debug.print(lcrSnapshot.phaseDeg);

    Debug.print("  Cs=");
    Debug.print(lcrSnapshot.seriesCapacitance, 9);
    Debug.print("  Cp=");
    Debug.print(lcrSnapshot.parallelCapacitance, 9);
    Debug.print("  Rs=");
    Debug.print(lcrSnapshot.seriesResistance, 3);
    Debug.print("  Rp=");
    Debug.print(lcrSnapshot.parallelResistance, 3);

    Debug.println();
#endif

    //
    // Send the completed LCR snapshot to all connected web clients.
    //
    sendLCRWebMeasurement(lcrSnapshot);
  }

  //
  // Forward LCR front-panel state changes to connected web clients.
  //
  LCRWebUIState lcrUI;

  if (readLCRWebUIState(lcrUI))
    sendLCRWebUIState(lcrUI);

  LCRWebSweepProgress lcrSweepProgress;

  if (readLCRWebSweepProgress(lcrSweepProgress))
    sendLCRWebSweepProgress(lcrSweepProgress);

  // Forward one newly published Sweep result point to web clients.
  LCRWebSweepResult lcrSweepResult;

  if (readLCRWebSweepResult(lcrSweepResult))
    sendLCRWebSweepResult(lcrSweepResult);

  server.handleClient();

  if (rp2040.fifo.available() > 0) {

    if (rate < RATE_ROLL && fft_mode) {
      payload[FFT_N/2+2] =
        (short) ((long)(100.0 * waveFreq[0]) / 10000);

      payload[FFT_N/2+3] =
        (short) ((long)(100.0 * waveFreq[0]) % 10000);

      webSocket.broadcastBIN(
        (byte *) payload,
        FFT_N + 8
      );
    }
    else if (rate >= RATE_DUAL ||
             (ch0_mode == MODE_OFF &&
              ch1_mode != MODE_OFF)) {

      payload[SAMPLES*2] =
        (short) ((long)(100.0 * waveFreq[0]) / 10000);

      payload[SAMPLES*2+1] =
        (short) ((long)(100.0 * waveFreq[0]) % 10000);

      webSocket.broadcastBIN(
        (byte *) payload,
        SAMPLES * 4 + 4
      );
    }
    else {
      payload[SAMPLES] =
        (short) ((long)(100.0 * waveFreq[0]) / 10000);

      payload[SAMPLES+1] =
        (short) ((long)(100.0 * waveFreq[0]) % 10000);

      webSocket.broadcastBIN(
        (byte *) payload,
        SAMPLES * 2 + 4
      );
    }

    rp2040.fifo.pop_nb(&dest);
  }

  webSocket.loop();
  delay(1);
}
#endif
