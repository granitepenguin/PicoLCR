# Hardware Interface

## Authority and status

This document summarizes the **Rev G** breadboard reference. Rev G states that the pin/interface cleanup does not change the verified Rev F analog topology. Its G5 section is the authoritative consolidated Rev G netlist and pin map.

Hardware status terms are preserved:

- **VERIFIED** — directly continuity- and/or scope-verified.
- **FUNCTIONALLY VERIFIED** — transfer behavior verified against the expected function.
- **PREVIOUSLY TRACED** — older tracing retained but not repeated in the latest revision.
- **EXPERIMENTAL** — working prototype modification not yet frozen.
- **TO VERIFY** — incomplete or not positively traced.

## Major analog signal chain

### Excitation

The AD9833 drives the OPA2192 excitation servo rather than driving the DUT directly. The Rev F/G topology retains the experimental AC-coupling/bias network that removes the AD9833 DC midpoint before the servo.

Conceptually:

```text
AD9833
  -> AC coupling / bias
  -> OPA2192 H_CUR servo
  -> MAX4582-V selectable Rref
  -> H_CUR / DUT-HIGH
  -> DUT
  -> DUT-LOW
```

`H_CUR` and `DUT-HIGH` are the same electrical node.

### Voltage measurement path

```text
H_CUR / DUT-HIGH -> OPA-V high buffer --+
                                           -> OPA-V differential stage
DUT-LOW          -> OPA-V low buffer  --+       -> voltage PGA / OPA-I A
                                                   -> OPA-OLD B conditioner
                                                   -> GP27 / ADC1 / V_MEAS
```

The voltage PGA uses a MAX4052-controlled feedback network. Nominal selectable gains are 1x, 5x, 25x, and 101x; firmware calibration can characterize effective gain/phase behavior.

### Current measurement path

The verified production-style current path is more complex than a single raw TIA:

```text
DUT-LOW
  -> OPA-OLD D TIA + MAX4582-I feedback
  -> OPA-OLD C TIA-output buffer
  -> OPA-I D difference stage (with DUT-LOW buffer branch)
  -> OPA-I B / MAX4052-I current PGA
  -> OPA-OLD A current ADC conditioner
  -> GP26 / ADC0 / I_MEAS
```

Rev G retains the warning that the production-style DUT-to-ADC transfer equation still requires full derivation; the documentation should not imply that unresolved analog-model work has been completed.

## Rref / TIA range control

Two MAX4582 devices share the same range-select lines so the excitation-side Rref and current-side TIA feedback state change together.

RC3 firmware feedback presets contain:

| Nominal | Measured physical Rf | Effective firmware resistance |
|---:|---:|---:|
| 100 Ohm | 102.3 Ohm | 100.75 Ohm |
| 1 kOhm | 1001 Ohm | 1024.05 Ohm |
| 10 kOhm | 10.12 kOhm | 10081.92 Ohm |
| 100 kOhm | 97.9 kOhm | 99217.90 Ohm |

Production hardware should use its own characterized/calibrated values.

## Pico/Pico W pin allocation — Rev G

| GPIO | Physical pin | Function |
|---|---:|---|
| GP0 | 1 | Scope PWM |
| GP1 | 2 | Unused in normal build |
| GP2 | 4 | Scope DDS |
| GP3 | 5 | AD9833 FSYNC |
| GP4 | 6 | FT6206 SDA |
| GP5 | 7 | FT6206 SCL |
| GP6 | 9 | AD9833 SCLK |
| GP7 | 10 | AD9833 SDATA |
| GP8 | 11 | LCR RANGE_SEL_A |
| GP9 | 12 | LCR RANGE_SEL_B |
| GP10 | 14 | TFT SPI1 SCLK |
| GP11 | 15 | TFT SPI1 MOSI |
| GP12 | 16 | TFT SPI1 MISO |
| GP13 | 17 | TFT CS |
| GP14 | 19 | TFT RESET |
| GP15 | 20 | TFT DC |
| GP16 | 21 | Scope CH0 AC/DC switch |
| GP17 | 22 | Scope CH1 AC/DC switch |
| GP18 | 24 | Voltage PGA A |
| GP19 | 25 | Voltage PGA B |
| GP20 | 26 | Current PGA A |
| GP21 | 27 | Current PGA B |
| GP22 | 29 | Scope frequency-counter input |
| GP26 / ADC0 | 31 | Scope CH0 / LCR I_MEAS |
| GP27 / ADC1 | 32 | Scope CH1 / LCR V_MEAS |
| GP28 / ADC2 | 34 | Serial1 TX debug output |

### Peripheral grouping

```text
SPI0 / AD9833: GP3 FSYNC, GP6 SCLK, GP7 SDATA
SPI1 / ILI9341: GP10 SCLK, GP11 MOSI, GP12 MISO, GP13 CS, GP14 RESET, GP15 DC
I2C / FT6206: GP4 SDA, GP5 SCL
LCR control: GP8, GP9, GP18, GP19, GP20, GP21
Debug UART: GP28 TX only
```

## Rev G conflict cleanup

Rev G resolved three important digital-interface conflicts:

- GP0 remains Scope PWM; debug Serial1 TX moved to GP28.
- obsolete TFT_eSPI resistive `TOUCH_CS` ownership of GP9 was removed because touch is FT6206/I2C; GP9 belongs to `RANGE_SEL_B`.
- inherited Scope physical-button assignments on GP18–GP21 were removed; those pins now belong to the LCR voltage/current PGA selectors.

## Known remaining hardware/documentation work

Rev G explicitly leaves several items open, including OPA-V section D usage, the complete VREF source/divider map, exact low/mid MAX4582-V values where not measured, higher current-PGA gain characterization, reconciliation of the OPA-OLD A transfer discrepancy, derivation of the production-style DUT-to-ADC transfer equation, and final absolute magnitude/phase calibration.
