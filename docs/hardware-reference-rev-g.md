# PicoLCR Breadboard Prototype --- Rev G

**Project:** PicoLCR breadboard analog front end\
**Revision:** Rev G\
**Last updated:** 2026-11-26\
**Purpose:** Reproducible wiring, bring-up, regression, and
troubleshooting reference.

> **Important:** This breadboard is an approximation of the production
> hardware. Connections are labeled **VERIFIED**, **PREVIOUSLY TRACED**,
> or **TO VERIFY** so inferred or older information is not mistaken for
> current measured wiring.

## Status legend

  ---------------------------------------------------------------------
  Status                             Meaning
  ---------------------------------- ----------------------------------
  **VERIFIED**                       Electrically measured and/or
                                     scope-verified in the current
                                     working configuration.

  **PREVIOUSLY TRACED**              Physically traced earlier but not
                                     reverified during the latest
                                     troubleshooting session.

  **TO VERIFY**                      Still needs documentation or
                                     reconciliation with earlier PGA
                                     notes.
  ---------------------------------------------------------------------

## 1. Known-good regression configuration

  Parameter               Value
  ----------------------- ------------------------------------
  DUT                     \~52--53 nF nonpolarized capacitor
  Excitation              1 kHz
  Current feedback        Manual 100 kΩ
  Effective firmware Rf   \~99.218 kΩ
  Voltage PGA             1×
  Current PGA             1×
  Analog rails            ±3.5 V
  VREF                    \~1.3--1.34 V

Expected:

``` text
I_MEAS amplitude: ~642–643 ADC counts
V_MEAS amplitude: ~38–39 ADC counts
V-I phase:        ~+90–91 degrees

|Z|:              ~3.0 kΩ
phase:            ~-89 degrees
C:                ~52–53 nF
```

**Status: VERIFIED**

## 2. Power

``` text
ADK +3.5 V  ─────► analog V+
ADK COM/0 V ─────► circuit GND
ADK -3.5 V  ─────► analog V-
```

All OPA4192 devices:

``` text
pin 4  = +3.5 V
pin 11 = -3.5 V
```

Devices: `OPA-V`, `OPA-I`, `OPA-OLD`.

Power-off reference:

``` text
OPAs removed:   +rail ↔ -rail ≈ 16 MΩ
OPAs installed: +rail ↔ -rail ≈ 1 MΩ
```

**Critical warning:** a misplaced jumper at the OPA-OLD pin-4/+V row
previously connected +3.5 V to the -3.5 V rail and caused supply
overcurrent.

**Status: VERIFIED**

## 3. OPA4192 pinout

``` text
          ┌─────────────────┐
OUT A     │ 1            14 │ OUT D
-IN A     │ 2            13 │ -IN D
+IN A     │ 3            12 │ +IN D
V+        │ 4            11 │ V-
+IN B     │ 5            10 │ +IN C
-IN B     │ 6             9 │ -IN C
OUT B     │ 7             8 │ OUT C
          └─────────────────┘
```

## 4. DUT and excitation path

Rev C does **not** drive DUT-HIGH directly from the AD9833. The AD9833
drives the OPA2192 H_CUR servo, which drives DUT-HIGH through the selected
MAX4582-V Rref path.

``` text
AD9833 OUT ──► OPA2192 pin 3 (+)
                    │
              OPA2192 pin 1 OUT
                    │
                    ▼
                MAX4582-V
              selectable Rref
                    │
                    ▼
             H_CUR / DUT-HIGH ─── DUT ─── DUT-LOW
                    │
                    └────────────► OPA2192 pin 2 (-)
```

`H_CUR` and `DUT-HIGH` are the same electrical node. The OPA2192 servo
drives through the selected Rref until H_CUR follows the AD9833 reference
waveform.

Neither DUT terminal is directly grounded. A nonpolarized capacitor may
be installed either direction.

**Status: VERIFIED**

## 5. OPA-V voltage front end

### 5.1 DUT-LOW buffer

``` text
DUT-LOW ──10k──► pin 5 (+)
pin 6 (-) ─────┐
pin 7 OUT ─────┘
```

Measured: DUT-LOW \~629.7 mVpp; pin 7 \~625.2 mVpp; \~2.4° scope
difference.

**Status: VERIFIED**

### 5.2 DUT-HIGH buffer

``` text
DUT-HIGH ──10k──► pin 10 (+)
pin 9 (-) ──────┐
pin 8 OUT ──────┘
```

Measured: DUT-HIGH \~637 mVpp; pin 8 \~636 mVpp; \~2.3° scope
difference.

**Status: VERIFIED**

### 5.3 Differential amplifier

``` text
pin 7 ──10k──► pin 2 (-)
pin 1 ──10k──► pin 2 (-)

pin 8 ──10k──► pin 3 (+)
pin 3 ──10k──► GND

pin 1 = differential voltage output
pin 1 also connects directly to OPA-I pin 3
```

Before subtraction:

``` text
pin 8 ~641 mVpp
pin 7 ~633 mVpp
phase difference ~9.5°
WaveForms Math (pin8-pin7) ~146.5 mVpp
```

### Critical intermittent connection

``` text
OPA-V pin 8 ──10k── OPA-V pin 3
```

Faulted measurement: \~500 kΩ.\
Repaired measurement: \~10 kΩ.

With the fault, OPA-V pin 1 was \~626 mVpp and GP26/GP27 became nearly
in phase. After repair, OPA-V pin 1 fell to \~100 mVpp and the expected
\~90° measurement relationship returned.

**Status: VERIFIED**

## 6. MAX4582 current autorange / TIA feedback (Rev A baseline)

Control:

``` text
pin 9  → Pico physical pin 12
pin 10 → Pico physical pin 11
```

Analog:

``` text
pin 11 → 100k → OPA-OLD pin 13
pin 12 → 100Ω → OPA-OLD pin 13
pin 13 → OPA-OLD pin 14
pin 14 → 1k   → OPA-OLD pin 13
pin 15 → 10k  → OPA-OLD pin 13
```

Power:

``` text
pin 6  → GND
pin 7  → negative analog rail
pin 8  → GND
pin 16 → positive analog rail
```

Firmware effective Rf values:

``` text
100 Ω   → 100.75 Ω
1 kΩ    → 1024.05 Ω
10 kΩ   → 10081.92 Ω
100 kΩ  → 99217.90 Ω
```

**Status: PREVIOUSLY TRACED**

## 7. OPA-OLD

### 7.1 A --- current ADC conditioner / GP26

``` text
OPA-I pin 7 ──~31k──► OPA-OLD pin 2 (-)
OPA-OLD pin 1 ──10k─► OPA-OLD pin 2 (-)
VREF ───────────────► OPA-OLD pin 3 (+)
OPA-OLD pin 1 ──────► GP26 / ADC0
```

Measured gain \~-1/3; phase inversion \~175--178°. This agrees with the
firmware current correction of approximately `-3.14`.

**Status: VERIFIED**

### 7.2 B --- voltage ADC conditioner / GP27

``` text
OPA-I pin 1 ──22k────────► OPA-OLD pin 6 (-)
OPA-OLD pin 7 ──10k─4.7k► OPA-OLD pin 6 (-)
VREF ───────────────────► OPA-OLD pin 5 (+)
OPA-OLD pin 7 ──────────► GP27 / ADC1
```

Nominal `Rin = 22 kΩ`, `Rf = 14.7 kΩ`.

Measured:

``` text
OPA-I pin 1 ~626 mVpp
OPA-OLD pin 7 ~439 mVpp
gain ~-0.70
phase inversion ~177°

pin 5 ~1.34 V
pin 6 ~1.34 V
pin 7 ~2.18–2.27 V DC
```

**Status: VERIFIED**

### 7.3 C

``` text
pin 9 (-)  → pin 8
pin 10 (+) → 10k → pin 14
pin 8 OUT  → 10k → OPA-I pin 12
```

**Status: PREVIOUSLY TRACED**

### 7.4 D --- TIA/current feedback

``` text
pin 12 (+) → GND
pin 13 (-) → 22k → DUT-LOW
pin 13 (-) → selectable MAX4582 feedback resistors
pin 14 OUT → 10k → pin 10
pin 14 OUT → MAX4582 pin 13
```

**Status: PREVIOUSLY TRACED**

## 8. VREF

``` text
VREF ≈ 1.3–1.34 V
VREF → OPA-OLD pin 3 (+)
VREF → OPA-OLD pin 5 (+)
```

**Status: VERIFIED for destinations above.**\
Full divider component/rail map: **TO VERIFY**.

## 9. OPA-I

Verified downstream outputs:

``` text
OPA-I pin 7 → ~31k → OPA-OLD pin 2 → OPA-OLD pin 1 → GP26
OPA-I pin 1 → 22k  → OPA-OLD pin 6 → OPA-OLD pin 7 → GP27
```

### OPA-I C

``` text
pin 10 (+) → 10k → DUT-LOW
pin 9 (-)  → pin 8
pin 8 OUT  → pin 9
pin 8 OUT  → 10k → pin 13
```

**Status: PREVIOUSLY TRACED**

### OPA-I D

``` text
pin 12 (+) → 10k → GND
pin 12 (+) → 10k → OPA-OLD pin 8
pin 13 (-) → 10k → pin 14
pin 13 (-) → 10k → pin 8
```

**Status: PREVIOUSLY TRACED**

OPA-I A/B and the complete PGA/MAX4052 topology must be imported from
the earlier PGA tracing rather than inferred.

**Status: TO VERIFY / IMPORT**

## 10. Pico ADC connections

``` text
GP26 / ADC0 ◄── OPA-OLD pin 1
GP27 / ADC1 ◄── OPA-OLD pin 7
```

**Status: VERIFIED**

## 11. Signal-chain overview

``` text
                         AD9833
                            │
                         DUT-HIGH
                            │
                           DUT
                            │
                         DUT-LOW
                            │
          ┌─────────────────┴─────────────────┐
          │                                   │
     VOLTAGE PATH                        CURRENT PATH
          │                                   │
      OPA-V buffers                       TIA/MAX4582
          │                                   │
   OPA-V differential                         │
          │                                   │
          └──────────► PGA network ◄──────────┘
                           │
                    ┌──────┴──────┐
                    │             │
                OPA-I pin 1   OPA-I pin 7
                    │             │
                  22k           ~31k
                    │             │
               OPA-OLD B     OPA-OLD A
                    │             │
                   GP27          GP26
                    └──────┬──────┘
                           │
                      Pico ADC/DSP
```

## 12. Bring-up checklist

### Power off

-   [ ] Disconnect ADK from breadboard.
-   [ ] Confirm +rail ↔ -rail is not a low-resistance short.
-   [ ] Verify OPA4192 orientation.
-   [ ] Verify pin 4 → +3.5 V and pin 11 → -3.5 V.
-   [ ] Verify OPA-V pin 8 ↔ pin 3 ≈ 10 kΩ.

### Initial power

-   [ ] Apply ±3.5 V.
-   [ ] Confirm supply does not current-limit.
-   [ ] Verify OPA pin 4 ≈ +3.5 V and pin 11 ≈ -3.5 V.
-   [ ] Verify VREF ≈ 1.3--1.34 V.
-   [ ] Verify OPA-OLD pins 3 and 5 ≈ VREF.

### Voltage front end

-   [ ] DUT-HIGH vs OPA-V pin 8: nearly identical.
-   [ ] DUT-LOW vs OPA-V pin 7: nearly identical.
-   [ ] Pin 8 vs pin 7 with known capacitor: \~9.5°.
-   [ ] `Math = C1-C2` may be used to inspect the differential signal.
-   [ ] OPA-V pin 1 should be the small differential output.

### ADC conditioners

-   [ ] OPA-I pin 7 vs OPA-OLD pin 1: clean, inverted, gain \~-1/3.
-   [ ] OPA-I pin 1 vs OPA-OLD pin 7: clean, inverted, gain \~-0.70.

### End-to-end capacitor regression

-   [ ] Install \~52--53 nF capacitor between DUT-HIGH and DUT-LOW.
-   [ ] 1 kHz excitation.
-   [ ] Manual 100 kΩ feedback.
-   [ ] PGA-V = 1×.
-   [ ] PGA-I = 1×.
-   [ ] GP26 vs GP27 should be \~90--91° apart.
-   [ ] Firmware should report \~3.0 kΩ, \~-89°, \~52--53 nF.

## 13. Troubleshooting shortcuts

### Supply overcurrent

Check for a +rail/-rail short. Historical cause: misplaced jumper at
OPA-OLD pin-4/+V row.

### Both ADC channels bad

Check VREF at OPA-OLD pins 3 and 5.

### Capacitor appears resistive / GP26 and GP27 nearly in phase

First check:

``` text
OPA-V pin 8 ──10k── OPA-V pin 3
```

This connection has already failed intermittently.

### Behavior changes when touching an OPA adapter

Inspect/reflow TSSOP-to-DIP adapter solder joints. OPA-OLD A/B
previously showed intermittent behavior that stabilized after reflow.

## 14. Connection table

  --------------------------------------------------------------------------
  From         Component/path   To           Function         Status
  ------------ ---------------- ------------ ---------------- --------------
  AD9833       direct           DUT-HIGH     Excitation       VERIFIED
  output                                                      

  DUT-HIGH     DUT              DUT-LOW      DUT              VERIFIED

  DUT-HIGH     10 kΩ            OPA-V pin 10 High buffer      VERIFIED
                                             input            

  OPA-V pin 10 follower         OPA-V pin 8  Buffered         VERIFIED
                                             DUT-HIGH         

  DUT-LOW      10 kΩ            OPA-V pin 5  Low buffer input VERIFIED

  OPA-V pin 5  follower         OPA-V pin 7  Buffered DUT-LOW VERIFIED

  OPA-V pin 8  10 kΩ            OPA-V pin 3  Differential +   VERIFIED
                                             input            

  OPA-V pin 3  10 kΩ            GND          Differential     VERIFIED
                                             divider          

  OPA-V pin 7  10 kΩ            OPA-V pin 2  Differential -   VERIFIED
                                             input            

  OPA-V pin 1  10 kΩ            OPA-V pin 2  Differential     VERIFIED
                                             feedback         

  OPA-V pin 1  direct           OPA-I pin 3  Voltage path     VERIFIED

  OPA-I pin 7  \~31 kΩ          OPA-OLD pin  Current          VERIFIED
                                2            conditioner      
                                             input            

  OPA-OLD pin  10 kΩ            OPA-OLD pin  Current feedback VERIFIED
  1                             2                             

  VREF         direct           OPA-OLD pin  Current          VERIFIED
                                3            reference        

  OPA-OLD pin  direct           GP26         Current ADC      VERIFIED
  1                                                           

  OPA-I pin 1  22 kΩ            OPA-OLD pin  Voltage          VERIFIED
                                6            conditioner      
                                             input            

  OPA-OLD pin  10 kΩ + 4.7 kΩ   OPA-OLD pin  Voltage feedback VERIFIED
  7                             6                             

  VREF         direct           OPA-OLD pin  Voltage          VERIFIED
                                5            reference        

  OPA-OLD pin  direct           GP27         Voltage ADC      VERIFIED
  7                                                           

  DUT-LOW      22 kΩ            OPA-OLD pin  TIA input        PREVIOUSLY
                                13                            TRACED

  MAX4582 pin  100 Ω            OPA-OLD pin  TIA range        PREVIOUSLY
  12                            13                            TRACED

  MAX4582 pin  1 kΩ             OPA-OLD pin  TIA range        PREVIOUSLY
  14                            13                            TRACED

  MAX4582 pin  10 kΩ            OPA-OLD pin  TIA range        PREVIOUSLY
  15                            13                            TRACED

  MAX4582 pin  100 kΩ           OPA-OLD pin  TIA range        PREVIOUSLY
  11                            13                            TRACED

  MAX4582 pin  direct           OPA-OLD pin  Feedback common  PREVIOUSLY
  13                            14                            TRACED
  --------------------------------------------------------------------------

## 15. Remaining documentation work

-   [ ] Import complete PGA-V/MAX4052 wiring from earlier PGA tracing.
-   [ ] Import complete PGA-I/MAX4052 wiring from earlier PGA tracing.
-   [ ] Complete OPA-I A/B map.
-   [ ] Document full VREF divider.
-   [ ] Map Pico physical pins to GPIO identifiers.
-   [ ] Add AD9833 pin mapping.
-   [ ] Add labeled overall and close-up breadboard photos.
-   [ ] Add complete continuity checklist.
-   [ ] Record measured resistor values/tolerances where calibration
    depends on them.
-   [ ] Document production-board differences.

## 16. Revision notes

### Rev A --- 2026-11-14

-   Consolidated recovered breadboard wiring.
-   Verified OPA-OLD A/B ADC conditioners.
-   Verified OPA-V high/low buffers and differential amplifier.
-   Found and repaired intermittent OPA-V pin 8 → 10 kΩ → pin 3
    connection.
-   Found accidental analog rail short caused by misplaced jumper.
-   Reflowed OPA-OLD adapter to stabilize intermittent A/B behavior.
-   Restored known-good capacitor result of approximately 3.0 kΩ, -89°,
    52--53 nF.
-   Established \~90--91° GP26/GP27 phase separation as the primary
    end-to-end capacitor regression check.

------------------------------------------------------------------------

# Rev B Hardware Addendum

This section records the hardware changes made after the Rev A baseline.
Where this section conflicts with an earlier Rev A description, **the
Rev B wiring below is authoritative for the current breadboard**.

## B1. Rev B architecture changes

Rev B makes the breadboard substantially closer to the production analog
architecture:

``` text
AD9833
   │
   ▼
OPA2192 H_CUR servo
   │
   ▼
MAX4582-V selectable Rref
   │
   ▼
H_CUR / DUT-HIGH
   │
  DUT
   │
DUT-LOW
   │
   ├────────► voltage measurement chain
   │
   └────────► TIA / MAX4582-I current chain
```

Both MAX4582 devices now use production-style **X \|\| Y parallel
switching** and share the same range-select control lines.

**Status: VERIFIED**

## B2. H_CUR and DUT-HIGH

`H_CUR` is the circuit/net name. `DUT-HIGH` is the physical high
terminal of the DUT connected to that same electrical node.

``` text
                         H_CUR net
                            │
                            ├────► OPA2192 pin 2 (-)
                            │
                            ├─10k─► OPA-V pin 10 (+)
                            │
                            ● DUT-HIGH
                            │
                           DUT
                            │
                            ● DUT-LOW
```

There is not a separate series connection between H_CUR and DUT-HIGH;
they are the same node.

**Status: VERIFIED**

## B3. OPA2192IDR H_CUR servo

Breadboard device:

``` text
Texas Instruments OPA2192IDR
dual op amp
SOIC-8
```

Pinout:

``` text
             OPA2192
          ┌───────────┐
OUT A   1 │           │ 8  V+
-IN A   2 │           │ 7  OUT B
+IN A   3 │           │ 6  -IN B
V-      4 │           │ 5  +IN B
          └───────────┘
```

Power:

``` text
pin 8 → +3.5 V
pin 4 → -3.5 V
```

Unused channel B:

``` text
pin 5 (+) → GND
pin 6 (-) → pin 7 OUT
```

Verified idle output:

``` text
pin 7 ≈ 0 V
```

### Channel A wiring

The Rev A direct connection:

``` text
AD9833 OUT ─────────► DUT-HIGH
```

is removed.

Rev B:

``` text
AD9833 OUT ─────────────► OPA2192 pin 3 (+)

OPA2192 pin 1 OUT
        │
        ▼
   selectable Rref
        │
        ▼
 H_CUR / DUT-HIGH
        │
        ├──────────────► OPA2192 pin 2 (-)
        ├──10k─────────► OPA-V pin 10 (+)
        └──────────────► DUT high terminal
```

The OPA2192 drives through Rref until the sensed H_CUR voltage follows
the requested AD9833 waveform.

### Fixed 98 kΩ validation

Before MAX4582-V was inserted, the servo was tested with a fixed 98 kΩ
Rref.

No DUT:

``` text
AD9833 / pin 3: ~648 mVpp
H_CUR / pin 2:  ~644 mVpp
phase:           ~2.3°
```

With nominal 47 nF DUT:

``` text
AD9833 / pin 3: ~641 mVpp
H_CUR / pin 2:  ~644 mVpp
phase:           ~2.3°
```

Drive behavior with the capacitor installed:

``` text
OPA2192 pin 1: ~3.52 Vpp
H_CUR:         ~0.64 Vpp
pin1-H_CUR:    ~2.91 Vpp
```

**Status: VERIFIED**

## B4. MAX4582-I --- Rev B current-side configuration

The current-side MAX4582 was changed from the Rev A X-only arrangement
to production-style X/Y parallel switching.

Power/control:

``` text
pin 16 → +3.5 V
pin 7  → -3.5 V
pin 8  → GND
pin 6  → GND

pin 10 (A) → RANGE_SEL_A
pin 9  (B) → RANGE_SEL_B
```

Parallel connections:

``` text
X0 pin 12 ↔ Y0 pin 1
X1 pin 14 ↔ Y1 pin 5
X2 pin 15 ↔ Y2 pin 2
X3 pin 11 ↔ Y3 pin 4

X common pin 13 ↔ Y common pin 3
```

Common pair:

``` text
pins 13+3 → OPA-OLD pin 14
```

Selected feedback resistor returns to:

``` text
OPA-OLD pin 13
```

Actual installed Rev B resistors:

  Range   MAX channels     Installed Rf
  ------- -------------- --------------
  0       X0             
  1       X1             
  2       X2             
  3       X3             

The exact values are adequate for prototype validation. Final production
hardware will require its own calibration.

The firmware currently still reports the older effective-Rf calibration
values:

``` text
100 Ω   → 100.75 Ω
1 kΩ    → 1024.05 Ω
10 kΩ   → 10081.92 Ω
100 kΩ  → 99217.90 Ω
```

These should be considered **pre-Rev-B calibration constants** until
calibration is repeated.

After the X\|\|Y conversion, the existing capacitor regression continued
to work and the high-range I_MEAS remained approximately 640--650 ADC
counts.

**Status: VERIFIED**

## B5. MAX4582-V --- selectable Rref network

MAX4582-V uses the same production-style X/Y parallel topology.

Power/control:

``` text
pin 16 → +3.5 V
pin 7  → -3.5 V
pin 8  → GND
pin 6  → GND

pin 10 (A) → RANGE_SEL_A
pin 9  (B) → RANGE_SEL_B
```

`RANGE_SEL_A` and `RANGE_SEL_B` are shared with MAX4582-I.

Parallel channels:

``` text
X0 pin 12 ↔ Y0 pin 1
X1 pin 14 ↔ Y1 pin 5
X2 pin 15 ↔ Y2 pin 2
X3 pin 11 ↔ Y3 pin 4

X common pin 13 ↔ Y common pin 3
```

Common pair:

``` text
MAX4582-V pins 13+3 → OPA2192 pin 1 OUT
```

Each selected channel then passes through its Rref resistor to:

``` text
H_CUR / DUT-HIGH
```

Conceptually:

``` text
OPA2192 pin 1
      │
MAX pins 13+3
      │
 selected Xn||Yn
      │
    Rref
      │
      ▼
H_CUR / DUT-HIGH
```

### Rev B Rref values

  Range   MAX channels     Breadboard Rref Status
  ------- -------------- ----------------- --------
  0       X0                               Y0
  1       X1                               Y1
  2       X2                               Y2
  3       X3                               Y3

The exact low/mid resistor values should be recorded during the final
continuity/calibration pass. Exact decade values are not required for
prototype functional validation.

## B6. MAX4582-V scope validation

Test:

``` text
DUT = nominal 47 nF capacitor
frequency = 1 kHz

C1 → OPA2192 pin 1 OUT
C2 → H_CUR / OPA2192 pin 2
M1 → C1 - C2
```

Measured:

       Rref   OPA2192 pin 1          H_CUR          C1-C2
  --------- --------------- -------------- --------------
    \~100 Ω    \~651.6 mVpp   \~647.2 mVpp    \~63.0 mVpp
       1 kΩ    \~677.3 mVpp   \~650.8 mVpp    \~88.6 mVpp
      10 kΩ    \~948.2 mVpp   \~643.5 mVpp   \~352.2 mVpp
      98 kΩ      \~3.50 Vpp   \~643.5 mVpp     \~2.89 Vpp

The important result is that H_CUR remains approximately 0.64--0.65 Vpp
while the OPA2192 drive requirement increases with Rref.

The switched 98 kΩ path reproduced the earlier fixed-98 kΩ behavior
closely.

**Status: VERIFIED**

## B7. Final ADC scope regression

After adding OPA2192 and MAX4582-V:

``` text
C1 → OPA-OLD pin 1 / GP26
C2 → OPA-OLD pin 7 / GP27
```

Representative measurement:

``` text
GP26:
  ~1.076 Vpp
  ~1.001 kHz
  DC ~1.785 V

GP27:
  ~106 mVpp
  ~1.007 kHz
  DC ~2.043 V

GP26 ↔ GP27 phase:
  ~90.77°
```

This preserves the expected quadrature relationship for the capacitor
DUT.

**Status: VERIFIED**

## B8. End-to-end synchronized autorange validation

Normal firmware autoranging successfully stepped both MAX4582 devices
through all four shared range states without saturation.

Representative full pass:

       Range   I_MEAS   V_MEAS   V-I phase
  ---------- -------- -------- -----------
     \~100 Ω   122.16    35.98      90.62°
        1 kΩ   127.71    36.78      90.74°
       10 kΩ   176.25    35.86      90.51°
    \~100 kΩ   650.81    35.57      90.82°

A particularly important Rev B result is that **V_MEAS remains near
35--36 counts across the range changes**, substantially more stable than
the earlier simplified Rev A drive arrangement.

Representative final measurements:

``` text
|Z|:    approximately 2.6–2.8 kΩ
phase:  approximately -90°
C:      approximately 57–60 nF
```

The DUT is nominally 47 nF. Therefore:

> **Rev B is functionally validated, but absolute calibration remains
> outstanding.**

The current goal is topology and measurement stability, not forcing the
prototype to report the capacitor's nominal marking before calibration.

**Status: VERIFIED**

## B9. Rev B bring-up additions

In addition to the Rev A checks:

### OPA2192

-   [ ] pin 8 ≈ +3.5 V
-   [ ] pin 4 ≈ -3.5 V
-   [ ] unused channel B: pin 5 → GND
-   [ ] unused channel B: pin 6 → pin 7
-   [ ] pin 7 ≈ 0 V
-   [ ] AD9833 OUT → pin 3 (+)
-   [ ] H_CUR → pin 2 (-)

### H_CUR

-   [ ] DUT high lead is on H_CUR.
-   [ ] OPA2192 pin 2 is on H_CUR.
-   [ ] Existing 10 kΩ path from H_CUR to OPA-V pin 10 remains
    installed.
-   [ ] AD9833 is **not** directly connected to H_CUR/DUT-HIGH.

### MAX4582-I

-   [ ] pins 12↔1
-   [ ] pins 14↔5
-   [ ] pins 15↔2
-   [ ] pins 11↔4
-   [ ] pins 13↔3
-   [ ] commons → OPA-OLD pin 14
-   [ ] selected Rf → OPA-OLD pin 13

### MAX4582-V

-   [ ] pins 12↔1
-   [ ] pins 14↔5
-   [ ] pins 15↔2
-   [ ] pins 11↔4
-   [ ] pins 13↔3
-   [ ] commons → OPA2192 pin 1
-   [ ] selected Rref → H_CUR

### Shared range controls

-   [ ] both MAX4582 pin 10 inputs share RANGE_SEL_A
-   [ ] both MAX4582 pin 9 inputs share RANGE_SEL_B
-   [ ] both devices step through the same range state

### Functional regression

With the nominal 47 nF capacitor at 1 kHz:

-   [ ] H_CUR remains approximately 0.64--0.65 Vpp while ranges change.
-   [ ] GP26/GP27 phase remains approximately 90°.
-   [ ] Autorange reaches the high range without saturation.
-   [ ] High-range I_MEAS is approximately 650 counts.
-   [ ] V_MEAS is approximately 35--36 counts.
-   [ ] Calculated phase remains approximately -90°.

## B10. Rev B troubleshooting

### H_CUR does not follow the AD9833 waveform

Check:

``` text
AD9833 OUT → OPA2192 pin 3
H_CUR      → OPA2192 pin 2
OPA2192 pin 1 → MAX4582-V pins 13+3
selected Rref → H_CUR
```

Also verify OPA2192 power and MAX4582-V enable/power.

### Only one side changes range

Check that MAX4582-I and MAX4582-V share the same `RANGE_SEL_A/B` lines.

### H_CUR changes substantially when switching Rref

Check the MAX4582-V X/Y pair for that range and the resistor connection
back to H_CUR.

### Capacitor loses the \~90° final ADC relationship

First verify:

``` text
H_CUR tracking
OPA-V pin 8 → 10k → OPA-V pin 3
VREF
GP26/GP27 conditioner outputs
```

## B11. Rev B connection additions

  ----------------------------------------------------------------------------
  From           Component/path   To             Function       Status
  -------------- ---------------- -------------- -------------- --------------
  AD9833 OUT     direct           OPA2192 pin 3  Servo          VERIFIED
                                                 reference      

  H_CUR          direct           OPA2192 pin 2  Servo feedback VERIFIED

  H_CUR          direct           DUT-HIGH       DUT high       VERIFIED
                                                 terminal       

  H_CUR          10 kΩ            OPA-V pin 10   Existing       VERIFIED
                                                 voltage sense  

  OPA2192 pin 1  direct           MAX4582-V pins Rref drive     VERIFIED
                                  13+3           common         

  MAX4582-V pins \~100 Ω          H_CUR          Rref range 0   VERIFIED
  12+1                                                          

  MAX4582-V pins \~1 kΩ           H_CUR          Rref range 1   VERIFIED
  14+5                                                          

  MAX4582-V pins \~10 kΩ          H_CUR          Rref range 2   VERIFIED
  15+2                                                          

  MAX4582-V pins 98 kΩ            H_CUR          Rref range 3   VERIFIED
  11+4                                                          

  OPA2192 pin 8  direct           +3.5 V         Positive       VERIFIED
                                                 supply         

  OPA2192 pin 4  direct           -3.5 V         Negative       VERIFIED
                                                 supply         

  OPA2192 pin 5  direct           GND            Unused B       VERIFIED
                                                 reference      

  OPA2192 pin 6  direct           OPA2192 pin 7  Unused B       VERIFIED
                                                 follower       

  MAX4582-I pins 102 Ω            OPA-OLD pin 13 Rf range 0     VERIFIED
  12+1                                                          

  MAX4582-I pins 1 kΩ             OPA-OLD pin 13 Rf range 1     VERIFIED
  14+5                                                          

  MAX4582-I pins 10.1 kΩ          OPA-OLD pin 13 Rf range 2     VERIFIED
  15+2                                                          

  MAX4582-I pins 96.7 kΩ          OPA-OLD pin 13 Rf range 3     VERIFIED
  11+4                                                          

  MAX4582-I pins direct           OPA-OLD pin 14 TIA feedback   VERIFIED
  13+3                                           common         
  ----------------------------------------------------------------------------

## B12. Remaining Rev B documentation/calibration work

-   [ ] Record exact installed MAX4582-V low/mid Rref resistor
    measurements.
-   [ ] Recalibrate effective current-side Rf values for the Rev B
    X\|\|Y configuration.
-   [ ] Determine whether V-side Rref values require firmware
    calibration/compensation.
-   [ ] Calibrate absolute impedance/capacitance after hardware topology
    is frozen.
-   [ ] Import/verify complete PGA-V/MAX4052 wiring.
-   [ ] Import/verify complete PGA-I/MAX4052 wiring.
-   [ ] Complete/verify OPA-I A/B map.
-   [ ] Document full VREF divider.
-   [ ] Add explicit Pico GPIO names for all physical-pin references.
-   [ ] Add labeled photographs of the larger Rev B breadboard.

# Rev B Revision Note

### Rev B --- 2026-11-16

-   Transplanted the prototype to a larger breadboard to reduce flying
    wiring.
-   Converted MAX4582-I to production-style X \|\| Y parallel switching.
-   Recorded current-side prototype resistors: 102 Ω, 1 kΩ, 10.1 kΩ,
    96.7 kΩ.
-   Added OPA2192IDR H_CUR servo.
-   Removed the simplified direct AD9833 → DUT-HIGH drive.
-   Defined `H_CUR / DUT-HIGH` as the shared driven DUT node.
-   Added MAX4582-V with production-style X \|\| Y parallel switching.
-   Added selectable Rref ranges of approximately 100 Ω, 1 kΩ, 10 kΩ,
    and 98 kΩ.
-   Shared RANGE_SEL_A/B between current and voltage-side MAX4582
    devices.
-   Verified OPA2192 servo operation with no DUT and with the nominal 47
    nF DUT.
-   Verified all four MAX4582-V channels by scope.
-   Verified GP26/GP27 phase near 90.8°.
-   Verified synchronized four-range firmware autoranging without
    saturation.
-   Observed substantially improved V_MEAS stability.
-   Absolute capacitance calibration remains outstanding; the nominal 47
    nF DUT currently reports approximately 57--60 nF.

---

# Rev C Hardware / Characterization Addendum

**Revision:** Rev E  
**Date:** 2026-11-18

This addendum records corrections and validation performed after Rev B. Where this
section conflicts with Rev B, the Rev C information is authoritative for the
current breadboard.

## C1. Critical common-ground requirement

The ADK power-supply common/ground **must** be connected to the Pico/breadboard
common ground.

A missing ADK-to-system ground connection produced unstable voltage amplitude,
phase, impedance, and capacitance measurements. Restoring the common-ground
connection immediately produced substantially more stable readings across the
four Rf/Rref ranges.

Required connection:

```text
ADK COM / GND ─────────► breadboard common GND
                         │
                         └────────► Pico GND
```

This is a required operating connection, not an optional troubleshooting step.

**Status: VERIFIED / CRITICAL**

## C2. PGA-V control wiring correction

The voltage PGA uses a MAX4052. Rev C corrects a breadboard wiring error in
which both Pico PGA-V select wires had been connected to MAX4052 pin 10.

Correct wiring:

```text
Pico physical pin 24 / GP18 ─────► PGA-V pin 10 (A)
Pico physical pin 25 / GP19 ─────► PGA-V pin  9 (B)
```

Direct voltage measurements verified all four control states:

| Voltage gain | A, pin 10 | B, pin 9 | MAX4052 channel |
|---:|:---:|:---:|:---:|
| 1x | 0 | 0 | 0 |
| 5x | 0 | 1 | 2 |
| 25x | 1 | 1 | 3 |
| 101x | 1 | 0 | 1 |

In B/A notation this is:

```text
1x    BA = 00
5x    BA = 10
25x   BA = 11
101x  BA = 01
```

**Status: VERIFIED**

## C3. PGA-V resistor-network rebuild

The PGA-V resistor network was removed and rebuilt because the previous
breadboard placement was difficult to inspect and contained at least one
incorrect connection. Before the rebuild, a representative measurement from
PGA-V pin 14 to the associated amplifier output was approximately 370 kOhm,
which was inconsistent with the intended network.

After rebuilding, the measured PGA-V resistance-to-ground progression is:

| PGA-V node | Resistance to GND |
|---|---:|
| pins 12 / 1 | ~31 kOhm |
| pins 15 / 2 | ~5.42 kOhm |
| pins 11 / 4 region | ~1.31 kOhm |
| pins 14 / 5 | ~330 Ohm |

Verified direct relationships include:

```text
PGA-V pin 1  ↔ pin 12             direct
PGA-V pin 15 ↔ pin 2              direct
PGA-V pin 14 ↔ pin 5              direct
PGA-V pin 13 ↔ pin 3              direct
PGA-V pin 4  ↔ pins 15/2          ~5 kOhm path
```

Representative measurements from OPA-I pin 1 OUT to the X-side taps:

```text
OPA-I pin 1 → PGA-V pin 12    ~0.2 Ohm
OPA-I pin 1 → PGA-V pin 15    ~23.9 kOhm
OPA-I pin 1 → PGA-V pin 11    ~25.95 kOhm
OPA-I pin 1 → PGA-V pin 14    ~26.1 kOhm
```

Representative measurements from OPA-I pin 1 OUT to the Y-side taps:

```text
OPA-I pin 1 → PGA-V pin 1     ~0.2 Ohm
OPA-I pin 1 → PGA-V pin 2     ~25.62 kOhm
OPA-I pin 1 → PGA-V pin 4     ~30 kOhm
OPA-I pin 1 → PGA-V pin 5     ~30.8 kOhm
```

There is **no trim resistor on the current breadboard PGA-V network**.

**Status: REBUILT / VERIFIED BY CONTINUITY AND FUNCTIONAL TEST**

## C4. Verified OPA-V to OPA-I voltage path

Rev C tracing established the voltage-path topology explicitly.

OPA-V section A:

```text
OPA-V pin 7 ──10k──┐
                   ├── OPA-V pin 2 (-)
OPA-V pin 1 ──10k──┘

OPA-V pin 8 ──10k──┐
                   ├── OPA-V pin 3 (+)
GND ─────────10k───┘
```

OPA-V pin 1 OUT directly drives OPA-I pin 3 (+):

```text
OPA-V pin 1 OUT ─────────► OPA-I pin 3 (+)
```

Scope verification showed the two nodes essentially identical at approximately
343 mV average and 105 mVpp at 1 kHz.

**Status: VERIFIED**

## C5. Verified OPA-I A / PGA-V feedback topology

The voltage PGA amplifier is OPA-I section A:

```text
OPA-I pin 1 OUT ─────────► PGA-V pins 12 / 1
OPA-I pin 2 (-)  ◄──────── PGA-V pins 13 / 3
OPA-I pin 3 (+)  ◄──────── OPA-V pin 1
```

OPA-I pin 2 has no additional breadboard connection beyond PGA-V commons
13 and 3.

At working gain states, the feedback loop maintains OPA-I pin 2 approximately
equal to OPA-I pin 3.

**Status: VERIFIED**

## C6. PGA-V functional gain validation

After correcting the A/B wiring and rebuilding the resistor network:

### 1x

Functional and stable. With the nominal 47 nF DUT at 1 kHz, V_MEAS is typically
approximately 35-37 ADC counts.

### 5x

Functional and substantially improves voltage-channel utilization. A typical
100 kOhm-range result is approximately:

```text
I_MEAS     ~650 ADC counts
V_MEAS     ~217 ADC counts
|Z|        ~3.33 kOhm
C          ~47.6-48.0 nF
phase      approximately -89 degrees
```

This is a major improvement over the earlier 1x result of approximately
57 nF for the same nominal 47 nF DUT.

### 25x

The amplifier peaks/rails with the present DUT/input level. OPA-I pin 1 reaches
approximately +3.5 V while the feedback node drops to approximately 0.13 V.
The MAX4052 itself was verified to select the requested channel correctly.

### 101x

The amplifier also peaks/rails with the present DUT/input level. OPA-I pin 1
reaches approximately +3.5 V while the feedback node drops to approximately
0.03 V. The MAX4052 again selects the requested channel correctly.

A team member who designed/tested the front end independently reported that in
their testing gains above 5x also peaked. Therefore 25x/101x railing with the
current 47 nF / 1 kHz signal is **not presently classified as a hardware fault**.
Those gains are expected to require a sufficiently smaller PGA input signal.

**Status:**

```text
1x     VERIFIED WORKING
5x     VERIFIED WORKING / preferred for current 47 nF test
25x    VERIFIED SELECTABLE; peaks at current signal level
101x   VERIFIED SELECTABLE; peaks at current signal level
```

## C7. MAX4052 switching verification during high-gain tests

For 25x, the selected PGA-V nodes and commons all collapse together near
130 mV, demonstrating that the MAX4052 is passing the selected network node
rather than independently losing one switch half.

For 101x, PGA-V pin 13 follows pin 14 when that state is selected. Earlier
measurements similarly showed pin 13 following pin 12 in the 1x state.

These tests support the conclusion that the high-gain behavior is amplifier
headroom/operating-point behavior rather than a failed MAX4052 select path.

## C8. Rev C characterization baseline

After connecting ADK common ground, before the PGA-V rebuild, a fixed 100 kOhm,
1 kHz, 1x-voltage-PGA run produced a stable baseline approximately characterized
by:

```text
I_MEAS mean       ~650.24 counts
I_MEAS CV         ~0.09%
V_MEAS mean       ~36.40 counts
V_MEAS CV         ~1.5%
V-I phase sigma   ~0.75 degree
|Z| mean          ~2.79 kOhm
C mean            ~56.97 nF
```

After the PGA-V rebuild, 5x voltage gain increased V_MEAS to approximately
217 counts and moved the measured nominal-47-nF DUT to approximately
47.6-48.0 nF without applying an arbitrary capacitance correction factor.

This 5x configuration is the preferred starting point for formal characterization.

## C9. Measurement-model cleanup -- in progress

The firmware measurement model is being revised before formal characterization.
The intended model separates the fundamental complex impedance from series and
parallel equivalent representations.

Fundamental quantities:

```text
|Z|       impedance magnitude, Ohms
phase     impedance phase, degrees
R         Re(Z), Ohms
X         Im(Z), Ohms, signed
```

The sign of X is retained:

```text
X < 0     capacitive
X > 0     inductive
X ~ 0     resistive
```

The old presentation of `-X` is being replaced by signed `X`.

Series-equivalent quantities:

```text
Rs        series resistance
Cs        series capacitance
Ls        series inductance
```

For a capacitor, Rs is the ESR. ESR is therefore not intended to be maintained
as a second independent copy of the fundamental R value.

Parallel-equivalent quantities:

```text
Rp        parallel resistance
Cp        parallel capacitance
Lp        parallel inductance
```

Loss quantities:

```text
Q         quality factor
D         dissipation factor = 1/Q
```

The code structures and equivalent-model calculation are currently being
updated. This work is **IN PROGRESS** and should not yet be treated as a released
Rev C firmware behavior.

## C10. Autorange / autogain -- planned next milestone

Rf/Rref autoranging is already functional. The next firmware milestone is to
combine range selection with independent current- and voltage-PGA gain selection.

The intended strategy is based on ADC utilization rather than DUT type:

```text
select conservative range/gain
        |
        v
measure I and V amplitude/headroom
        |
        +-- channel too small --> increase gain/range when safe
        |
        +-- channel clips/rails --> reduce gain/range
        |
        v
settle and remeasure
        |
        v
retain highest clean useful gain
```

A gain state is allowed to be unusable for a particular DUT. For example, with
the present 47 nF / 1 kHz DUT, autogain should be able to try 25x, recognize
peaking, and return to the known-good 5x state.

**Status: PLANNED / NOT YET IMPLEMENTED**

## C11. Rev C bring-up additions

- [ ] Connect ADK COM/GND to breadboard/Pico common ground before measurements.
- [ ] Verify PGA-V pin 10 (A) is driven by GP18 / Pico physical pin 24.
- [ ] Verify PGA-V pin 9 (B) is driven by GP19 / Pico physical pin 25.
- [ ] Verify 1x control state A=0, B=0.
- [ ] Verify 5x control state A=0, B=1.
- [ ] Verify 25x control state A=1, B=1.
- [ ] Verify 101x control state A=1, B=0.
- [ ] Verify PGA-V pins 13 and 3 both connect to OPA-I pin 2 (-).
- [ ] Verify PGA-V pins 12 and 1 connect to OPA-I pin 1 OUT.
- [ ] Verify OPA-V pin 1 connects directly to OPA-I pin 3 (+).
- [ ] For the nominal 47 nF / 1 kHz test, verify 5x is clean before characterization.
- [ ] Do not classify 25x/101x peaking with this DUT as a fault without first
      verifying that the input signal is within the usable headroom for that gain.

## C12. Rev C documentation / firmware work remaining

- [ ] Complete the Cs/Rs and Cp/Rp measurement-model migration.
- [ ] Update TFT labels to present signed X and explicit series/parallel models.
- [ ] Update web JSON and browser UI for the new measurement model.
- [ ] Update sweep quantities for explicit series/parallel values.
- [ ] Implement combined Rf/Rref autoranging and independent PGA autogain.
- [ ] Characterize 1x/5x gain repeatability and ADC headroom.
- [ ] Characterize 25x/101x usable input limits with appropriately small signals.
- [ ] Run formal 200-sample 47 nF / 1 kHz characterization at the selected gain.
- [ ] Characterize known precision resistors for magnitude and phase accuracy.
- [ ] Characterize multiple known capacitors and frequency points.
- [ ] Perform final magnitude/phase calibration only after range/gain control is frozen.

## C13. Verified op-amp inventory and netlist

This section is intended as the consolidated wiring reference for the analog
op-amps. It records the **breadboard as actually traced**. Connections that have
not yet been positively traced are marked `TO VERIFY` rather than inferred from
the production schematic.

### C13.1 Op-amp inventory

| Device | Part / package | Function | Supply |
|---|---|---|---|
| OPA2192 | OPA2192IDR dual op-amp | H_CUR excitation servo; unused B channel | pin 8 = +3.5 V, pin 4 = -3.5 V |
| OPA-V | OPA4192 quad op-amp | DUT-HIGH/LOW buffers and differential voltage front end | pin 4 = +3.5 V, pin 11 = -3.5 V |
| OPA-I | OPA4192 quad op-amp | Voltage/current PGA amplifiers and downstream current-path stages | pin 4 = +3.5 V, pin 11 = -3.5 V |
| OPA-OLD | OPA4192 quad op-amp | ADC conditioners, TIA, and supporting stage | pin 4 = +3.5 V, pin 11 = -3.5 V |

### C13.2 OPA2192 netlist

```text
OPA2192 pin 1 OUT A  → MAX4582-V pins 13 + 3 (Rref switch common)
OPA2192 pin 2 -IN A  → H_CUR / DUT-HIGH
OPA2192 pin 3 +IN A  → AD9833 OUT
OPA2192 pin 4 V-     → -3.5 V
OPA2192 pin 5 +IN B  → GND
OPA2192 pin 6 -IN B  → OPA2192 pin 7
OPA2192 pin 7 OUT B  → OPA2192 pin 6 (unused-channel follower)
OPA2192 pin 8 V+     → +3.5 V
```

The selected MAX4582-V Rref connects OPA2192 pin 1 back to
`H_CUR / DUT-HIGH`. H_CUR also connects directly to OPA2192 pin 2 and through
10 kΩ to OPA-V pin 10.

**Status: VERIFIED**

### C13.3 OPA-V netlist

OPA-V is an OPA4192 quad package.

```text
Section A -- differential voltage output
pin 1  OUT A → 10 kΩ → pin 2
             → direct → OPA-I pin 3 (+)
pin 2  -IN A → 10 kΩ → pin 1
             → 10 kΩ → OPA-V pin 7
pin 3  +IN A → 10 kΩ → OPA-V pin 8
             → 10 kΩ → GND

Section B -- DUT-LOW buffer
pin 5  +IN B → 10 kΩ → DUT-LOW
pin 6  -IN B → direct → pin 7
pin 7  OUT B → direct → pin 6
             → 10 kΩ → pin 2

Section C -- DUT-HIGH / H_CUR buffer
pin 8  OUT C → direct → pin 9
             → 10 kΩ → pin 3
pin 9  -IN C → direct → pin 8
pin 10 +IN C → 10 kΩ → H_CUR / DUT-HIGH

Supply
pin 4  V+    → +3.5 V
pin 11 V-    → -3.5 V

Section D
pin 12 +IN D → TO VERIFY
pin 13 -IN D → TO VERIFY
pin 14 OUT D → TO VERIFY
```

**Status: A/B/C VERIFIED; D TO VERIFY**

### C13.4 OPA-I netlist

OPA-I is an OPA4192 quad package.

```text
Section A -- voltage PGA amplifier
pin 1  OUT A → direct → PGA-V pins 12 + 1
             → 22 kΩ → OPA-OLD pin 6
pin 2  -IN A → direct → PGA-V pins 13 + 3
             → no other breadboard connection
pin 3  +IN A → direct → OPA-V pin 1

Supply
pin 4  V+    → +3.5 V
pin 11 V-    → -3.5 V

Section B -- current PGA output
pin 5  +IN B → PGA-I topology TO VERIFY / import from earlier tracing
pin 6  -IN B → PGA-I topology TO VERIFY / import from earlier tracing
pin 7  OUT B → ~31 kΩ → OPA-OLD pin 2
             → PGA-I topology TO VERIFY / import from earlier tracing

Section C
pin 8  OUT C → direct → pin 9
             → 10 kΩ → pin 13
pin 9  -IN C → direct → pin 8
pin 10 +IN C → 10 kΩ → DUT-LOW

Section D
pin 12 +IN D → 10 kΩ → GND
             → 10 kΩ → OPA-OLD pin 8
pin 13 -IN D → 10 kΩ → pin 14
             → 10 kΩ → pin 8
pin 14 OUT D → 10 kΩ → pin 13
```

The current-PGA section B is intentionally marked incomplete. Its output path is
verified, but its complete PGA-I/MAX4052 feedback network still needs to be
imported from the earlier PGA tracing before this netlist can be called complete.

**Status: A/C/D VERIFIED; B PARTIAL / TO VERIFY**

### C13.5 OPA-OLD netlist

OPA-OLD is an OPA4192 quad package.

```text
Section A -- current ADC conditioner / GP26
pin 1  OUT A → 10 kΩ → pin 2
             → direct → GP26 / ADC0
pin 2  -IN A → ~31 kΩ → OPA-I pin 7
             → 10 kΩ → pin 1
pin 3  +IN A → VREF (~1.3-1.34 V)

Supply
pin 4  V+    → +3.5 V
pin 11 V-    → -3.5 V

Section B -- voltage ADC conditioner / GP27
pin 5  +IN B → VREF (~1.3-1.34 V)
pin 6  -IN B → 22 kΩ → OPA-I pin 1
             → 10 kΩ + 4.7 kΩ → pin 7
pin 7  OUT B → 10 kΩ + 4.7 kΩ → pin 6
             → direct → GP27 / ADC1

Section C
pin 8  OUT C → direct → pin 9
             → 10 kΩ → OPA-I pin 12
pin 9  -IN C → direct → pin 8
pin 10 +IN C → 10 kΩ → pin 14

Section D -- TIA / current feedback
pin 12 +IN D → GND
pin 13 -IN D → 22 kΩ → DUT-LOW
             → selected MAX4582-I feedback resistor(s)
pin 14 OUT D → 10 kΩ → pin 10
             → MAX4582-I feedback common
```

For Rev B/C, MAX4582-I uses the production-style X||Y parallel configuration;
the older single-X-pin mapping elsewhere in the document is retained only as
historical Rev A information.

**Status: VERIFIED (Rev D continuity + scope verification)**

### C13.6 Major analog nets

```text
+3V5_ANALOG
  → OPA2192 pin 8
  → OPA-V pin 4
  → OPA-I pin 4
  → OPA-OLD pin 4
  → MAX4582-V pin 16
  → MAX4582-I pin 16

-3V5_ANALOG
  → OPA2192 pin 4
  → OPA-V pin 11
  → OPA-I pin 11
  → OPA-OLD pin 11
  → MAX4582-V pin 7
  → MAX4582-I pin 7

COMMON_GND
  → Pico GND
  → ADK COM/GND  [CRITICAL REV C CONNECTION]
  → analog breadboard ground
  → OPA2192 pin 5
  → OPA-V pin 3 through 10 kΩ
  → OPA-I pin 12 through 10 kΩ
  → OPA-OLD pin 12
  → MAX4582-V pins 6 + 8
  → MAX4582-I pins 6 + 8

H_CUR / DUT-HIGH
  → DUT high terminal
  → OPA2192 pin 2
  → selected MAX4582-V Rref
  → OPA-V pin 10 through 10 kΩ

DUT-LOW
  → DUT low terminal
  → OPA-V pin 5 through 10 kΩ
  → OPA-I pin 10 through 10 kΩ
  → OPA-OLD pin 13 through 22 kΩ

VOLTAGE_PGA_INPUT
  → OPA-V pin 1
  → OPA-I pin 3

VOLTAGE_PGA_FEEDBACK_COMMON
  → OPA-I pin 2
  → PGA-V pins 13 + 3

VOLTAGE_PGA_OUTPUT
  → OPA-I pin 1
  → PGA-V pins 12 + 1
  → OPA-OLD pin 6 through 22 kΩ

CURRENT_PGA_OUTPUT
  → OPA-I pin 7
  → OPA-OLD pin 2 through ~31 kΩ

VREF
  → OPA-OLD pin 3
  → OPA-OLD pin 5

I_MEAS_ADC
  → OPA-OLD pin 1
  → Pico GP26 / ADC0

V_MEAS_ADC
  → OPA-OLD pin 7
  → Pico GP27 / ADC1
```

### C13.7 Netlist completeness

The consolidated op-amp netlist is complete for the presently verified
OPA2192, OPA-V A/B/C, OPA-I A/C/D, and OPA-OLD connections. The remaining
known documentation gaps are:

- OPA-I section B complete PGA-I/MAX4052 feedback topology.
- OPA-V section D, if used on the current breadboard.
- Full VREF divider source/component map upstream of OPA-OLD pins 3 and 5.

These should be filled only from continuity tracing or the earlier verified PGA
notes; they should not be inferred from the production schematic.

## C14. Rev C revision summary

- Added consolidated op-amp inventory, pin-level netlist, and major analog-net map.

- Added the critical ADK COM/GND to system-common-ground requirement.
- Corrected PGA-V select wiring: GP18 -> A/pin 10, GP19 -> B/pin 9.
- Verified the complete PGA-V gain/select truth table electrically.
- Rebuilt and revalidated the PGA-V resistor network.
- Explicitly traced OPA-V A, OPA-I A, and PGA-V interconnections.
- Verified 1x and 5x PGA-V operation.
- Verified that 25x and 101x select correctly but peak with the current DUT level.
- Recorded independent front-end designer experience that gains above 5x also
  peaked during earlier testing.
- Established 5x as the preferred current gain for the nominal 47 nF / 1 kHz
  characterization setup.
- Began migration to signed X plus explicit Cs/Rs and Cp/Rp measurement models.
- Identified combined autoranging/autogaining as the next firmware milestone.


## D15. Rev D verification update — 2026-11-21

This section extends the complete Rev C document with the measurements and
hardware changes verified during Rev D troubleshooting. Earlier Rev C material
is intentionally retained above for history and comparison.

### D15.1 AD9833 DC midpoint and experimental AC coupling

The AD9833 output was measured at approximately +0.349 V DC. Passing this
midpoint through the excitation servo placed approximately the same DC offset
on H_CUR. With capacitive DUTs, this consumed voltage-PGA headroom and prevented
25x/101x operation.

Experimental modification:

```text
AD9833 OUT ── (+) 1 µF (-) ──┬── OPA2192 pin 3 (+)
                              │
                            100 kΩ
                              │
                             GND
```

After the modification:

```text
AD9833 OUT       ≈ +0.349 V DC
OPA2192 pin 3    ≈ 0 V DC
H_CUR            ≈ 0 V DC
OPA-V pin 1      ≈ 0 V DC
voltage PGA path ≈ 0 V DC
```

25x and 101x voltage-PGA operation was subsequently verified when AC signal
amplitude allowed. The normal four-gain autoranger can therefore remain enabled.

**Status: EXPERIMENTAL / FUNCTIONALLY VERIFIED**

The polarized 1 µF capacitor is a prototype part. Final hardware should use an
appropriate coupling implementation after low-frequency magnitude/phase effects
are characterized.

### D15.2 MAX4582-I feedback network — direct measurements

Both switch commons were directly verified to OPA-OLD pin 14:

```text
MAX4582-I pin 13 → OPA-OLD pin 14 ≈ 0.3 Ω
MAX4582-I pin 3  → OPA-OLD pin 14 ≈ 0.3 Ω
```

Measured resistance from OPA-OLD pin 13 to the four MAX4582-I channel pins:

```text
pin 12 → 102.3 Ω
pin 14 → 1.001 kΩ
pin 15 → 10.12 kΩ
pin 11 → 97.9 kΩ
```

This promotes the MAX4582-I decade feedback network from older tracing to
current direct verification.

**Status: VERIFIED**

### D15.3 OPA-OLD section D current TIA — direct verification

Power-off continuity:

```text
DUT-LOW → OPA-OLD pin 13 = 21.9 kΩ
```

During troubleshooting this path initially measured approximately 0.9 kΩ.
The resistor was removed and reseated, after which it measured approximately
21.9 kΩ. This is retained as an important breadboard-contact warning.

At a 996 Ω DUT, 100 Hz, and the 100 kΩ feedback state:

```text
OPA-OLD pin 13:
  average ≈ -0.19 mV
  Vpp     ≈ 2.0 mV

DUT-LOW:
  Vpp     ≈ 0.58422 V

OPA-OLD pin 14:
  Vpp     ≈ 2.6104 V

phase difference DUT-LOW → pin 14 ≈ 179.86°
```

Measured TIA gain:

```text
2.6104 / 0.58422 ≈ 4.468
```

Predicted from the directly measured resistors:

```text
97.9 kΩ / 21.9 kΩ ≈ 4.470
```

The measured gain agrees with the resistor prediction to approximately 0.04%.
OPA-OLD pin 13 is also confirmed to operate as a virtual ground.

**Status: VERIFIED**

### D15.4 OPA-I section C — direct scope verification

The Rev C topology:

```text
OPA-OLD pin 14 ──10 kΩ──► OPA-I pin 10 (+)
OPA-I pin 9 (-) ─────────┐
OPA-I pin 8 OUT ─────────┘
OPA-I pin 8 OUT ──10 kΩ──► OPA-I section D
```

was scope-verified at approximately 100 Hz:

```text
OPA-OLD pin 14:
  Vpp       ≈ 2.6138 V
  amplitude ≈ 1.3014 V

OPA-I pin 8:
  Vpp       ≈ 2.6142 V
  amplitude ≈ 1.3048 V

phase difference ≈ 0.122°
```

This stage is operating at essentially unity gain.

**Status: VERIFIED**

### D15.5 Voltage-PGA headroom after AC coupling

Representative 996 Ω / 100 Hz values:

```text
gain    V_MEAS amplitude       result
1x      ~10–12 ADC counts      safe
5x      ~56–58 ADC counts      safe
25x     ~270–272 ADC counts    safe
101x    ~1071–1074 ADC counts  headroom limited
```

The autoranger correctly rejects 101x and returns to 25x.

This supersedes the Rev C troubleshooting conclusion that 25x/101x should be
restricted because of the then-present DC offset. The high gains themselves are
not inherently unusable.

### D15.6 47 nF sweep after AC coupling

With all four voltage-PGA gains available, the 47 nF sweep became continuous
rather than falling into OL at higher frequency.

Remaining observations:

- low-frequency capacitance is in the expected approximate 47–53 nF region;
- the voltage PGA progresses naturally toward 25x/101x as frequency rises;
- reported capacitance still rolls downward substantially at higher frequency;
- frequency-dependent magnitude/phase error remains unresolved;
- occasional ADC FIFO overflow remains a separate acquisition issue.

### D15.7 996 Ω resistor characterization

At 100 Hz, phase remains approximately 0°, making this a useful magnitude
reference.

Earlier stable behavior before the latest breadboard manipulation:

```text
|Z| ≈ 745–751 Ω
```

After reseating the 21.9 kΩ TIA input resistor and subsequent setup work:

```text
|Z| ≈ 857–866 Ω
phase ≈ 0°
```

The known DUT is approximately 996 Ω, so roughly 13–14% magnitude error remains.

Because physical breadboard manipulation materially changed the result, final
magnitude calibration must wait until the remaining analog path is verified and
the breadboard is mechanically stable.

### D15.8 LIVE-mode responsiveness

The touch interface has been observed to feel sluggish during LIVE measurement.
A single result can require multiple complete captures while Rref autoranging
and voltage-PGA autogain walk their available states.

A future firmware optimization should start each LIVE measurement from the
previous successful Rref/PGA state and move only when headroom or signal level
requires it.

### D15.9 Rev D remaining verification work

- [ ] Scope-verify OPA-I section D from pin 8 through pin 14.
- [ ] Complete/reverify OPA-I section B and the PGA-I/MAX4052 feedback topology.
- [ ] Reverify the current ADC conditioner from OPA-I pin 7 through GP26.
- [ ] Reverify the voltage ADC conditioner from OPA-I pin 1 through GP27.
- [ ] Complete the VREF divider source/component map.
- [ ] Determine the source of the remaining ~13–14% 996 Ω magnitude error.
- [ ] Characterize resistor phase at 100 Hz, 1 kHz, 5 kHz, 10 kHz, 20 kHz,
      50 kHz, and 100 kHz after magnitude behavior is understood.
- [ ] Characterize capacitor magnitude/phase response over the same range.
- [ ] Resolve occasional ADC/DMA FIFO overflow.
- [ ] Optimize LIVE autoranging to improve touch responsiveness.
- [ ] Replace the temporary polarized 1 µF capacitor with the final coupling
      implementation.
- [ ] Quantify AC-coupling amplitude and phase contribution at the minimum
      operating frequency.
- [ ] Perform final magnitude/phase calibration only after hardware and
      range/gain behavior are frozen.

## D16. Rev D revision summary

- Preserved the complete Rev C document as the Rev D baseline.
- Added the AD9833 DC-midpoint diagnosis and experimental AC coupling.
- Verified 25x/101x voltage-PGA operation after removing the DC midpoint.
- Promoted MAX4582-I feedback resistors and commons to directly VERIFIED.
- Promoted OPA-OLD section D TIA topology and operation to directly VERIFIED.
- Recorded measured TIA gain of 4.468 versus 4.470 predicted.
- Promoted OPA-I section C unity-buffer operation to directly VERIFIED.
- Recorded the 996 Ω magnitude behavior and breadboard-contact sensitivity.
- Recorded the improved 47 nF sweep and remaining high-frequency response error.
- Recorded ADC FIFO overflow and LIVE touch responsiveness as unresolved items.

## D17. Authoritative consolidated Rev D netlist

This section is the single consolidated wiring reference for the current Rev D
breadboard. It supersedes earlier distributed netlist summaries for day-to-day
troubleshooting, while the earlier sections remain in this document as revision
history.

Status notation used below:

```text
[VERIFIED]          directly continuity- and/or scope-verified
[PREVIOUSLY TRACED] retained from earlier verified tracing; not rechecked in Rev D
[EXPERIMENTAL]      working Rev D modification, not yet frozen as final hardware
[TO VERIFY]         incomplete or not positively traced
```

### D17.1 Power, ground, and ADC nets

```text
+3V5_ANALOG [VERIFIED]
  -> OPA2192 pin 8 V+
  -> OPA-V pin 4 V+
  -> OPA-I pin 4 V+
  -> OPA-OLD pin 4 V+
  -> MAX4582-V pin 16 VCC
  -> MAX4582-I pin 16 VCC

-3V5_ANALOG [VERIFIED]
  -> OPA2192 pin 4 V-
  -> OPA-V pin 11 V-
  -> OPA-I pin 11 V-
  -> OPA-OLD pin 11 V-
  -> MAX4582-V pin 7 VEE
  -> MAX4582-I pin 7 VEE

COMMON_GND [VERIFIED]
  -> Pico GND
  -> ADK COM/GND
  -> analog breadboard ground
  -> OPA2192 pin 5 (+), unused section B
  -> OPA-V pin 3 through 10 kOhm
  -> OPA-I pin 12 through 10 kOhm
  -> OPA-OLD pin 12 (+), current TIA
  -> MAX4582-V pins 6 + 8
  -> MAX4582-I pins 6 + 8
  -> Rev D AD9833-coupling bias resistor through 100 kOhm [EXPERIMENTAL]

VREF [PREVIOUSLY TRACED]
  -> OPA-OLD pin 3 (+), current ADC conditioner
  -> OPA-OLD pin 5 (+), voltage ADC conditioner
  nominally ~1.3-1.34 V
  upstream divider/source map -> TO VERIFY

I_MEAS_ADC [VERIFIED]
  OPA-OLD pin 1 OUT -> Pico GP26 / ADC0

V_MEAS_ADC [VERIFIED]
  OPA-OLD pin 7 OUT -> Pico GP27 / ADC1
```

### D17.2 AD9833 and excitation servo

```text
AD9833 OUT
  -> (+) 1 uF (-) coupling capacitor [EXPERIMENTAL]
  -> OPA2192 pin 3 (+)

OPA2192 pin 3 (+)
  -> 100 kOhm -> GND [EXPERIMENTAL]

OPA2192 section A [VERIFIED]
  pin 1 OUT -> MAX4582-V pins 13 + 3, switch commons
  pin 2 (-) -> H_CUR / DUT-HIGH
  pin 3 (+) -> AC-coupled AD9833 OUT

OPA2192 section B [VERIFIED]
  pin 5 (+) -> GND
  pin 6 (-) -> pin 7
  pin 7 OUT -> pin 6

Measured Rev D DC operating points [VERIFIED]
  AD9833 OUT    ~+0.349 V DC
  OPA2192 pin 3 ~0 V DC after coupling
  H_CUR         ~0 V DC after coupling
```

### D17.3 MAX4582-V excitation/Rref network

MAX4582-V uses production-style X || Y parallel switching and shares
`RANGE_SEL_A/B` with MAX4582-I.

```text
MAX4582-V pins 13 + 3
  -> OPA2192 pin 1 OUT [VERIFIED]

selected MAX4582-V resistor path
  -> H_CUR / DUT-HIGH [VERIFIED]

MAX4582-V pin 10 / A
  -> RANGE_SEL_A [VERIFIED]

MAX4582-V pin 9 / B
  -> RANGE_SEL_B [VERIFIED]
```

Rev C scope-verified approximate range values are retained:

```text
range 0 ~100 Ohm
range 1 ~1 kOhm
range 2 ~10 kOhm
range 3 ~98-100 kOhm
```

Exact installed low/mid MAX4582-V resistor values remain a documentation item.

### D17.4 DUT and primary analog nodes

```text
H_CUR / DUT-HIGH [VERIFIED]
  -> DUT high terminal
  -> OPA2192 pin 2 (-)
  -> selected MAX4582-V Rref
  -> 10 kOhm -> OPA-V pin 10 (+)

DUT-LOW [VERIFIED]
  -> DUT low terminal
  -> 10 kOhm -> OPA-V pin 5 (+)
  -> 10 kOhm -> OPA-I pin 10 (+)
  -> measured 21.9 kOhm -> OPA-OLD pin 13 (-)
```

### D17.5 OPA-V complete known netlist

OPA-V is an OPA4192.

```text
Section A -- differential voltage output [VERIFIED]
  pin 1 OUT
    -> 10 kOhm -> pin 2 (-)
    -> direct -> OPA-I pin 3 (+)
  pin 2 (-)
    -> 10 kOhm -> pin 1 OUT
    -> 10 kOhm -> OPA-V pin 7 OUT
  pin 3 (+)
    -> 10 kOhm -> OPA-V pin 8 OUT
    -> 10 kOhm -> GND

Section B -- DUT-LOW buffer [VERIFIED]
  pin 5 (+) -> 10 kOhm -> DUT-LOW
  pin 6 (-) -> direct -> pin 7 OUT
  pin 7 OUT -> direct -> pin 6 (-)
            -> 10 kOhm -> pin 2 (-)

Section C -- H_CUR / DUT-HIGH buffer [VERIFIED]
  pin 8 OUT -> direct -> pin 9 (-)
            -> 10 kOhm -> pin 3 (+)
  pin 9 (-) -> direct -> pin 8 OUT
  pin 10 (+) -> 10 kOhm -> H_CUR / DUT-HIGH

Section D [TO VERIFY]
  pin 12 (+) -> TO VERIFY
  pin 13 (-) -> TO VERIFY
  pin 14 OUT -> TO VERIFY

Supply [VERIFIED]
  pin 4 -> +3.5 V
  pin 11 -> -3.5 V
```

### D17.6 PGA-V / OPA-I section A

```text
OPA-I section A -- voltage PGA amplifier [VERIFIED]
  pin 1 OUT
    -> PGA-V pins 12 + 1, feedback-switch output commons
    -> 22 kOhm -> OPA-OLD pin 6 (-)
  pin 2 (-)
    -> PGA-V pins 13 + 3, feedback-switch commons
    -> no other breadboard connection found
  pin 3 (+)
    -> direct -> OPA-V pin 1 OUT

PGA-V control [VERIFIED]
  Pico GP18 / physical pin 24 -> PGA-V pin 10 / A
  Pico GP19 / physical pin 25 -> PGA-V pin 9 / B

PGA-V gain states [VERIFIED]
  A=0 B=0 -> 1x
  A=0 B=1 -> 5x
  A=1 B=1 -> 25x
  A=1 B=0 -> 101x
```

Rev C rebuilt PGA-V physical network retained as verified:

```text
PGA-V pin 1  <-> pin 12             direct
PGA-V pin 15 <-> pin 2              direct
PGA-V pin 14 <-> pin 5              direct
PGA-V pin 13 <-> pin 3              direct
PGA-V pin 4  <-> pins 15/2          ~5 kOhm path

OPA-I pin 1 -> PGA-V pin 12         ~0.2 Ohm
OPA-I pin 1 -> PGA-V pin 15         ~23.9 kOhm
OPA-I pin 1 -> PGA-V pin 11         ~25.95 kOhm
OPA-I pin 1 -> PGA-V pin 14         ~26.1 kOhm

OPA-I pin 1 -> PGA-V pin 1          ~0.2 Ohm
OPA-I pin 1 -> PGA-V pin 2          ~25.62 kOhm
OPA-I pin 1 -> PGA-V pin 4          ~30 kOhm
OPA-I pin 1 -> PGA-V pin 5          ~30.8 kOhm
```

There is no trim resistor on the current breadboard PGA-V network.

### D17.7 MAX4582-I current-feedback network

MAX4582-I uses production-style X || Y parallel switching and shares the same
`RANGE_SEL_A/B` control lines as MAX4582-V.

```text
MAX4582-I pin 13 -> OPA-OLD pin 14 OUT  ~0.3 Ohm [VERIFIED Rev D]
MAX4582-I pin 3  -> OPA-OLD pin 14 OUT  ~0.3 Ohm [VERIFIED Rev D]

OPA-OLD pin 13 (-) -> 102.3 Ohm -> MAX4582-I pin 12 [VERIFIED Rev D]
OPA-OLD pin 13 (-) -> 1.001 kOhm -> MAX4582-I pin 14 [VERIFIED Rev D]
OPA-OLD pin 13 (-) -> 10.12 kOhm -> MAX4582-I pin 15 [VERIFIED Rev D]
OPA-OLD pin 13 (-) -> 97.9 kOhm -> MAX4582-I pin 11 [VERIFIED Rev D]

MAX4582-I pin 10 / A -> RANGE_SEL_A [VERIFIED]
MAX4582-I pin 9 / B  -> RANGE_SEL_B [VERIFIED]
```

### D17.8 OPA-OLD complete known netlist

OPA-OLD is an OPA4192.

```text
Section A -- current ADC conditioner / GP26 [VERIFIED]
  pin 1 OUT
    -> 10 kOhm -> pin 2 (-)
    -> direct -> GP26 / ADC0
  pin 2 (-)
    -> ~31 kOhm -> OPA-I pin 7 OUT
    -> 10 kOhm -> pin 1 OUT
  pin 3 (+)
    -> VREF (~1.3-1.34 V)

Section B -- voltage ADC conditioner / GP27 [VERIFIED]
  pin 5 (+)
    -> VREF (~1.3-1.34 V)
  pin 6 (-)
    -> 22 kOhm -> OPA-I pin 1 OUT
    -> 10 kOhm + 4.7 kOhm -> pin 7 OUT
  pin 7 OUT
    -> 10 kOhm + 4.7 kOhm -> pin 6 (-)
    -> direct -> GP27 / ADC1

Section C [PREVIOUSLY TRACED]
  pin 8 OUT
    -> direct -> pin 9 (-)
    -> 10 kOhm -> OPA-I pin 12 (+)
  pin 9 (-)
    -> direct -> pin 8 OUT
  pin 10 (+)
    -> 10 kOhm -> pin 14 OUT

Section D -- current TIA [VERIFIED Rev D]
  pin 12 (+)
    -> GND
  pin 13 (-)
    -> measured 21.9 kOhm -> DUT-LOW
    -> selected MAX4582-I feedback resistor
  pin 14 OUT
    -> MAX4582-I pins 13 + 3 feedback commons
    -> 10 kOhm -> OPA-I pin 10 (+)

Supply [VERIFIED]
  pin 4 -> +3.5 V
  pin 11 -> -3.5 V
```

Rev D scope verification of section D:

```text
OPA-OLD pin 13 virtual ground ~2 mVpp around 0 V
DUT-LOW                      ~0.58422 Vpp
OPA-OLD pin 14               ~2.6104 Vpp
measured gain                ~4.468
predicted 97.9k / 21.9k      ~4.470
phase inversion              ~179.86 degrees
```

### D17.9 OPA-I complete known netlist

OPA-I is an OPA4192.

```text
Section A -- voltage PGA [VERIFIED]
  pin 1 OUT -> PGA-V pins 12 + 1
            -> 22 kOhm -> OPA-OLD pin 6 (-)
  pin 2 (-) -> PGA-V pins 13 + 3
  pin 3 (+) -> OPA-V pin 1 OUT

Section B -- current PGA [PARTIAL / TO VERIFY]
  pin 5 (+) -> PGA-I/MAX4052 topology TO VERIFY
  pin 6 (-) -> PGA-I/MAX4052 topology TO VERIFY
  pin 7 OUT -> ~31 kOhm -> OPA-OLD pin 2 (-) [VERIFIED destination]
            -> PGA-I/MAX4052 feedback topology TO VERIFY

Section C -- current-path unity buffer [VERIFIED Rev D]
  pin 8 OUT -> direct -> pin 9 (-)
            -> 10 kOhm -> pin 13 (-)
  pin 9 (-) -> direct -> pin 8 OUT
  pin 10 (+) -> 10 kOhm -> OPA-OLD pin 14 OUT

Section D [PREVIOUSLY TRACED; scope verification pending]
  pin 12 (+) -> 10 kOhm -> GND
             -> 10 kOhm -> OPA-OLD pin 8 OUT
  pin 13 (-) -> 10 kOhm -> pin 14 OUT
             -> 10 kOhm -> pin 8 OUT
  pin 14 OUT -> 10 kOhm -> pin 13 (-)

Supply [VERIFIED]
  pin 4 -> +3.5 V
  pin 11 -> -3.5 V
```

Rev D scope verification of section C:

```text
OPA-OLD pin 14 ~2.6138 Vpp
OPA-I pin 8    ~2.6142 Vpp
phase delta    ~0.122 degrees
```

### D17.10 End-to-end voltage measurement path

```text
AD9833 OUT
  -> AC coupling [EXPERIMENTAL]
  -> OPA2192 H_CUR servo
  -> H_CUR / DUT-HIGH
  -> DUT
  -> DUT-LOW

H_CUR / DUT-HIGH -> OPA-V section C buffer -> OPA-V pin 8
DUT-LOW           -> OPA-V section B buffer -> OPA-V pin 7

OPA-V pins 8/7
  -> OPA-V section A differential amplifier
  -> OPA-V pin 1
  -> OPA-I pin 3
  -> OPA-I section A / PGA-V
  -> OPA-I pin 1
  -> OPA-OLD section B ADC conditioner
  -> OPA-OLD pin 7
  -> GP27 / ADC1 / V_MEAS
```

### D17.11 End-to-end current measurement path

```text
DUT-LOW
  -> measured 21.9 kOhm
  -> OPA-OLD pin 13 summing node
  -> OPA-OLD section D TIA
       feedback via selected MAX4582-I resistor
  -> OPA-OLD pin 14
  -> 10 kOhm
  -> OPA-I pin 10
  -> OPA-I section C unity buffer
  -> OPA-I pin 8
  -> OPA-I section D [PREVIOUSLY TRACED]
  -> OPA-I section B / PGA-I [TO VERIFY COMPLETE TOPOLOGY]
  -> OPA-I pin 7
  -> ~31 kOhm
  -> OPA-OLD section A ADC conditioner
  -> OPA-OLD pin 1
  -> GP26 / ADC0 / I_MEAS
```

### D17.12 Shared range-control topology

```text
RANGE_SEL_A
  -> MAX4582-V pin 10 / A
  -> MAX4582-I pin 10 / A

RANGE_SEL_B
  -> MAX4582-V pin 9 / B
  -> MAX4582-I pin 9 / B
```

Changing the Rref/range state therefore changes both the excitation-side
MAX4582-V resistor and the current-TIA MAX4582-I feedback resistor together.

### D17.13 Known incomplete connections

The following are intentionally not inferred:

```text
OPA-V section D
  pin 12 / pin 13 / pin 14 usage                       TO VERIFY

OPA-I section B
  complete PGA-I/MAX4052 feedback topology             TO VERIFY

OPA-I section D
  wiring retained from earlier tracing; direct Rev D
  scope verification still pending                     PREVIOUSLY TRACED

VREF
  complete divider/source component and rail map       TO VERIFY

MAX4582-V
  exact installed low/mid resistor values              TO DOCUMENT

AD9833 coupling
  final nonpolar capacitor/value and bias network      EXPERIMENTAL
```

**This D17 section should be updated whenever a remaining connection is directly
verified so that the end of the document remains the authoritative current
breadboard netlist.**


## D18. Rev D analog-review update and corrected authoritative current netlist

Where D18 conflicts with D17 or earlier sections, **D18 is authoritative**.

### D18.1 Corrected connections

```text
OPA-OLD pin 14 -> OPA-I pin 10
```

**does not exist**.

Direct continuity verified:

```text
OPA-OLD pin 14 -> 9.94 kOhm -> OPA-OLD pin 10 (+)
OPA-I pin 10 (+) -> 10.11 kOhm -> DUT-LOW
```

### D18.2 OPA-OLD section C — VERIFIED

```text
OPA-OLD pin 14 -> 9.94 kOhm -> pin 10 (+)
pin 9 (-) -> direct jumper -> pin 8 OUT
pin 8 OUT -> direct jumper -> pin 9 (-)
```

Scope:

```text
pin 14 ~2.6139 Vpp
pin 8  ~2.6106 Vpp
phase difference ~0.143 degrees
```

OPA-OLD section C is a unity-gain buffer of the TIA output.

### D18.3 OPA-I section C — VERIFIED

```text
DUT-LOW -> 10.11 kOhm -> OPA-I pin 10 (+)
pin 9 (-) -> direct jumper -> pin 8 OUT
pin 8 OUT -> direct jumper -> pin 9 (-)
          -> 10 kOhm -> pin 13 (-)
```

Scope:

```text
DUT-LOW      ~0.58422 Vpp
OPA-I pin 10 ~0.58500 Vpp
OPA-I pin 8  ~0.58574 Vpp
pin10-to-pin8 phase difference ~0.638 degrees
```

OPA-I section C is a unity-gain DUT-LOW buffer.

### D18.4 OPA-I section D — VERIFIED FUNCTIONALLY

```text
pin 12 (+) -> 10 kOhm -> GND
           -> 10 kOhm -> OPA-OLD pin 8

pin 13 (-) -> 10 kOhm -> OPA-I pin 8
           -> 10 kOhm -> pin 14 OUT

pin 14 OUT -> 10 kOhm -> pin 13 (-)
```

Equal-resistor AC relation:

```text
V(pin14) = V(OPA-OLD pin8) - V(OPA-I pin8)
```

Measured:

```text
OPA-I pin 8       ~0.589 Vpp
OPA-OLD pin 8     ~2.611 Vpp
relative phase    ~179.5 degrees
predicted pin 14  ~3.20 Vpp
measured pin 14   ~3.17 Vpp
```

### D18.5 Corrected verified current-path netlist

```text
DUT-LOW
  -> 21.9 kOhm -> OPA-OLD pin 13 (-)
  -> 10.11 kOhm -> OPA-I pin 10 (+)

OPA-OLD D / TIA [VERIFIED]
  pin 12 (+) -> GND
  pin 13 (-) -> DUT-LOW through 21.9 kOhm
             -> selected MAX4582-I feedback resistor
  pin 14 OUT -> MAX4582-I pins 13 + 3
             -> 9.94 kOhm -> OPA-OLD pin 10 (+)

MAX4582-I [VERIFIED]
  pin 13 -> OPA-OLD pin 14 ~0.3 Ohm
  pin 3  -> OPA-OLD pin 14 ~0.3 Ohm
  pin 12 -> 102.3 Ohm  -> OPA-OLD pin 13
  pin 14 -> 1.001 kOhm -> OPA-OLD pin 13
  pin 15 -> 10.12 kOhm -> OPA-OLD pin 13
  pin 11 -> 97.9 kOhm  -> OPA-OLD pin 13

OPA-OLD C [VERIFIED]
  pin 10 (+) -> 9.94 kOhm -> OPA-OLD pin 14
  pin 9 (-)  -> direct jumper -> pin 8 OUT
  pin 8 OUT  -> direct jumper -> pin 9 (-)
             -> 10 kOhm -> OPA-I pin 12 (+)

OPA-I C [VERIFIED]
  pin 10 (+) -> 10.11 kOhm -> DUT-LOW
  pin 9 (-)  -> direct jumper -> pin 8 OUT
  pin 8 OUT  -> direct jumper -> pin 9 (-)
             -> 10 kOhm -> OPA-I pin 13 (-)

OPA-I D [VERIFIED FUNCTIONALLY]
  pin 12 (+) -> 10 kOhm -> GND
             -> 10 kOhm -> OPA-OLD pin 8
  pin 13 (-) -> 10 kOhm -> OPA-I pin 8
             -> 10 kOhm -> pin 14 OUT
  pin 14 OUT -> 10 kOhm -> pin 13 (-)
```

### D18.6 Corrected current signal flow

```text
TIA branch:

DUT-LOW
 -> 21.9 kOhm
 -> OPA-OLD D TIA
 -> OPA-OLD pin 14
 -> 9.94 kOhm
 -> OPA-OLD pin 10 (+)
 -> OPA-OLD C unity buffer
 -> OPA-OLD pin 8
 -> OPA-I D


DUT-LOW buffer branch:

DUT-LOW
 -> 10.11 kOhm
 -> OPA-I pin 10 (+)
 -> OPA-I C unity buffer
 -> OPA-I pin 8
 -> OPA-I D


OPA-I D:

V(pin14) = V(OPA-OLD pin8) - V(OPA-I pin8)
```

### D18.7 Remaining current-path verification

- [ ] Complete OPA-I section B PGA-I/MAX4052 feedback topology.
- [ ] Identify exact downstream connection from OPA-I pin 14 into the
      current-PGA path.
- [ ] Reverify current ADC conditioner from OPA-I pin 7 through OPA-OLD A
      to GP26.

The next analog-review point is downstream from **OPA-I pin 14**.

---

# Rev E Hardware Verification / Transfer-Function Addendum

**Revision:** Rev E  
**Date:** 2026-11-21

This addendum records the analog walk and continuity/scope verification performed
after Rev D. Where this section conflicts with Rev A-D, **Rev E is authoritative**
for the current breadboard.

## E1. Rev E characterization configuration

The primary Rev E walk used a known resistor and a fixed voltage-PGA state so
scope measurements remained stable while the firmware continued to autorange the
current/TIA feedback path.

```text
DUT:                  996 Ohm resistor
Frequency:            100 Hz
Rref:                 Auto -> 100 kOhm range
Firmware effective Rf: 99,217.90 Ohm
V-PGA:                forced 25x for characterization
I-PGA:                1x
Mode:                 LIVE
```

A compile-time diagnostic override was added so V-PGA can be held at a selected
gain without repeatedly editing `hardwareMeasurement()`.

```text
LCR_FORCE_V_PGA = 1
LCR_FORCED_V_PGA_GAIN = LCR_PGA_GAIN_25
```

Normal operation is restored with `LCR_FORCE_V_PGA = 0`.

**Status: VERIFIED / DIAGNOSTIC**

## E2. Corrected current-path topology

Rev E confirms the Rev D correction that OPA-OLD pin 14 does **not** connect to
OPA-I pin 10.

Direct continuity measurements:

```text
OPA-OLD pin 14 -> OPA-I pin 10        NO CONNECTION
OPA-OLD pin 14 -> OPA-OLD pin 10      9.94 kOhm
OPA-I pin 10   -> DUT-LOW             10.11 kOhm
OPA-OLD pin 13 -> DUT-LOW             21.9 kOhm
```

**Status: VERIFIED**

## E3. OPA-OLD section C unity buffer

Physical topology:

```text
OPA-OLD pin 14 -> 9.94 kOhm -> pin 10 (+)
pin 9 (-)      -> direct jumper -> pin 8 OUT
pin 8 OUT      -> direct jumper -> pin 9 (-)
```

Scope at approximately 100 Hz:

```text
OPA-OLD pin 14: 2.6139 Vpp
OPA-OLD pin 8:  2.6106 Vpp
phase delta:    0.143 degrees
```

OPA-OLD section C is therefore a unity-gain buffer of the TIA output.

**Status: VERIFIED**

## E4. OPA-I section C DUT-LOW buffer

Physical topology:

```text
DUT-LOW -> 10.11 kOhm -> OPA-I pin 10 (+)
OPA-I pin 9 (-) -> direct jumper -> pin 8 OUT
OPA-I pin 8 OUT -> direct jumper -> pin 9 (-)
                 -> 10 kOhm -> pin 13 (-)
```

Scope:

```text
DUT-LOW:      ~0.58422 Vpp
OPA-I pin 10: ~0.58500 Vpp
OPA-I pin 8:  ~0.58574 Vpp
pin10-pin8 phase delta: ~0.638 degrees
```

OPA-I section C is a unity-gain DUT-LOW buffer.

**Status: VERIFIED**

## E5. OPA-I section D difference stage

Verified topology:

```text
pin 12 (+) -> 10 kOhm -> GND
           -> 10 kOhm -> OPA-OLD pin 8

pin 13 (-) -> 10 kOhm -> OPA-I pin 8
           -> 10 kOhm -> pin 14 OUT
```

For equal resistors the AC transfer is:

```text
V(OPA-I pin14) = V(OPA-OLD pin8) - V(OPA-I pin8)
```

Measured:

```text
OPA-I pin 8:       ~0.589 Vpp
OPA-OLD pin 8:     ~2.611 Vpp
relative phase:    ~179.5 degrees
predicted pin 14:  ~3.20 Vpp
measured pin 14:   ~3.17 Vpp
```

**Status: VERIFIED FUNCTIONALLY**

## E6. OPA-I section D to current-PGA input

Direct continuity and scope verification:

```text
OPA-I pin 14 OUT -> direct -> OPA-I pin 5 (+)
```

Scope:

```text
OPA-I pin 14: 3.1630 Vpp
OPA-I pin 5:  3.1627 Vpp
phase delta:  ~0.117 degrees
```

**Status: VERIFIED**

## E7. OPA-I section B / PGA-I at 1x

With I-PGA selected to 1x:

```text
OPA-I pin 5: 3.1667 Vpp
OPA-I pin 7: 3.1627 Vpp
measured gain: ~0.999x
phase delta:   ~0.117 degrees
```

The 1x current-PGA state is therefore electrically unity gain.

Continuity tracing of U206 / MAX4052-I:

```text
OPA-I pin 6 (-) -> U206 pin 13 COMA      direct (~0.3 Ohm)
OPA-I pin 6 (-) -> U206 pin 3  COMB      direct (~0.3 Ohm)
OPA-I pin 7 OUT -> U206 pin 12 N00A      direct (~0.2 Ohm)
OPA-I pin 7 OUT -> U206 pin 1  N00B      direct (~0.2 Ohm)
```

There is no direct OPA-I pin 6 -> pin 7 jumper; the measured unpowered value was
~349 kOhm and is treated as not connected.

Resistance seen from OPA-I pin 7 to the other U206 switched nodes:

```text
U206 pin 2   24.60 kOhm
U206 pin 4   28.81 kOhm
U206 pin 5   28.91 kOhm
U206 pin 11  28.81 kOhm
U206 pin 14  28.91 kOhm
U206 pin 15  24.52 kOhm
```

The production schematic confirms that COMA/COMB connect only to OPA-I pin 6
and that U206 selects taps on the R228/R229/R230/R231 feedback ladder driven
from OPA-I pin 7. The large unpowered resistances measured from pin 6 to GND,
VREF, pin 8, and pin 14 are not direct connections.

**Status: TOPOLOGY VERIFIED; 1x GAIN VERIFIED**

## E8. OPA-OLD section A current ADC conditioner

Rev E measured the actual input and feedback resistances:

```text
OPA-I pin 7   -> OPA-OLD pin 2 (-): 28.88 kOhm
OPA-OLD pin 1 -> OPA-OLD pin 2 (-): 10.25 kOhm
OPA-OLD pin 3 (+):                    VREF
OPA-OLD pin 1 OUT -> Pico GP26:       0.3 Ohm / direct
```

The physical resistor ratio predicts:

```text
|Rf/Rin| = 10.25 / 28.88 = ~0.3549
```

which closely matches the firmware's nominal current-conditioner factor of
~0.354 / correction -2.826.

DC measurements while operating:

```text
OPA-OLD pin 3 (+): 1.349 V DC
OPA-OLD pin 1 OUT: 1.768 V DC
```

Scope verification of the virtual-reference inputs showed pin 2 and pin 3 near
1.34 V with only millivolt-level AC motion.

A simultaneous scope comparison gave approximately:

```text
OPA-I pin 7:   3.1630 Vpp
OPA-OLD pin 1: 1.0201 Vpp
phase:         ~179.7 degrees
```

The observed Vpp ratio (~0.3225) is lower than the resistor-ratio prediction,
so this amplitude discrepancy remains a characterization item. The topology,
virtual-reference behavior, and direct GP26 connection are verified.

**Status: TOPOLOGY VERIFIED; AC SCALE REQUIRES FURTHER CHARACTERIZATION**

## E9. GP26 current-ADC endpoint

Direct continuity:

```text
OPA-OLD pin 1 -> Pico GP26 = 0.3 Ohm
```

Simultaneous scope measurement showed OPA-OLD pin 1 and GP26 essentially
identical (~1.02 Vpp, ~1.78 V average, <0.4 degree phase difference).

**Status: VERIFIED**

## E10. OPA-V differential amplifier measured resistor network

Rev E measured all four section-A differential resistors:

```text
OPA-V pin 1 OUT -> pin 2 (-): 9.76 kOhm
OPA-V pin 7     -> pin 2 (-): 9.93 kOhm
OPA-V pin 8     -> pin 3 (+): 10.16 kOhm
OPA-V pin 3 (+) -> GND:       9.97 kOhm
```

Relevant ratios:

```text
9.76 / 9.93  = ~0.9829
9.97 / 10.16 = ~0.9813
```

The network is closely ratio-matched and gives an approximately 0.982x
differential transfer rather than exactly 1.000x.

**Status: VERIFIED**

## E11. Voltage PGA at forced 25x

With the scope vertical resolution increased for the small OPA-V output:

```text
OPA-V pin 1:
  Vpp       27.661 mV
  amplitude 12.498 mV

OPA-I pin 1:
  Vpp       639.78 mV
  amplitude 320.09 mV

phase delta: 2.19 degrees
```

Using the fitted amplitudes:

```text
320.09 / 12.498 = ~25.61x
```

The selected 25x voltage-PGA state is therefore close to its nominal gain.

**Status: VERIFIED FUNCTIONALLY**

## E12. Voltage ADC conditioner / GP27

With V-PGA held continuously at 25x:

```text
OPA-I pin 1:          0.63699 Vpp
OPA-OLD pin 7 / GP27: 0.44241 Vpp
phase delta:          ~179.15 degrees
```

Measured AC transfer magnitude:

```text
0.44241 / 0.63699 = ~0.6945
```

Firmware currently assumes approximately 0.703 / correction -1.422. The
measured result is within roughly 1.2% of that nominal transfer.

**Status: VERIFIED FUNCTIONALLY**

## E13. DUT terminal voltage characterization

For the 996 Ohm DUT at 100 Hz:

```text
H_CUR / DUT-HIGH: ~0.615 Vpp
DUT-LOW:          ~0.59 Vpp
relative phase:   ~0.63 degrees
```

Because the two large terminal signals are nearly equal and in phase, direct
scope subtraction at coarse vertical scale is sensitive to channel resolution.
A math-channel C1-C2 reading of ~37 mVpp was therefore not adopted as the
primary differential-voltage value.

The higher-resolution OPA-V pin-1 measurement (~25 mVpp) and the measured
~0.982 differential-stage gain indicate a physical DUT differential voltage of
approximately 25.5 mVpp under this test condition.

**Status: CHARACTERIZED**

## E14. Firmware equation versus verified Rev E topology

The current firmware calculates:

```text
Z_DUT = -R_f * V_MEAS / I_MEAS
```

after undoing ADC-conditioner and PGA gains.

This equation originated with the earlier POC architecture. Rev E verification
shows that the present current path contains additional analog operations before
GP26.

For AC, with `V_L = DUT-LOW`, the verified current path gives:

```text
OPA-OLD D TIA:
  V_TIA = -(Rf / Rin) * V_L

OPA-OLD C:
  unity buffer of V_TIA

OPA-I C:
  unity buffer of V_L

OPA-I D:
  V_I14 = V_TIA - V_L
        = -(1 + Rf/Rin) * V_L
```

with measured `Rin ~= 21.9 kOhm`.

Thus the present hardware is not simply a raw `-Rf * I_DUT` TIA presented to
ADC0. The production-style front end must be modeled end-to-end before changing
calibration constants or the production impedance equation.

The firmware `feedbackPresets[].effectiveResistance` values are documented as
calibration of the selected TIA feedback path itself; they should not be assumed
to include the 21.9 kOhm input path or the downstream difference/PGA stages.

**Status: ANALYSIS IN PROGRESS -- DO NOT APPLY A BLIND SCALE CORRECTION**

## E15. Rev E revision summary

- Corrected and reverified the current-path topology from DUT-LOW through GP26.
- Verified OPA-OLD section C as a unity TIA-output buffer.
- Verified OPA-I section C as a unity DUT-LOW buffer.
- Verified OPA-I section D as the expected difference stage.
- Verified direct OPA-I pin 14 -> pin 5 current-PGA input connection.
- Verified I-PGA 1x operation at approximately unity gain.
- Verified MAX4052-I COMA/COMB and N00A/N00B connections.
- Recorded measured U206 switched-node resistance paths from OPA-I pin 7.
- Measured OPA-OLD A current-conditioner resistors: 28.88 kOhm / 10.25 kOhm.
- Verified OPA-OLD pin 1 -> GP26 direct connection.
- Measured OPA-V differential-stage resistor network and ~0.982 transfer ratio.
- Verified V-PGA 25x at approximately 25.6x under stable forced-gain testing.
- Characterized the voltage ADC conditioner at approximately -0.6945x.
- Added the compile-time forced V-PGA diagnostic mode used for stable scope work.
- Identified the legacy POC impedance equation as requiring re-derivation for
  the verified production-style sensing topology before further calibration.

# E16. Authoritative consolidated Rev E netlist

This is the single consolidated wiring reference for the current Rev E
breadboard. It supersedes earlier distributed netlists where they conflict.
Historical sections remain useful as revision history.

Status notation:

```text
[VERIFIED]             direct continuity and/or scope verification
[FUNCTIONALLY VERIFIED] transfer verified by scope against expected behavior
[PREVIOUSLY TRACED]    older physical tracing not repeated in Rev E
[TO VERIFY]            incomplete current-breadboard documentation
[EXPERIMENTAL]         diagnostic/prototype modification
```

## E16.1 Power and common ground

```text
+3V5_ANALOG [VERIFIED]
  -> OPA2192 pin 8 V+
  -> OPA-V pin 4 V+
  -> OPA-I pin 4 V+
  -> OPA-OLD pin 4 V+
  -> MAX4582-V pin 16 VCC
  -> MAX4582-I pin 16 VCC
  -> MAX4052/PGA devices VCC as built

-3V5_ANALOG [VERIFIED]
  -> OPA2192 pin 4 V-
  -> OPA-V pin 11 V-
  -> OPA-I pin 11 V-
  -> OPA-OLD pin 11 V-
  -> MAX4582-V pin 7 VEE
  -> MAX4582-I pin 7 VEE
  -> MAX4052/PGA devices VEE as built

COMMON_GND [VERIFIED / CRITICAL]
  -> Pico GND
  -> ADK COM/GND
  -> analog breadboard ground
  -> MAX4582-V pins 6 + 8
  -> MAX4582-I pins 6 + 8
  -> MAX4052/PGA inhibit/ground connections as built
```

## E16.2 AD9833 excitation and H_CUR servo

```text
AD9833 OUT
  -> (+) 1 uF (-) AC-coupling capacitor [EXPERIMENTAL / WORKING]
  -> OPA2192 pin 3 (+)

OPA2192 pin 3 (+)
  -> 100 kOhm -> GND [EXPERIMENTAL / WORKING]

OPA2192 section A [VERIFIED]
  pin 1 OUT -> MAX4582-V pins 13 + 3
  pin 2 (-) -> H_CUR / DUT-HIGH
  pin 3 (+) -> AC-coupled AD9833 OUT

OPA2192 section B [VERIFIED]
  pin 5 (+) -> GND
  pin 6 (-) -> pin 7 OUT
  pin 7 OUT -> pin 6 (-)
```

The AC-coupling change removes the AD9833 ~0.349 V DC midpoint from the analog
measurement front end while preserving the excitation waveform.

## E16.3 DUT primary nodes

```text
H_CUR / DUT-HIGH [VERIFIED]
  -> DUT high terminal
  -> OPA2192 pin 2 (-)
  -> selected MAX4582-V excitation/servo feedback path
  -> 10 kOhm -> OPA-V pin 10 (+)

DUT-LOW [VERIFIED]
  -> DUT low terminal
  -> ~10 kOhm -> OPA-V pin 5 (+)
  -> measured 10.11 kOhm -> OPA-I pin 10 (+)
  -> measured 21.9 kOhm -> OPA-OLD pin 13 (-)
```

## E16.4 OPA-V complete known netlist

```text
Section A -- DUT differential-voltage stage [VERIFIED]
  pin 1 OUT -> measured 9.76 kOhm -> pin 2 (-)
            -> direct -> OPA-I pin 3 (+)
  pin 2 (-) -> measured 9.93 kOhm -> pin 7 OUT
            -> measured 9.76 kOhm -> pin 1 OUT
  pin 3 (+) -> measured 10.16 kOhm -> pin 8 OUT
            -> measured 9.97 kOhm -> GND

  measured ratio match:
    Rfb/Rin(-) ~= 0.9829
    Rgnd/Rin(+) ~= 0.9813
    differential transfer ~= 0.982x

Section B -- DUT-LOW buffer [VERIFIED]
  pin 5 (+) -> ~10 kOhm -> DUT-LOW
  pin 6 (-) -> direct -> pin 7 OUT
  pin 7 OUT -> direct -> pin 6 (-)
            -> measured 9.93 kOhm -> pin 2 (-)

Section C -- DUT-HIGH/H_CUR buffer [VERIFIED]
  pin 8 OUT -> direct -> pin 9 (-)
            -> measured 10.16 kOhm -> pin 3 (+)
  pin 9 (-) -> direct -> pin 8 OUT
  pin 10 (+) -> 10 kOhm -> H_CUR / DUT-HIGH

Section D
  pins 12/13/14 -> TO VERIFY / unused status not yet documented
```

## E16.5 Voltage PGA / OPA-I section A / PGA-V

```text
OPA-V pin 1 -> direct -> OPA-I pin 3 (+) [VERIFIED]

OPA-I section A [VERIFIED]
  pin 1 OUT -> PGA-V pins 12 + 1
            -> 22 kOhm -> OPA-OLD pin 6
  pin 2 (-) -> PGA-V pins 13 + 3
  pin 3 (+) -> OPA-V pin 1
```

PGA-V control:

```text
GP18 -> PGA-V A / pin 10
GP19 -> PGA-V B / pin 9

A B
0 0 -> 1x
0 1 -> 5x
1 1 -> 25x
1 0 -> 101x
```

Rev E functional characterization:

```text
forced 25x:
  OPA-V pin 1 amplitude ~12.498 mV
  OPA-I pin 1 amplitude ~320.09 mV
  measured gain         ~25.61x
```

## E16.6 Voltage ADC conditioner / GP27

```text
OPA-I pin 1 -> 22 kOhm -> OPA-OLD pin 6 (-) [VERIFIED / PREVIOUSLY TRACED]
OPA-OLD pin 5 (+) -> VREF [VERIFIED]
OPA-OLD pin 7 OUT -> GP27 / ADC1 / V_MEAS [VERIFIED]
```

Known feedback network remains as documented in Rev D/C.

Rev E functional transfer at ~100 Hz:

```text
OPA-I pin 1:          ~0.63699 Vpp
OPA-OLD pin 7 / GP27: ~0.44241 Vpp
transfer magnitude:   ~0.6945
phase:                ~179.15 degrees
```

## E16.7 MAX4582-I TIA feedback network

```text
MAX4582-I pin 13 -> OPA-OLD pin 14 OUT  ~0.3 Ohm [VERIFIED]
MAX4582-I pin 3  -> OPA-OLD pin 14 OUT  ~0.3 Ohm [VERIFIED]

OPA-OLD pin 13 (-) -> 102.3 Ohm  -> MAX4582-I pin 12 [VERIFIED]
OPA-OLD pin 13 (-) -> 1.001 kOhm -> MAX4582-I pin 14 [VERIFIED]
OPA-OLD pin 13 (-) -> 10.12 kOhm -> MAX4582-I pin 15 [VERIFIED]
OPA-OLD pin 13 (-) -> 97.9 kOhm  -> MAX4582-I pin 11 [VERIFIED]
```

Firmware effective feedback-path values currently remain:

```text
100 Ohm range:  100.75 Ohm
1 kOhm range:   1024.05 Ohm
10 kOhm range:  10081.92 Ohm
100 kOhm range: 99217.90 Ohm
```

These are feedback-path calibration values, not a complete Rev E current-channel
transfer calibration.

## E16.8 OPA-OLD section D current TIA

```text
pin 12 (+) -> GND [VERIFIED]
pin 13 (-) -> measured 21.9 kOhm -> DUT-LOW [VERIFIED]
           -> selected MAX4582-I feedback resistor [VERIFIED]
pin 14 OUT -> MAX4582-I pins 13 + 3 [VERIFIED]
           -> measured 9.94 kOhm -> OPA-OLD pin 10 (+) [VERIFIED]
```

100 Hz verification on the 100 kOhm range:

```text
predicted gain from resistor ratio: ~4.470
measured gain:                      ~4.468
inversion:                          ~180 degrees
```

## E16.9 OPA-OLD section C TIA-output buffer

```text
pin 10 (+) -> measured 9.94 kOhm -> OPA-OLD pin 14 [VERIFIED]
pin 9 (-)  -> direct jumper -> pin 8 OUT [VERIFIED]
pin 8 OUT  -> direct jumper -> pin 9 (-) [VERIFIED]
           -> 10 kOhm -> OPA-I pin 12 (+) [VERIFIED]
```

Scope: pin 14 ~2.6139 Vpp, pin 8 ~2.6106 Vpp, phase delta ~0.143 degrees.

## E16.10 OPA-I section C DUT-LOW buffer

```text
pin 10 (+) -> measured 10.11 kOhm -> DUT-LOW [VERIFIED]
pin 9 (-)  -> direct jumper -> pin 8 OUT [VERIFIED]
pin 8 OUT  -> direct jumper -> pin 9 (-) [VERIFIED]
           -> 10 kOhm -> OPA-I pin 13 (-) [VERIFIED]
```

Scope confirms unity behavior.

## E16.11 OPA-I section D difference stage

```text
pin 12 (+) -> 10 kOhm -> GND [VERIFIED]
           -> 10 kOhm -> OPA-OLD pin 8 [VERIFIED]
pin 13 (-) -> 10 kOhm -> OPA-I pin 8 [VERIFIED]
           -> 10 kOhm -> pin 14 OUT [VERIFIED]
pin 14 OUT -> 10 kOhm -> pin 13 (-) [VERIFIED]
           -> direct -> OPA-I pin 5 (+) [VERIFIED]
```

Functional relation:

```text
V(pin14) = V(OPA-OLD pin8) - V(OPA-I pin8)
```

## E16.12 OPA-I section B / MAX4052-I current PGA

```text
OPA-I pin 5 (+) [VERIFIED]
  -> direct from OPA-I pin 14

OPA-I pin 6 (-) [VERIFIED]
  -> direct -> U206/MAX4052-I pin 13 COMA
  -> direct -> U206/MAX4052-I pin 3 COMB

OPA-I pin 7 OUT [VERIFIED]
  -> direct -> U206 pin 12 N00A
  -> direct -> U206 pin 1 N00B
  -> ~28.88 kOhm path -> OPA-OLD pin 2 (-)
```

Measured resistance from OPA-I pin 7 to U206 switched nodes:

```text
pin 2   24.60 kOhm
pin 4   28.81 kOhm
pin 5   28.91 kOhm
pin 11  28.81 kOhm
pin 14  28.91 kOhm
pin 15  24.52 kOhm
```

The U206 switch selects taps on the R228/R229/R230/R231 ladder shown in the
production schematic. COMA/COMB are the OPA-I pin-6 return; N00A/N00B are
directly tied to OPA-I pin 7.

At selected I-PGA 1x:

```text
OPA-I pin 5 ~3.1667 Vpp
OPA-I pin 7 ~3.1627 Vpp
gain          ~0.999x
```

**Status: TOPOLOGY VERIFIED; 1x STATE FUNCTIONALLY VERIFIED**

## E16.13 OPA-OLD section A current ADC conditioner / GP26

```text
OPA-I pin 7 -> measured 28.88 kOhm -> OPA-OLD pin 2 (-) [VERIFIED]
OPA-OLD pin 1 OUT -> measured 10.25 kOhm -> pin 2 (-) [VERIFIED]
OPA-OLD pin 3 (+) -> VREF (~1.34 V) [VERIFIED]
OPA-OLD pin 1 OUT -> direct (~0.3 Ohm) -> Pico GP26 / ADC0 [VERIFIED]
```

Physical resistor ratio:

```text
10.25 / 28.88 ~= 0.3549
```

This closely matches the nominal firmware conditioner factor of ~0.354, although
the Rev E simultaneous scope Vpp ratio was ~0.3225 and remains to be explained.

## E16.14 Current measurement signal flow

```text
DUT-LOW
  |
  +--21.9 kOhm--> OPA-OLD D TIA
  |                  |
  |                  +-- selected MAX4582-I Rf
  |                  |
  |                  v
  |             OPA-OLD pin 14
  |                  |
  |                9.94 kOhm
  |                  v
  |             OPA-OLD C unity buffer
  |                  |
  |             OPA-OLD pin 8
  |                  |
  |                  +---------------------+
  |                                        |
  +--10.11 kOhm--> OPA-I C unity buffer    |
                         |                  |
                    OPA-I pin 8             |
                         |                  |
                         +------> OPA-I D <--+
                                      |
                                 OPA-I pin 14
                                      |
                                    direct
                                      v
                                 OPA-I pin 5
                                      |
                               OPA-I B / PGA-I
                                      |
                                 OPA-I pin 7
                                      |
                                  28.88 kOhm
                                      v
                                 OPA-OLD A
                                      |
                                 OPA-OLD pin 1
                                      |
                                    direct
                                      v
                                 GP26 / ADC0
```

## E16.15 Voltage measurement signal flow

```text
H_CUR / DUT-HIGH -> OPA-V C unity buffer --+
                                              |
                                              +-> OPA-V A differential stage
                                              |      (~0.982x differential)
DUT-LOW          -> OPA-V B unity buffer ----+
                                                     |
                                                     v
                                                OPA-V pin 1
                                                     |
                                                OPA-I A / PGA-V
                                                     |
                                                OPA-I pin 1
                                                     |
                                             OPA-OLD B conditioner
                                                     |
                                                     v
                                                GP27 / ADC1
```

## E16.16 ADC endpoints

```text
I_MEAS_ADC [VERIFIED]
  -> OPA-OLD pin 1
  -> Pico GP26 / ADC0

V_MEAS_ADC [VERIFIED]
  -> OPA-OLD pin 7
  -> Pico GP27 / ADC1
```

## E16.17 Range and PGA controls

```text
RANGE_SEL_A/B
  -> MAX4582-V
  -> MAX4582-I

PGA_V_A/B
  -> PGA-V / MAX4052 voltage gain network

PGA_I_A/B
  -> U206 / MAX4052-I current gain network
```

MAX4582-V and MAX4582-I share the range-select state but perform different
functions: excitation/servo feedback versus current-TIA feedback.

## E16.18 Known remaining documentation / analysis items

```text
TO VERIFY / COMPLETE:
  - OPA-V section D pins 12/13/14, if used on the breadboard.
  - Full VREF divider source/component map.
  - Exact installed low/mid MAX4582-V resistor values if not already measured.
  - Full gain characterization of PGA-I 5x/25x/101x states when needed.
  - Reconcile OPA-OLD A measured scope transfer (~0.3225) with its measured
    resistor ratio (~0.3549).
  - Derive the production-style Rev F DUT-to-GP26/GP27 transfer equation.
  - Replace or revise the legacy POC impedance equation only after that
    derivation is complete.
  - Final absolute magnitude/phase calibration after topology/math is frozen.
```

**This E16 section is the authoritative consolidated Rev E netlist.**

---

# Rev F High-Frequency Acquisition / Analog Bandwidth Addendum

**Revision:** Rev F  
**Date:** 2026-11-23

This addendum records the high-frequency acquisition, ADC channel-match,
autoranging, and analog-path characterization performed after Rev E. Where this
section conflicts with earlier revision discussion, **Rev F is authoritative**
for the current breadboard and firmware behavior.

## F1. Rev F objectives

Rev F addressed four related questions:

1. Whether the RP2040 ADC/DMA path could acquire enough samples per cycle for
   useful LCR measurements through the 100--110 kHz region.
2. Whether round-robin ADC0/ADC1 timing skew or Goertzel processing was causing
   the large high-frequency magnitude/phase error seen with a known resistor.
3. Where the remaining high-frequency error was introduced in the analog front
   end.
4. Whether firmware autoranging could be improved without encoding a
   breadboard-specific workaround that would need to be removed for the
   production PCB.

The principal characterization DUT remained the known approximately 996 Ohm
resistor used during the Rev E analog walk.

## F2. High-rate RP2040 ADC clock configuration

The LCR acquisition path now runs from a 192 MHz system clock with `clk_adc`
sourced directly from PLL_SYS at the same rate.

```text
clk_sys:                  192 MHz
clk_adc:                  192 MHz
minimum programmed period: 192 clk_adc cycles
maximum aggregate rate:     1.0 MS/s
round-robin channels:        ADC0 + ADC1
maximum per-channel rate:    approximately 500 kS/s
```

The 192-cycle minimum programmed conversion period is the validated programmed
mode. The experimental free-running 2 MS/s aggregate mode was deliberately not
enabled because the 1 MS/s path proved sufficient to isolate the remaining
analog error.

The acquisition ceiling is calculated from the actual configured ADC clock
rather than from the previous fixed 250 kS/s aggregate constant.

**Status: VERIFIED**

## F3. Scope ADC clock restoration

LCR mode changes `clk_adc` away from the stock 48 MHz source expected by the
oscilloscope acquisition code. Rev F therefore restores `clk_adc` to PLL_USB at
48 MHz before the Scope DMA/ADC setup is reapplied.

```text
Enter LCR:
  clk_adc -> PLL_SYS -> 192 MHz

Exit LCR:
  clk_adc -> PLL_USB -> 48 MHz
  then reapply Scope dmaadc_setup()
```

This prevents the Scope timebase from inheriting the LCR ADC clock.

**Status: VERIFIED / REQUIRED MODE-HANDOFF BEHAVIOR**

## F4. High-rate capture validation

At high frequency, the measured aggregate acquisition rate closely tracks the
programmed 1 MS/s rate.

Representative results:

```text
50 kHz:
  programmed aggregate: approximately 1000 kS/s
  measured aggregate:   approximately 997--1000 kS/s
  samples/cycle/channel: approximately 10

100 kHz:
  measured aggregate:   approximately 1 MS/s
  samples/cycle/channel: approximately 5

110 kHz:
  measured aggregate:   approximately 997 kS/s
  samples/cycle/channel: approximately 4.5
```

The acquisition-rate work therefore removed the earlier digital sample-rate
limitation. High-frequency absolute impedance error remained, which motivated
the analog-path characterization below.

**Status: VERIFIED**

## F5. Direct ADC channel-match diagnostic

A one-shot channel-match diagnostic was used to separate ADC/DSP error from the
analog front end.

For this test the normal OPA-OLD outputs were disconnected from GP26/GP27 and
the same raw AD9833 signal, taken before the AC-coupling capacitor, was applied
to both ADC inputs.

Raw AD9833 test source at approximately 1 kHz:

```text
DC midpoint: approximately 0.357 V
Vpp:         approximately 0.641 V
maximum:     approximately 0.678 V
```

This source remained safely inside the Pico ADC input range.

### F5.1 Channel-match results

```text
Frequency   ADC1/ADC0   Raw phase   Predicted skew   Corrected phase
100 Hz      1.0014       3.547 deg      3.600 deg       -0.053 deg
1 kHz       1.0013       3.595 deg      3.600 deg       -0.005 deg
10 kHz      1.0002       3.568 deg      3.600 deg       -0.032 deg
20 kHz      0.9993       7.357 deg      7.200 deg       +0.157 deg
30 kHz      1.0012      10.750 deg     10.800 deg       -0.050 deg
40 kHz      0.9994      14.440 deg     14.400 deg       +0.040 deg
50 kHz      0.9997      18.235 deg     18.000 deg       +0.235 deg
63 kHz      1.0011      22.637 deg     22.680 deg       -0.043 deg
80 kHz      1.0016      28.726 deg     28.800 deg       -0.074 deg
100 kHz     1.0000      35.944 deg     36.000 deg       -0.056 deg
110 kHz     1.0010      39.617 deg     39.600 deg       +0.017 deg
```

The amplitude ratio remains within roughly +/-0.2 percent and the corrected
phase remains within approximately +/-0.24 degree through 110 kHz.

This clears the following digital path as the dominant source of the observed
high-frequency LCR error:

```text
ADC0/ADC1 relative gain
round-robin sample ordering
DMA acquisition
Goertzel processing
round-robin timing-skew prediction
phasor de-skew correction
192 MHz clk_adc / 1 MS/s aggregate acquisition
```

**Status: VERIFIED / PASS**

The diagnostic code is retained for future hardware regression testing, but the
one-shot automatic invocation is disabled during normal operation.

## F6. 996 Ohm resistor high-frequency symptom

With normal breadboard wiring and the switched approximately 100 kOhm current
feedback range, the known resistor remains stable but becomes progressively
incorrect as frequency rises.

Representative behavior:

```text
approximately 1 kHz:    approximately 1.04--1.05 kOhm, near-zero phase
50 kHz:                 approximately 1.41--1.43 kOhm, about +34 deg
100 kHz:                approximately 2.1 kOhm, about +44 deg
110 kHz:                approximately 2.2 kOhm, about +44 deg
```

The high-rate ADC validation above shows that this is not primarily a sampling
rate or ADC channel-matching failure.

## F7. DUT-terminal high-frequency check

The actual DUT terminal signals were compared directly.

Representative measurements:

```text
1 kHz:
  H_CUR Vpp:   approximately 0.655 V
  DUT-LOW Vpp: approximately 0.622 V
  phase:       approximately 2.37 deg

100 kHz:
  H_CUR Vpp:   approximately 0.681 V
  DUT-LOW Vpp: approximately 0.658 V
  phase:       approximately 4.70 deg
```

The DUT terminals themselves therefore do not exhibit the tens of degrees of
phase shift reported by the complete LCR measurement. Most of the error is
introduced downstream in the measurement electronics.

**Status: VERIFIED**

## F8. Voltage-path checkpoint

The OPA-V differential output was checked at 1 kHz and 100 kHz.

Representative measurements:

```text
1 kHz:
  H_CUR:       approximately 0.641 Vpp
  OPA-V pin 1: approximately 33 mVpp
  relative phase: approximately 7.9 deg

100 kHz:
  H_CUR:       approximately 0.696 Vpp
  OPA-V pin 1: approximately 100 mVpp
  relative phase: approximately 28.8 deg
```

Because OPA-V pin 1 is the small differential result rather than a buffered copy
of H_CUR, its phase relative to H_CUR cannot be interpreted directly as voltage
path delay. This test did not identify a voltage-path error large enough by
itself to explain the complete high-frequency LCR failure.

## F9. Current TIA high-frequency characterization

The current TIA was identified as the dominant breadboard high-frequency error
source when using the switched approximately 100 kOhm feedback path.

Test points:

```text
C1 = DUT-LOW
C2 = OPA-OLD pin 14 / TIA output
DUT = approximately 996 Ohm resistor
```

### F9.1 Switched approximately 100 kOhm feedback path

```text
1 kHz:
  DUT-LOW:     approximately 0.619 Vpp
  TIA output:  approximately 2.647 Vpp
  phase:       approximately 178.1 deg
  magnitude ratio: approximately 4.28

50 kHz:
  DUT-LOW:     approximately 0.648 Vpp
  TIA output:  approximately 2.307 Vpp
  phase:       approximately 148.6 deg
  phase error from inversion: approximately 31.4 deg

100 kHz:
  DUT-LOW:     approximately 0.655 Vpp
  TIA output:  approximately 1.748 Vpp
  phase:       approximately 130.7 deg
  phase error from inversion: approximately 49.3 deg
  magnitude ratio: approximately 2.67
```

The switched high-Rf path therefore exhibits both substantial gain rolloff and
phase loss in the same frequency region where the firmware reports excessive
impedance magnitude and positive phase.

**Status: VERIFIED / DOMINANT BREADBOARD HIGH-FREQUENCY LIMITATION**

## F10. Lower TIA ranges at 100 kHz

The approximately 10 kOhm feedback range produced a substantially cleaner TIA
response at 100 kHz:

```text
DUT-LOW:     approximately 0.622 Vpp
TIA output:  approximately 0.380 Vpp
phase:       approximately 171.5 deg
phase error: approximately 8.5 deg
```

At 50 kHz the same range measured approximately 171.9 degrees, or about 8.1
degrees from ideal inversion.

The approximately 1 kOhm and 100 Ohm ranges produced insufficient TIA output
SNR for this 996 Ohm / 100 kHz test. Automatic scope frequency/phase extraction
was not reliable on those low-amplitude outputs, so their displayed phase values
must not be treated as valid transfer measurements.

This establishes a breadboard usable-range window but does **not** justify a
hard-coded production firmware frequency/Rf restriction.

## F11. TIA summing-node observation

At 100 kHz on the switched approximately 100 kOhm range, OPA-OLD pin 13 no
longer appeared as clean as the low-frequency virtual-ground behavior.
Approximately tens of millivolts peak-to-peak of activity/noise were visible at
the summing node while pin 14 retained a clean approximately 100 kHz output.

This observation is qualitative because a passive scope probe can itself load a
high-impedance summing node. It supports, but does not independently prove, a
feedback-network bandwidth/parasitic limitation.

## F12. Direct 100 kOhm feedback bypass experiment

To separate the op-amp/TIA topology from the switched breadboard feedback
interconnect, the MAX4582 high-range feedback path was temporarily bypassed with
a short direct approximately 100 kOhm resistor from OPA-OLD pin 14 to pin 13.
The normal switched high-range path was isolated for the experiment.

### F12.1 Results

```text
50 kHz, direct approximately 100 kOhm:
  DUT-LOW:     approximately 0.631 Vpp
  TIA output:  approximately 2.727 Vpp
  phase:       approximately 173.4 deg
  phase error: approximately 6.6 deg

100 kHz, direct approximately 100 kOhm:
  DUT-LOW:     approximately 0.629 Vpp
  TIA output:  approximately 2.727 Vpp
  phase:       approximately 167.0 deg
  phase error: approximately 13.0 deg
```

Comparison:

```text
                         50 kHz             100 kHz
Switched 100 kOhm        148.6 deg          130.7 deg
Direct 100 kOhm          173.4 deg          167.0 deg
Recovered phase          about 24.8 deg     about 36.3 deg
```

The direct resistor also removes most of the switched-path gain rolloff.

**Conclusion:** the breadboard MAX4582 high-Rf feedback interconnect/parasitics
are the dominant source of the severe high-frequency TIA error. The remaining
approximately 6.6 degree error at 50 kHz and 13 degree error at 100 kHz shows
that the switched path is not necessarily the only high-frequency contributor.

**Status: VERIFIED / BREADBOARD-SPECIFIC CHARACTERIZATION**

## F13. Production schematic comparison

The production analog-front-end schematic uses the same basic selectable
current-feedback architecture with nominal 110 Ohm, 1 kOhm, 10 kOhm, and 100
kOhm feedback resistors through a MAX4582.

The 100 nF capacitors shown on the production analog-front-end schematic are
power-supply decoupling capacitors. No intentional capacitor is shown in
parallel with the selectable TIA feedback resistors.

The production PCB must therefore be characterized before concluding that the
breadboard high-Rf bandwidth limitation applies to production hardware. PCB
routing should have substantially less parasitic interconnect than the
breadboard implementation.

**Do not encode the breadboard high-frequency 100 kOhm limitation as a
production firmware frequency cutoff.**

## F14. Autoranging policy refinement

The adaptive current autoranger retains the existing amplitude/headroom safety
logic and now distinguishes between a preferred signal region and merely usable
excess gain.

```text
LCR_AUTORANGE_LOW:          300 ADC counts
LCR_AUTORANGE_TARGET_HIGH:  900 ADC counts
LCR_AUTORANGE_HIGH:        1800 ADC counts
LCR_OL_CURRENT_MIN:          10 ADC counts
```

Policy:

```text
< 300 counts
  -> current signal is weak; increase Rf when available

300--900 counts
  -> preferred measurement region; retain current range

900--1800 counts
  -> probe one lower Rf range
  -> keep the lower range only if it still provides at least 300 counts
  -> otherwise restore the previous range and its completed capture

> 1800 counts or saturated
  -> current range is excessive/unusable; move to a lower Rf
```

This is intentionally frequency-independent and does not contain knowledge of
the breadboard MAX4582 high-frequency limitation.

For the approximately 996 Ohm resistor, the switched 100 kOhm range produces
only about 630 counts at 1 kHz, 538 counts at 50 kHz, and 404--409 counts at
100 kHz. Those amplitudes remain inside the generic preferred window, so the
autoranger correctly has no hardware-independent reason to reject that range.

**Status: IMPLEMENTED / PRODUCTION-SAFE POLICY**

## F15. Rev F firmware/performance context

The high-frequency work builds on the preceding LCR performance changes:

- LIVE measurement starts are rate-limited to avoid starving UI/network work.
- TIA and voltage-PGA autoranging retain the previously successful state and
  adjust only when signal quality requires it.
- The AD9833 settling delay occurs only after a real frequency change rather
  than on every measurement.
- The Core 1 web-service hang was isolated to repeated `MDNS.update()` calls;
  the repeated update call was removed while mDNS initialization is retained.
- Scope/LCR touch-release handoff prevents the LCR Back touch from being
  interpreted as repeated Scope menu selections.
- The web interface now provides basic Scope/LCR mode switching as a fallback
  when the physical display/touch interface is unavailable.

These changes are functional/firmware context rather than breadboard netlist
changes, but they define the Rev F test environment.

## F16. Rev F conclusions

1. The 192 MHz `clk_adc`, 1 MS/s aggregate acquisition path is validated and
   should be retained.
2. ADC0/ADC1 amplitude matching, round-robin skew prediction, DMA capture, and
   Goertzel/de-skew processing are validated through 110 kHz.
3. The severe high-frequency error seen with the known resistor is primarily an
   analog breadboard problem, not a digital acquisition problem.
4. The switched approximately 100 kOhm MAX4582-I feedback path is the dominant
   breadboard high-frequency limitation.
5. A direct approximately 100 kOhm feedback resistor recovers most of the lost
   gain and phase, strongly implicating breadboard/switch interconnect
   parasitics.
6. No breadboard-derived frequency/Rf cutoff or phase/gain correction should be
   hard-coded into production firmware.
7. The production PCB must repeat the range-by-range high-frequency transfer
   characterization before final absolute magnitude/phase calibration.
8. Generic autoranging improvements based on amplitude/headroom are retained
   because they remain valid independent of board implementation.

## F17. Production-board validation items

```text
REQUIRED WHEN PRODUCTION PCB IS AVAILABLE:
  - Repeat direct ADC channel-match test through at least 110 kHz.
  - Characterize each TIA Rf range versus frequency for gain and phase.
  - Pay particular attention to the nominal 100 kOhm switched feedback path.
  - Characterize voltage-path gain and phase versus frequency.
  - Determine whether per-range/frequency calibration is required.
  - Do not reuse breadboard high-frequency correction values as production
    calibration constants.
  - Complete final absolute resistor/capacitor/inductor calibration only after
    production transfer functions are measured.
```

## F18. Rev F revision summary

- Raised LCR ADC acquisition capability from the former 250 kS/s aggregate
  ceiling to a validated approximately 1 MS/s aggregate rate.
- Added explicit restoration of the Scope 48 MHz ADC clock when leaving LCR.
- Validated ADC0/ADC1 channel matching and timing-skew correction from 100 Hz
  through 110 kHz using a common raw AD9833 source.
- Demonstrated corrected ADC phase residuals within approximately +/-0.24 degree
  through the complete diagnostic frequency range.
- Localized the large high-frequency known-resistor error to the analog current
  TIA rather than the RP2040 acquisition/DSP path.
- Characterized severe gain/phase degradation of the breadboard switched
  approximately 100 kOhm MAX4582-I feedback path.
- Demonstrated major recovery when the switched high-Rf path is bypassed with a
  direct approximately 100 kOhm feedback resistor.
- Confirmed that the production schematic does not specify a TIA feedback
  compensation capacitor; visible 100 nF capacitors are supply decoupling.
- Added a production-safe current autorange preferred window with downward range
  probing while avoiding any breadboard-specific frequency cutoff.
- Deferred final high-frequency absolute calibration to production-board
  characterization.

# F19. Authoritative consolidated Rev F netlist

The following is the complete Rev F breadboard wiring reference. It preserves
the Rev E consolidated netlist because Rev F changed acquisition behavior and
characterized analog bandwidth but did not permanently alter the normal
breadboard wiring. Temporary direct-ADC and direct-100-kOhm diagnostic jumpers
used during Rev F testing are **not** part of the normal Rev F netlist.

Status notation:

```text
[VERIFIED]             direct continuity and/or scope verification
[FUNCTIONALLY VERIFIED] transfer verified by scope against expected behavior
[PREVIOUSLY TRACED]    older physical tracing not repeated in the latest pass
[TO VERIFY]            incomplete current-breadboard documentation
[EXPERIMENTAL]         diagnostic/prototype modification, not normal wiring
```


This is the single consolidated wiring reference for the current Rev E
breadboard. It supersedes earlier distributed netlists where they conflict.
Historical sections remain useful as revision history.

Status notation:

```text
[VERIFIED]             direct continuity and/or scope verification
[FUNCTIONALLY VERIFIED] transfer verified by scope against expected behavior
[PREVIOUSLY TRACED]    older physical tracing not repeated in Rev E
[TO VERIFY]            incomplete current-breadboard documentation
[EXPERIMENTAL]         diagnostic/prototype modification
```

## F19.1 Power and common ground

```text
+3V5_ANALOG [VERIFIED]
  -> OPA2192 pin 8 V+
  -> OPA-V pin 4 V+
  -> OPA-I pin 4 V+
  -> OPA-OLD pin 4 V+
  -> MAX4582-V pin 16 VCC
  -> MAX4582-I pin 16 VCC
  -> MAX4052/PGA devices VCC as built

-3V5_ANALOG [VERIFIED]
  -> OPA2192 pin 4 V-
  -> OPA-V pin 11 V-
  -> OPA-I pin 11 V-
  -> OPA-OLD pin 11 V-
  -> MAX4582-V pin 7 VEE
  -> MAX4582-I pin 7 VEE
  -> MAX4052/PGA devices VEE as built

COMMON_GND [VERIFIED / CRITICAL]
  -> Pico GND
  -> ADK COM/GND
  -> analog breadboard ground
  -> MAX4582-V pins 6 + 8
  -> MAX4582-I pins 6 + 8
  -> MAX4052/PGA inhibit/ground connections as built
```

## F19.2 AD9833 excitation and H_CUR servo

```text
AD9833 OUT
  -> (+) 1 uF (-) AC-coupling capacitor [EXPERIMENTAL / WORKING]
  -> OPA2192 pin 3 (+)

OPA2192 pin 3 (+)
  -> 100 kOhm -> GND [EXPERIMENTAL / WORKING]

OPA2192 section A [VERIFIED]
  pin 1 OUT -> MAX4582-V pins 13 + 3
  pin 2 (-) -> H_CUR / DUT-HIGH
  pin 3 (+) -> AC-coupled AD9833 OUT

OPA2192 section B [VERIFIED]
  pin 5 (+) -> GND
  pin 6 (-) -> pin 7 OUT
  pin 7 OUT -> pin 6 (-)
```

The AC-coupling change removes the AD9833 ~0.349 V DC midpoint from the analog
measurement front end while preserving the excitation waveform.

## F19.3 DUT primary nodes

```text
H_CUR / DUT-HIGH [VERIFIED]
  -> DUT high terminal
  -> OPA2192 pin 2 (-)
  -> selected MAX4582-V excitation/servo feedback path
  -> 10 kOhm -> OPA-V pin 10 (+)

DUT-LOW [VERIFIED]
  -> DUT low terminal
  -> ~10 kOhm -> OPA-V pin 5 (+)
  -> measured 10.11 kOhm -> OPA-I pin 10 (+)
  -> measured 21.9 kOhm -> OPA-OLD pin 13 (-)
```

## F19.4 OPA-V complete known netlist

```text
Section A -- DUT differential-voltage stage [VERIFIED]
  pin 1 OUT -> measured 9.76 kOhm -> pin 2 (-)
            -> direct -> OPA-I pin 3 (+)
  pin 2 (-) -> measured 9.93 kOhm -> pin 7 OUT
            -> measured 9.76 kOhm -> pin 1 OUT
  pin 3 (+) -> measured 10.16 kOhm -> pin 8 OUT
            -> measured 9.97 kOhm -> GND

  measured ratio match:
    Rfb/Rin(-) ~= 0.9829
    Rgnd/Rin(+) ~= 0.9813
    differential transfer ~= 0.982x

Section B -- DUT-LOW buffer [VERIFIED]
  pin 5 (+) -> ~10 kOhm -> DUT-LOW
  pin 6 (-) -> direct -> pin 7 OUT
  pin 7 OUT -> direct -> pin 6 (-)
            -> measured 9.93 kOhm -> pin 2 (-)

Section C -- DUT-HIGH/H_CUR buffer [VERIFIED]
  pin 8 OUT -> direct -> pin 9 (-)
            -> measured 10.16 kOhm -> pin 3 (+)
  pin 9 (-) -> direct -> pin 8 OUT
  pin 10 (+) -> 10 kOhm -> H_CUR / DUT-HIGH

Section D
  pins 12/13/14 -> TO VERIFY / unused status not yet documented
```

## F19.5 Voltage PGA / OPA-I section A / PGA-V

```text
OPA-V pin 1 -> direct -> OPA-I pin 3 (+) [VERIFIED]

OPA-I section A [VERIFIED]
  pin 1 OUT -> PGA-V pins 12 + 1
            -> 22 kOhm -> OPA-OLD pin 6
  pin 2 (-) -> PGA-V pins 13 + 3
  pin 3 (+) -> OPA-V pin 1
```

PGA-V control:

```text
GP18 -> PGA-V A / pin 10
GP19 -> PGA-V B / pin 9

A B
0 0 -> 1x
0 1 -> 5x
1 1 -> 25x
1 0 -> 101x
```

Rev E functional characterization:

```text
forced 25x:
  OPA-V pin 1 amplitude ~12.498 mV
  OPA-I pin 1 amplitude ~320.09 mV
  measured gain         ~25.61x
```

## F19.6 Voltage ADC conditioner / GP27

```text
OPA-I pin 1 -> 22 kOhm -> OPA-OLD pin 6 (-) [VERIFIED / PREVIOUSLY TRACED]
OPA-OLD pin 5 (+) -> VREF [VERIFIED]
OPA-OLD pin 7 OUT -> GP27 / ADC1 / V_MEAS [VERIFIED]
```

Known feedback network remains as documented in Rev D/C.

Rev E functional transfer at ~100 Hz:

```text
OPA-I pin 1:          ~0.63699 Vpp
OPA-OLD pin 7 / GP27: ~0.44241 Vpp
transfer magnitude:   ~0.6945
phase:                ~179.15 degrees
```

## F19.7 MAX4582-I TIA feedback network

```text
MAX4582-I pin 13 -> OPA-OLD pin 14 OUT  ~0.3 Ohm [VERIFIED]
MAX4582-I pin 3  -> OPA-OLD pin 14 OUT  ~0.3 Ohm [VERIFIED]

OPA-OLD pin 13 (-) -> 102.3 Ohm  -> MAX4582-I pin 12 [VERIFIED]
OPA-OLD pin 13 (-) -> 1.001 kOhm -> MAX4582-I pin 14 [VERIFIED]
OPA-OLD pin 13 (-) -> 10.12 kOhm -> MAX4582-I pin 15 [VERIFIED]
OPA-OLD pin 13 (-) -> 97.9 kOhm  -> MAX4582-I pin 11 [VERIFIED]
```

Firmware effective feedback-path values currently remain:

```text
100 Ohm range:  100.75 Ohm
1 kOhm range:   1024.05 Ohm
10 kOhm range:  10081.92 Ohm
100 kOhm range: 99217.90 Ohm
```

These are feedback-path calibration values, not a complete Rev E current-channel
transfer calibration.

## F19.8 OPA-OLD section D current TIA

```text
pin 12 (+) -> GND [VERIFIED]
pin 13 (-) -> measured 21.9 kOhm -> DUT-LOW [VERIFIED]
           -> selected MAX4582-I feedback resistor [VERIFIED]
pin 14 OUT -> MAX4582-I pins 13 + 3 [VERIFIED]
           -> measured 9.94 kOhm -> OPA-OLD pin 10 (+) [VERIFIED]
```

100 Hz verification on the 100 kOhm range:

```text
predicted gain from resistor ratio: ~4.470
measured gain:                      ~4.468
inversion:                          ~180 degrees
```

## F19.9 OPA-OLD section C TIA-output buffer

```text
pin 10 (+) -> measured 9.94 kOhm -> OPA-OLD pin 14 [VERIFIED]
pin 9 (-)  -> direct jumper -> pin 8 OUT [VERIFIED]
pin 8 OUT  -> direct jumper -> pin 9 (-) [VERIFIED]
           -> 10 kOhm -> OPA-I pin 12 (+) [VERIFIED]
```

Scope: pin 14 ~2.6139 Vpp, pin 8 ~2.6106 Vpp, phase delta ~0.143 degrees.

## F19.10 OPA-I section C DUT-LOW buffer

```text
pin 10 (+) -> measured 10.11 kOhm -> DUT-LOW [VERIFIED]
pin 9 (-)  -> direct jumper -> pin 8 OUT [VERIFIED]
pin 8 OUT  -> direct jumper -> pin 9 (-) [VERIFIED]
           -> 10 kOhm -> OPA-I pin 13 (-) [VERIFIED]
```

Scope confirms unity behavior.

## F19.11 OPA-I section D difference stage

```text
pin 12 (+) -> 10 kOhm -> GND [VERIFIED]
           -> 10 kOhm -> OPA-OLD pin 8 [VERIFIED]
pin 13 (-) -> 10 kOhm -> OPA-I pin 8 [VERIFIED]
           -> 10 kOhm -> pin 14 OUT [VERIFIED]
pin 14 OUT -> 10 kOhm -> pin 13 (-) [VERIFIED]
           -> direct -> OPA-I pin 5 (+) [VERIFIED]
```

Functional relation:

```text
V(pin14) = V(OPA-OLD pin8) - V(OPA-I pin8)
```

## F19.12 OPA-I section B / MAX4052-I current PGA

```text
OPA-I pin 5 (+) [VERIFIED]
  -> direct from OPA-I pin 14

OPA-I pin 6 (-) [VERIFIED]
  -> direct -> U206/MAX4052-I pin 13 COMA
  -> direct -> U206/MAX4052-I pin 3 COMB

OPA-I pin 7 OUT [VERIFIED]
  -> direct -> U206 pin 12 N00A
  -> direct -> U206 pin 1 N00B
  -> ~28.88 kOhm path -> OPA-OLD pin 2 (-)
```

Measured resistance from OPA-I pin 7 to U206 switched nodes:

```text
pin 2   24.60 kOhm
pin 4   28.81 kOhm
pin 5   28.91 kOhm
pin 11  28.81 kOhm
pin 14  28.91 kOhm
pin 15  24.52 kOhm
```

The U206 switch selects taps on the R228/R229/R230/R231 ladder shown in the
production schematic. COMA/COMB are the OPA-I pin-6 return; N00A/N00B are
directly tied to OPA-I pin 7.

At selected I-PGA 1x:

```text
OPA-I pin 5 ~3.1667 Vpp
OPA-I pin 7 ~3.1627 Vpp
gain          ~0.999x
```

**Status: TOPOLOGY VERIFIED; 1x STATE FUNCTIONALLY VERIFIED**

## F19.13 OPA-OLD section A current ADC conditioner / GP26

```text
OPA-I pin 7 -> measured 28.88 kOhm -> OPA-OLD pin 2 (-) [VERIFIED]
OPA-OLD pin 1 OUT -> measured 10.25 kOhm -> pin 2 (-) [VERIFIED]
OPA-OLD pin 3 (+) -> VREF (~1.34 V) [VERIFIED]
OPA-OLD pin 1 OUT -> direct (~0.3 Ohm) -> Pico GP26 / ADC0 [VERIFIED]
```

Physical resistor ratio:

```text
10.25 / 28.88 ~= 0.3549
```

This closely matches the nominal firmware conditioner factor of ~0.354, although
the Rev E simultaneous scope Vpp ratio was ~0.3225 and remains to be explained.

## F19.14 Current measurement signal flow

```text
DUT-LOW
  |
  +--21.9 kOhm--> OPA-OLD D TIA
  |                  |
  |                  +-- selected MAX4582-I Rf
  |                  |
  |                  v
  |             OPA-OLD pin 14
  |                  |
  |                9.94 kOhm
  |                  v
  |             OPA-OLD C unity buffer
  |                  |
  |             OPA-OLD pin 8
  |                  |
  |                  +---------------------+
  |                                        |
  +--10.11 kOhm--> OPA-I C unity buffer    |
                         |                  |
                    OPA-I pin 8             |
                         |                  |
                         +------> OPA-I D <--+
                                      |
                                 OPA-I pin 14
                                      |
                                    direct
                                      v
                                 OPA-I pin 5
                                      |
                               OPA-I B / PGA-I
                                      |
                                 OPA-I pin 7
                                      |
                                  28.88 kOhm
                                      v
                                 OPA-OLD A
                                      |
                                 OPA-OLD pin 1
                                      |
                                    direct
                                      v
                                 GP26 / ADC0
```

## F19.15 Voltage measurement signal flow

```text
H_CUR / DUT-HIGH -> OPA-V C unity buffer --+
                                              |
                                              +-> OPA-V A differential stage
                                              |      (~0.982x differential)
DUT-LOW          -> OPA-V B unity buffer ----+
                                                     |
                                                     v
                                                OPA-V pin 1
                                                     |
                                                OPA-I A / PGA-V
                                                     |
                                                OPA-I pin 1
                                                     |
                                             OPA-OLD B conditioner
                                                     |
                                                     v
                                                GP27 / ADC1
```

## F19.16 ADC endpoints

```text
I_MEAS_ADC [VERIFIED]
  -> OPA-OLD pin 1
  -> Pico GP26 / ADC0

V_MEAS_ADC [VERIFIED]
  -> OPA-OLD pin 7
  -> Pico GP27 / ADC1
```

## F19.17 Range and PGA controls

```text
RANGE_SEL_A/B
  -> MAX4582-V
  -> MAX4582-I

PGA_V_A/B
  -> PGA-V / MAX4052 voltage gain network

PGA_I_A/B
  -> U206 / MAX4052-I current gain network
```

MAX4582-V and MAX4582-I share the range-select state but perform different
functions: excitation/servo feedback versus current-TIA feedback.

## F19.18 Known remaining documentation / analysis items

```text
TO VERIFY / COMPLETE:
  - OPA-V section D pins 12/13/14, if used on the breadboard.
  - Full VREF divider source/component map.
  - Exact installed low/mid MAX4582-V resistor values if not already measured.
  - Full gain characterization of PGA-I 5x/25x/101x states when needed.
  - Reconcile OPA-OLD A measured scope transfer (~0.3225) with its measured
    resistor ratio (~0.3549).
  - Derive the production-style Rev F DUT-to-GP26/GP27 transfer equation.
  - Replace or revise the legacy POC impedance equation only after that
    derivation is complete.
  - Final absolute magnitude/phase calibration after topology/math is frozen.
```

**This F19 section is the authoritative consolidated Rev F netlist.**

---

# Rev G Pico Pin-Ownership / Interface Cleanup Addendum

**Revision:** Rev G  
**Date:** 2026-11-26

This addendum records the full Pico/Pico W GPIO survey and the pin-conflict
cleanup completed after Rev F. Rev G does not change the verified analog
front-end topology documented in Rev F; it clarifies digital pin ownership and
removes obsolete assignments that conflicted with production-oriented hardware.

## G1. Full GPIO survey

The Scope, LCR, WebTask, ADC/DMA, DDS/PWM, FT6206, AD9833, and TFT_eSPI
configurations were reviewed together. The survey included direct pin constants
and peripheral remapping rather than relying only on `#define` pin names.

The effective TFT_eSPI configuration is `Setup60a_RP2040_ILI9341.h`, using
SPI1 on GP10-GP15. The FT6206 touchscreen is an independent I2C device on
GP4/GP5; TFT_eSPI resistive-touch support is not used.

## G2. Resolved pin conflicts

### G2.1 GP0 Scope PWM versus Serial1 TX

GP0 / physical pin 1 is retained as the Scope PWM output because that assignment
is part of the production-board design. The debug UART is transmit-only and was
moved to GP28 / physical pin 34.

```text
Before:
  GP0 -> Scope PWM + Serial1 TX      CONFLICT
  GP1 -> Serial1 RX

Rev G:
  GP0  -> Scope PWM
  GP1  -> unused
  GP28 -> Serial1 TX only
```

A test assignment of Serial1 TX to GP1 was rejected: GP1 is a UART RX-capable
location rather than the required UART TX mapping, and enabling that assignment
prevented normal web access. Moving Serial1 TX to GP28 restored normal operation.

**Status: VERIFIED**

### G2.2 GP9 TFT_eSPI TOUCH_CS versus LCR RANGE_SEL_B

The selected TFT_eSPI setup retained an obsolete resistive-touch definition:

```text
TOUCH_CS -> GP9
```

PicoLCR uses the FT6206 I2C capacitive touchscreen instead, so this assignment
was unnecessary and conflicted with the LCR range-select line. The `TOUCH_CS`
definition was commented out. TFT_eSPI optional-library warnings may be
suppressed with `DISABLE_ALL_LIBRARY_WARNINGS`; this does not enable SPI touch.

Rev G ownership:

```text
GP9 / physical pin 12 -> LCR RANGE_SEL_B only
```

**Status: VERIFIED**

### G2.3 GP18-GP21 Scope buttons versus LCR PGA selectors

The inherited Scope firmware assigned physical navigation buttons to GP18-GP21.
The current product direction uses the FT6206 touchscreen for navigation, while
LCR requires these four GPIOs for the voltage/current PGA selectors.

Rev G dedicates the pins to LCR:

```text
GP18 / physical pin 24 -> voltage PGA A
GP19 / physical pin 25 -> voltage PGA B
GP20 / physical pin 26 -> current PGA A
GP21 / physical pin 27 -> current PGA B
```

Scope no longer configures these four pins as `INPUT_PULLUP` or reads them as
physical navigation buttons. The legacy `CheckSW()` no-button control flow was
preserved so touchscreen and web behavior remain unchanged. Scope/LCR/Scope
transitions, touchscreen navigation, and web operation were tested after the
minimal ownership change.

**Status: VERIFIED**

## G3. Intentional shared ADC pins

GP26 and GP27 remain intentionally shared between the two instrument modes:

```text
GP26 / physical pin 31 / ADC0
  Scope -> CH0
  LCR   -> I_MEAS

GP27 / physical pin 32 / ADC1
  Scope -> CH1
  LCR   -> V_MEAS
```

This is resource sharing rather than a pin conflict. Scope/LCR ADC ownership is
already explicitly stopped, reconfigured, and restored during mode transitions.

**Status: VERIFIED / INTENTIONAL SHARING**

## G4. Rev G revision summary

- Completed a whole-project Pico/Pico W GPIO ownership survey.
- Retained GP0 / physical pin 1 as the production Scope PWM output.
- Moved transmit-only Serial1 debug output to GP28 / physical pin 34.
- Left GP1 / physical pin 2 unused.
- Removed the obsolete TFT_eSPI resistive-touch `TOUCH_CS` claim on GP9.
- Confirmed FT6206 touch uses I2C on GP4/GP5.
- Dedicated GP18-GP21 to the LCR voltage/current PGA selectors.
- Removed Scope electrical ownership of the obsolete physical navigation pins
  while preserving the established `CheckSW()` control flow.
- Retained GP26/GP27 as intentionally shared Scope/LCR ADC inputs.
- Verified Scope touchscreen, LCR operation, Scope/LCR transitions, and web
  access after the pin-ownership cleanup.

# G5. Authoritative consolidated Rev G netlist

The following is the complete Rev F breadboard wiring reference. It preserves
the Rev E consolidated netlist because Rev F changed acquisition behavior and
characterized analog bandwidth but did not permanently alter the normal
breadboard wiring. Temporary direct-ADC and direct-100-kOhm diagnostic jumpers
used during Rev F testing are **not** part of the normal Rev G netlist.

Status notation:

```text
[VERIFIED]             direct continuity and/or scope verification
[FUNCTIONALLY VERIFIED] transfer verified by scope against expected behavior
[PREVIOUSLY TRACED]    older physical tracing not repeated in the latest pass
[TO VERIFY]            incomplete current-breadboard documentation
[EXPERIMENTAL]         diagnostic/prototype modification, not normal wiring
```


This is the single consolidated wiring reference for the current Rev E
breadboard. It supersedes earlier distributed netlists where they conflict.
Historical sections remain useful as revision history.

Status notation:

```text
[VERIFIED]             direct continuity and/or scope verification
[FUNCTIONALLY VERIFIED] transfer verified by scope against expected behavior
[PREVIOUSLY TRACED]    older physical tracing not repeated in Rev E
[TO VERIFY]            incomplete current-breadboard documentation
[EXPERIMENTAL]         diagnostic/prototype modification
```

## G5.1 Power and common ground

```text
+3V5_ANALOG [VERIFIED]
  -> OPA2192 pin 8 V+
  -> OPA-V pin 4 V+
  -> OPA-I pin 4 V+
  -> OPA-OLD pin 4 V+
  -> MAX4582-V pin 16 VCC
  -> MAX4582-I pin 16 VCC
  -> MAX4052/PGA devices VCC as built

-3V5_ANALOG [VERIFIED]
  -> OPA2192 pin 4 V-
  -> OPA-V pin 11 V-
  -> OPA-I pin 11 V-
  -> OPA-OLD pin 11 V-
  -> MAX4582-V pin 7 VEE
  -> MAX4582-I pin 7 VEE
  -> MAX4052/PGA devices VEE as built

COMMON_GND [VERIFIED / CRITICAL]
  -> Pico GND
  -> ADK COM/GND
  -> analog breadboard ground
  -> MAX4582-V pins 6 + 8
  -> MAX4582-I pins 6 + 8
  -> MAX4052/PGA inhibit/ground connections as built
```

## G5.2 AD9833 excitation and H_CUR servo

```text
AD9833 OUT
  -> (+) 1 uF (-) AC-coupling capacitor [EXPERIMENTAL / WORKING]
  -> OPA2192 pin 3 (+)

OPA2192 pin 3 (+)
  -> 100 kOhm -> GND [EXPERIMENTAL / WORKING]

OPA2192 section A [VERIFIED]
  pin 1 OUT -> MAX4582-V pins 13 + 3
  pin 2 (-) -> H_CUR / DUT-HIGH
  pin 3 (+) -> AC-coupled AD9833 OUT

OPA2192 section B [VERIFIED]
  pin 5 (+) -> GND
  pin 6 (-) -> pin 7 OUT
  pin 7 OUT -> pin 6 (-)
```

The AC-coupling change removes the AD9833 ~0.349 V DC midpoint from the analog
measurement front end while preserving the excitation waveform.

## G5.3 DUT primary nodes

```text
H_CUR / DUT-HIGH [VERIFIED]
  -> DUT high terminal
  -> OPA2192 pin 2 (-)
  -> selected MAX4582-V excitation/servo feedback path
  -> 10 kOhm -> OPA-V pin 10 (+)

DUT-LOW [VERIFIED]
  -> DUT low terminal
  -> ~10 kOhm -> OPA-V pin 5 (+)
  -> measured 10.11 kOhm -> OPA-I pin 10 (+)
  -> measured 21.9 kOhm -> OPA-OLD pin 13 (-)
```

## G5.4 OPA-V complete known netlist

```text
Section A -- DUT differential-voltage stage [VERIFIED]
  pin 1 OUT -> measured 9.76 kOhm -> pin 2 (-)
            -> direct -> OPA-I pin 3 (+)
  pin 2 (-) -> measured 9.93 kOhm -> pin 7 OUT
            -> measured 9.76 kOhm -> pin 1 OUT
  pin 3 (+) -> measured 10.16 kOhm -> pin 8 OUT
            -> measured 9.97 kOhm -> GND

  measured ratio match:
    Rfb/Rin(-) ~= 0.9829
    Rgnd/Rin(+) ~= 0.9813
    differential transfer ~= 0.982x

Section B -- DUT-LOW buffer [VERIFIED]
  pin 5 (+) -> ~10 kOhm -> DUT-LOW
  pin 6 (-) -> direct -> pin 7 OUT
  pin 7 OUT -> direct -> pin 6 (-)
            -> measured 9.93 kOhm -> pin 2 (-)

Section C -- DUT-HIGH/H_CUR buffer [VERIFIED]
  pin 8 OUT -> direct -> pin 9 (-)
            -> measured 10.16 kOhm -> pin 3 (+)
  pin 9 (-) -> direct -> pin 8 OUT
  pin 10 (+) -> 10 kOhm -> H_CUR / DUT-HIGH

Section D
  pins 12/13/14 -> TO VERIFY / unused status not yet documented
```

## G5.5 Voltage PGA / OPA-I section A / PGA-V

```text
OPA-V pin 1 -> direct -> OPA-I pin 3 (+) [VERIFIED]

OPA-I section A [VERIFIED]
  pin 1 OUT -> PGA-V pins 12 + 1
            -> 22 kOhm -> OPA-OLD pin 6
  pin 2 (-) -> PGA-V pins 13 + 3
  pin 3 (+) -> OPA-V pin 1
```

PGA-V control:

```text
GP18 -> PGA-V A / pin 10
GP19 -> PGA-V B / pin 9

A B
0 0 -> 1x
0 1 -> 5x
1 1 -> 25x
1 0 -> 101x
```

Rev E functional characterization:

```text
forced 25x:
  OPA-V pin 1 amplitude ~12.498 mV
  OPA-I pin 1 amplitude ~320.09 mV
  measured gain         ~25.61x
```

## G5.6 Voltage ADC conditioner / GP27

```text
OPA-I pin 1 -> 22 kOhm -> OPA-OLD pin 6 (-) [VERIFIED / PREVIOUSLY TRACED]
OPA-OLD pin 5 (+) -> VREF [VERIFIED]
OPA-OLD pin 7 OUT -> GP27 / ADC1 / V_MEAS [VERIFIED]
```

Known feedback network remains as documented in Rev D/C.

Rev E functional transfer at ~100 Hz:

```text
OPA-I pin 1:          ~0.63699 Vpp
OPA-OLD pin 7 / GP27: ~0.44241 Vpp
transfer magnitude:   ~0.6945
phase:                ~179.15 degrees
```

## G5.7 MAX4582-I TIA feedback network

```text
MAX4582-I pin 13 -> OPA-OLD pin 14 OUT  ~0.3 Ohm [VERIFIED]
MAX4582-I pin 3  -> OPA-OLD pin 14 OUT  ~0.3 Ohm [VERIFIED]

OPA-OLD pin 13 (-) -> 102.3 Ohm  -> MAX4582-I pin 12 [VERIFIED]
OPA-OLD pin 13 (-) -> 1.001 kOhm -> MAX4582-I pin 14 [VERIFIED]
OPA-OLD pin 13 (-) -> 10.12 kOhm -> MAX4582-I pin 15 [VERIFIED]
OPA-OLD pin 13 (-) -> 97.9 kOhm  -> MAX4582-I pin 11 [VERIFIED]
```

Firmware effective feedback-path values currently remain:

```text
100 Ohm range:  100.75 Ohm
1 kOhm range:   1024.05 Ohm
10 kOhm range:  10081.92 Ohm
100 kOhm range: 99217.90 Ohm
```

These are feedback-path calibration values, not a complete Rev E current-channel
transfer calibration.

## G5.8 OPA-OLD section D current TIA

```text
pin 12 (+) -> GND [VERIFIED]
pin 13 (-) -> measured 21.9 kOhm -> DUT-LOW [VERIFIED]
           -> selected MAX4582-I feedback resistor [VERIFIED]
pin 14 OUT -> MAX4582-I pins 13 + 3 [VERIFIED]
           -> measured 9.94 kOhm -> OPA-OLD pin 10 (+) [VERIFIED]
```

100 Hz verification on the 100 kOhm range:

```text
predicted gain from resistor ratio: ~4.470
measured gain:                      ~4.468
inversion:                          ~180 degrees
```

## G5.9 OPA-OLD section C TIA-output buffer

```text
pin 10 (+) -> measured 9.94 kOhm -> OPA-OLD pin 14 [VERIFIED]
pin 9 (-)  -> direct jumper -> pin 8 OUT [VERIFIED]
pin 8 OUT  -> direct jumper -> pin 9 (-) [VERIFIED]
           -> 10 kOhm -> OPA-I pin 12 (+) [VERIFIED]
```

Scope: pin 14 ~2.6139 Vpp, pin 8 ~2.6106 Vpp, phase delta ~0.143 degrees.

## G5.10 OPA-I section C DUT-LOW buffer

```text
pin 10 (+) -> measured 10.11 kOhm -> DUT-LOW [VERIFIED]
pin 9 (-)  -> direct jumper -> pin 8 OUT [VERIFIED]
pin 8 OUT  -> direct jumper -> pin 9 (-) [VERIFIED]
           -> 10 kOhm -> OPA-I pin 13 (-) [VERIFIED]
```

Scope confirms unity behavior.

## G5.11 OPA-I section D difference stage

```text
pin 12 (+) -> 10 kOhm -> GND [VERIFIED]
           -> 10 kOhm -> OPA-OLD pin 8 [VERIFIED]
pin 13 (-) -> 10 kOhm -> OPA-I pin 8 [VERIFIED]
           -> 10 kOhm -> pin 14 OUT [VERIFIED]
pin 14 OUT -> 10 kOhm -> pin 13 (-) [VERIFIED]
           -> direct -> OPA-I pin 5 (+) [VERIFIED]
```

Functional relation:

```text
V(pin14) = V(OPA-OLD pin8) - V(OPA-I pin8)
```

## G5.12 OPA-I section B / MAX4052-I current PGA

```text
OPA-I pin 5 (+) [VERIFIED]
  -> direct from OPA-I pin 14

OPA-I pin 6 (-) [VERIFIED]
  -> direct -> U206/MAX4052-I pin 13 COMA
  -> direct -> U206/MAX4052-I pin 3 COMB

OPA-I pin 7 OUT [VERIFIED]
  -> direct -> U206 pin 12 N00A
  -> direct -> U206 pin 1 N00B
  -> ~28.88 kOhm path -> OPA-OLD pin 2 (-)
```

Measured resistance from OPA-I pin 7 to U206 switched nodes:

```text
pin 2   24.60 kOhm
pin 4   28.81 kOhm
pin 5   28.91 kOhm
pin 11  28.81 kOhm
pin 14  28.91 kOhm
pin 15  24.52 kOhm
```

The U206 switch selects taps on the R228/R229/R230/R231 ladder shown in the
production schematic. COMA/COMB are the OPA-I pin-6 return; N00A/N00B are
directly tied to OPA-I pin 7.

At selected I-PGA 1x:

```text
OPA-I pin 5 ~3.1667 Vpp
OPA-I pin 7 ~3.1627 Vpp
gain          ~0.999x
```

**Status: TOPOLOGY VERIFIED; 1x STATE FUNCTIONALLY VERIFIED**

## G5.13 OPA-OLD section A current ADC conditioner / GP26

```text
OPA-I pin 7 -> measured 28.88 kOhm -> OPA-OLD pin 2 (-) [VERIFIED]
OPA-OLD pin 1 OUT -> measured 10.25 kOhm -> pin 2 (-) [VERIFIED]
OPA-OLD pin 3 (+) -> VREF (~1.34 V) [VERIFIED]
OPA-OLD pin 1 OUT -> direct (~0.3 Ohm) -> Pico GP26 / ADC0 [VERIFIED]
```

Physical resistor ratio:

```text
10.25 / 28.88 ~= 0.3549
```

This closely matches the nominal firmware conditioner factor of ~0.354, although
the Rev E simultaneous scope Vpp ratio was ~0.3225 and remains to be explained.

## G5.14 Current measurement signal flow

```text
DUT-LOW
  |
  +--21.9 kOhm--> OPA-OLD D TIA
  |                  |
  |                  +-- selected MAX4582-I Rf
  |                  |
  |                  v
  |             OPA-OLD pin 14
  |                  |
  |                9.94 kOhm
  |                  v
  |             OPA-OLD C unity buffer
  |                  |
  |             OPA-OLD pin 8
  |                  |
  |                  +---------------------+
  |                                        |
  +--10.11 kOhm--> OPA-I C unity buffer    |
                         |                  |
                    OPA-I pin 8             |
                         |                  |
                         +------> OPA-I D <--+
                                      |
                                 OPA-I pin 14
                                      |
                                    direct
                                      v
                                 OPA-I pin 5
                                      |
                               OPA-I B / PGA-I
                                      |
                                 OPA-I pin 7
                                      |
                                  28.88 kOhm
                                      v
                                 OPA-OLD A
                                      |
                                 OPA-OLD pin 1
                                      |
                                    direct
                                      v
                                 GP26 / ADC0
```

## G5.15 Voltage measurement signal flow

```text
H_CUR / DUT-HIGH -> OPA-V C unity buffer --+
                                              |
                                              +-> OPA-V A differential stage
                                              |      (~0.982x differential)
DUT-LOW          -> OPA-V B unity buffer ----+
                                                     |
                                                     v
                                                OPA-V pin 1
                                                     |
                                                OPA-I A / PGA-V
                                                     |
                                                OPA-I pin 1
                                                     |
                                             OPA-OLD B conditioner
                                                     |
                                                     v
                                                GP27 / ADC1
```

## G5.16 ADC endpoints

```text
I_MEAS_ADC [VERIFIED]
  -> OPA-OLD pin 1
  -> Pico GP26 / ADC0

V_MEAS_ADC [VERIFIED]
  -> OPA-OLD pin 7
  -> Pico GP27 / ADC1
```

## G5.17 Range and PGA controls

```text
RANGE_SEL_A/B
  -> MAX4582-V
  -> MAX4582-I

PGA_V_A/B
  -> PGA-V / MAX4052 voltage gain network

PGA_I_A/B
  -> U206 / MAX4052-I current gain network
```

MAX4582-V and MAX4582-I share the range-select state but perform different
functions: excitation/servo feedback versus current-TIA feedback.

## G5.18 Pico / Pico W GPIO and physical-pin allocation

The following map is authoritative for the normal Raspberry Pi Pico / Pico W
build after the Rev G pin-conflict cleanup. GPIO numbers and physical header
pins are both listed to avoid ambiguity during breadboard and PCB review.

```text
Physical  GPIO / signal   PicoLCR function
--------  --------------  -----------------------------------------------
1         GP0             Scope PWM output
2         GP1             Unused / available
3         GND             Ground
4         GP2             Scope DDS output
5         GP3             AD9833 FSYNC
6         GP4             FT6206 SDA
7         GP5             FT6206 SCL
8         GND             Ground
9         GP6             AD9833 SCLK / SPI0 SCK
10        GP7             AD9833 SDATA / SPI0 TX
11        GP8             LCR RANGE_SEL_A
12        GP9             LCR RANGE_SEL_B
13        GND             Ground
14        GP10            TFT SCLK / SPI1 SCK
15        GP11            TFT MOSI / SPI1 TX
16        GP12            TFT MISO / SPI1 RX
17        GP13            TFT CS
18        GND             Ground
19        GP14            TFT RESET
20        GP15            TFT DC
21        GP16            Scope CH0 AC/DC switch
22        GP17            Scope CH1 AC/DC switch
23        GND             Ground
24        GP18            LCR voltage-PGA select A
25        GP19            LCR voltage-PGA select B
26        GP20            LCR current-PGA select A
27        GP21            LCR current-PGA select B
28        GND             Ground
29        GP22            Scope frequency-counter input
30        RUN             Pico reset/run
31        GP26 / ADC0     Scope CH0 / LCR I_MEAS
32        GP27 / ADC1     Scope CH1 / LCR V_MEAS
33        AGND            Analog ground
34        GP28 / ADC2     Serial1 TX debug output
35        ADC_VREF        ADC reference
36        3V3 OUT         3.3 V output
37        3V3_EN          Regulator enable
38        GND             Ground
39        VSYS            System supply
40        VBUS            USB 5 V
```

Peripheral grouping:

```text
SPI0 / AD9833:
  GP3  -> FSYNC
  GP6  -> SCLK
  GP7  -> SDATA

SPI1 / ILI9341 TFT:
  GP10 -> SCLK
  GP11 -> MOSI
  GP12 -> MISO
  GP13 -> CS
  GP14 -> RESET
  GP15 -> DC

I2C / FT6206 capacitive touch:
  GP4  -> SDA
  GP5  -> SCL

LCR analog control:
  GP8  -> RANGE_SEL_A
  GP9  -> RANGE_SEL_B
  GP18 -> V-PGA A
  GP19 -> V-PGA B
  GP20 -> I-PGA A
  GP21 -> I-PGA B

Scope auxiliary:
  GP0  -> PWM
  GP2  -> DDS
  GP16 -> CH0 AC/DC switch
  GP17 -> CH1 AC/DC switch
  GP22 -> frequency-counter input

Shared ADC ownership:
  GP26 / ADC0 -> Scope CH0 / LCR I_MEAS
  GP27 / ADC1 -> Scope CH1 / LCR V_MEAS

Debug:
  GP28 -> Serial1 TX only
```

GP26 and GP27 are intentionally shared between Scope and LCR. ADC ownership is
transferred explicitly when instrument modes change. GP1 is the only exposed
GPIO currently considered completely unused in the normal Pico/Pico W build.

## G5.19 Known remaining documentation / analysis items

```text
TO VERIFY / COMPLETE:
  - OPA-V section D pins 12/13/14, if used on the breadboard.
  - Full VREF divider source/component map.
  - Exact installed low/mid MAX4582-V resistor values if not already measured.
  - Full gain characterization of PGA-I 5x/25x/101x states when needed.
  - Reconcile OPA-OLD A measured scope transfer (~0.3225) with its measured
    resistor ratio (~0.3549).
  - Derive the production-style Rev G DUT-to-GP26/GP27 transfer equation.
  - Replace or revise the legacy POC impedance equation only after that
    derivation is complete.
  - Final absolute magnitude/phase calibration after topology/math is frozen.
```

**This G5 section is the authoritative consolidated Rev G netlist and pin map.**

