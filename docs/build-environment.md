# Build Environment and Arduino Dependencies

**Firmware baseline:** `demo-day-RC3`

This guide describes the Arduino/RP2040 software environment required to build the PicoLCR Demo Day RC3 firmware from a clean installation. It combines the installation notes retained in the RC3 repository README with dependencies actually included by the RC3 source.

## 1. Arduino RP2040 core

PicoLCR targets the Raspberry Pi Pico W using the Earle Philhower Arduino-Pico core.

In Arduino IDE, add the following URL under **Preferences > Additional Boards Manager URLs**:

```text
https://github.com/earlephilhower/arduino-pico/releases/download/global/package_rp2040_index.json
```

Then open **Boards Manager**, search for the RP2040/Pico package from Earle Philhower, and install it. Select the Raspberry Pi Pico W board for the normal PicoLCR build.

The known-good `demo-day-RC3` build environment used **Arduino-Pico 6.4.0**. Newer core versions may work, but 6.4.0 is the validated RC3 baseline.

The RP2040 core supplies the platform headers and libraries used directly by PicoLCR, including:

```text
Arduino.h
EEPROM.h
LEAmDNS.h
SPI.h
WebServer.h
WiFi.h
Wire.h
hardware/adc.h
hardware/clocks.h
hardware/dma.h
hardware/pwm.h
```

These are not separate Arduino Library Manager installations.

## 2. Arduino libraries to install

For the normal **Raspberry Pi Pico W** RC3 build, install these external libraries through Arduino Library Manager. The versions below record the known-good Demo Day RC3 environment.

| Library Manager name | Author | RC3 version | RC3 header | Purpose |
|---|---|---:|---|---|
| TFT_eSPI | Bodmer | **2.5.43** | `TFT_eSPI.h` | ILI9341 TFT display |
| Adafruit FT6206 Library | Adafruit | **1.1.1** | `Adafruit_FT6206.h` | Capacitive touchscreen |
| WebSockets | Markus Sattler | **2.7.2** | `WebSocketsServer.h` | WebSocket server for the browser UI |
| arduinoFFT | Enrique Condes | **2.0.4** | `arduinoFFT.h` | Oscilloscope FFT processing |

### Conditional NeoPixel dependency

RC3 also contains a conditional `Adafruit_NeoPixel.h` include, but it is compiled only when `ARDUINO_WAVESHARE_RP2040_ZERO` is defined. The normal PicoLCR target is the **Raspberry Pi Pico W**, so Adafruit NeoPixel is **not required for the normal Pico W build**.

If building the inherited Waveshare RP2040 Zero target instead, install **Adafruit NeoPixel** as well.

### Other installed Arduino libraries

A developer's Arduino IDE may contain many unrelated libraries. They are not PicoLCR build requirements merely because they are installed. In particular, the other Adafruit display, radio, servo, and touchscreen libraries present in the RC3 development IDE are not direct PicoLCR dependencies unless Arduino Library Manager installs one as a transitive dependency.

When Arduino offers required dependencies for an installed library, accept those dependencies. They do not need to be listed as direct PicoLCR requirements unless RC3 includes them directly.

The versions above are the **known-good RC3 versions**. Newer releases may also work, but were not part of the `demo-day-RC3` validation environment.

## 3. Project-local source files

The following headers are part of PicoLCR itself and do not require Library Manager installation:

```text
AD9833_Driver.h
LCR.h
NumberPad.h
```

`AD9833_Driver.h` is retained as a project source file in RC3. Its upstream provenance was still being investigated when this documentation baseline was prepared.

## 4. TFT_eSPI configuration

Installing stock TFT_eSPI is not sufficient by itself. PicoLCR uses a project-specific TFT_eSPI hardware setup for the ILI9341 display.

RC3 contains the required configuration files:

```text
TFT_eSPI/User_Setup_Select.h
TFT_eSPI/User_Setups/Setup60a_RP2040_ILI9341.h
```

The RC3 `User_Setup_Select.h` selects:

```cpp
#include <User_Setups/Setup60a_RP2040_ILI9341.h>
```

The supplied Setup60a configuration selects the ILI9341 driver and configures the Pico display SPI interface as:

| Signal | GPIO |
|---|---:|
| TFT MISO | GP12 |
| TFT MOSI | GP11 |
| TFT SCLK | GP10 |
| TFT CS | GP13 |
| TFT DC | GP15 |
| TFT RESET | GP14 |
| TFT SPI port | SPI1 |

The FT6206 touchscreen is I2C-based and does **not** use TFT_eSPI's optional SPI touch support.

### Installing the PicoLCR TFT_eSPI setup

After installing TFT_eSPI, copy the PicoLCR setup files into the installed TFT_eSPI library, preserving their relative locations. Back up any existing files first if that Arduino installation is also used for other TFT_eSPI projects.

Conceptually:

```text
PicoLCR/TFT_eSPI/User_Setup_Select.h
    -> <Arduino libraries>/TFT_eSPI/User_Setup_Select.h

PicoLCR/TFT_eSPI/User_Setups/Setup60a_RP2040_ILI9341.h
    -> <Arduino libraries>/TFT_eSPI/User_Setups/Setup60a_RP2040_ILI9341.h
```

The repository copies are the RC3 reference versions. A later TFT_eSPI reinstall or update may overwrite `User_Setup_Select.h`, so recheck this configuration if the display stops working after a library update.

## 5. Wi-Fi configuration

`WebTask.ino` contains the Wi-Fi configuration used by the Pico W web interface.

For normal station mode, configure the SSID and password values in the source before building for a new network. PicoLCR also contains a conditional access-point configuration path.

At runtime the active address is displayed on the LCR **Settings > About** screen and is also used by the web interface. The serial/debug output reports the address after Wi-Fi connects.

## 6. Build assumptions

The RC3 build expects:

- Raspberry Pi Pico W / RP2040 Arduino support from the Arduino-Pico core.
- The four external Arduino libraries listed above for the normal Pico W build.
- The PicoLCR-specific TFT_eSPI configuration installed into TFT_eSPI.
- All RC3 project `.ino` and `.h` files present in the same Arduino sketch/project directory as provided by the release.
- A working USB connection and the appropriate Pico W board/port selected in Arduino IDE.

The source also uses RP2040-specific ADC, DMA, PWM, clock, multicore, Wi-Fi, and networking facilities. It is therefore not intended to compile unchanged against a generic Arduino core for another MCU family.

## 7. Clean-install checklist

For a new development machine:

1. Install Arduino IDE.
2. Add the Earle Philhower RP2040 Boards Manager URL.
3. Install **Arduino-Pico 6.4.0** for the known-good RC3 environment.
4. Select **Raspberry Pi Pico W**.
5. Install **TFT_eSPI 2.5.43** by Bodmer.
6. Install **Adafruit FT6206 Library 1.1.1** and any dependencies requested by Library Manager.
7. Install **WebSockets 2.7.2** by Markus Sattler.
8. Install **arduinoFFT 2.0.4** by Enrique Condes.
9. Copy the RC3 `TFT_eSPI/User_Setup_Select.h` into the installed TFT_eSPI library.
10. Copy `Setup60a_RP2040_ILI9341.h` into TFT_eSPI's `User_Setups` directory.
11. Configure the Wi-Fi credentials used by the build.
12. Open/build the PicoLCR sketch.
13. Resolve any missing-header error before changing application source; it normally indicates a missing library, board core, or TFT_eSPI configuration file.
14. Upload to the Pico W and verify the TFT, FT6206 touch interface, and Wi-Fi startup.

If building the conditional Waveshare RP2040 Zero target, also install Adafruit NeoPixel.

## 8. Dependency troubleshooting

### `TFT_eSPI.h: No such file or directory`

Install **TFT_eSPI** through Library Manager.

### `User_Setups/Setup60a_RP2040_ILI9341.h: No such file or directory`

Copy the RC3 `Setup60a_RP2040_ILI9341.h` file into the installed TFT_eSPI `User_Setups` directory.

### Display compiles but has incorrect pins or does not initialize

Verify that the installed TFT_eSPI `User_Setup_Select.h` is the PicoLCR version and that it selects `Setup60a_RP2040_ILI9341.h`.

### `Adafruit_FT6206.h: No such file or directory`

Install **Adafruit FT6206 Library** and accept its required dependencies.

### `Adafruit_NeoPixel.h: No such file or directory`

This header is only required by RC3 when building the conditional `ARDUINO_WAVESHARE_RP2040_ZERO` target. It is not required for the normal Raspberry Pi Pico W build. If that target is intentional, install **Adafruit NeoPixel**.

### `arduinoFFT.h: No such file or directory`

Install **arduinoFFT**. If a newer release has changed its API, use a version compatible with the RC3 source or update the RC3 FFT calls deliberately.

### `WebSocketsServer.h: No such file or directory`

Install **WebSockets** by Markus Sattler. RC3 was validated with version **2.7.2**.

### `WiFi.h`, `WebServer.h`, `LEAmDNS.h`, or `hardware/*.h` missing

These are expected from the RP2040 Arduino-Pico environment. Verify that the Earle Philhower RP2040 core is installed and that the build is targeting the Raspberry Pi Pico W rather than a different Arduino platform.

### TFT_eSPI warnings about optional touch support

RC3 uses the Adafruit FT6206 I2C touchscreen rather than TFT_eSPI's SPI touch support. The supplied Setup60a configuration intentionally disables that optional TFT_eSPI touch path.

## 9. RC3 dependency summary

```text
Arduino IDE
└── Earle Philhower Arduino-Pico 6.4.0
    └── Raspberry Pi Pico W

Arduino libraries -- normal Pico W build
├── TFT_eSPI 2.5.43 -- Bodmer
│   └── PicoLCR Setup60a_RP2040_ILI9341 configuration
├── Adafruit FT6206 Library 1.1.1 -- Adafruit
├── WebSockets 2.7.2 -- Markus Sattler
└── arduinoFFT 2.0.4 -- Enrique Condes

Conditional alternate-target dependency
└── Adafruit NeoPixel -- only for ARDUINO_WAVESHARE_RP2040_ZERO

PicoLCR local source
├── AD9833_Driver.h
├── LCR.h / LCR.ino
└── NumberPad.h / NumberPad.ino
```

## 10. Baseline and maintenance

This guide describes `demo-day-RC3`. When dependencies, board-core versions, display configuration, or build settings change, update this document with the firmware release that introduced the change.
