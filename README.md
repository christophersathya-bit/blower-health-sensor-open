# Blower / pump health sensor (prototype)

[![License: GPL v3](https://img.shields.io/badge/License-GPL%20v3-blue.svg)](LICENSE) [![Docs: CC BY-SA 4.0](https://img.shields.io/badge/Docs-CC%20BY--SA%204.0-lightgrey.svg)](https://creativecommons.org/licenses/by-sa/4.0/) ![Status: prototype](https://img.shields.io/badge/status-prototype-orange)

**New to electronics? Start with the illustrated [guide](docs/GUIDE.md)** - how it works (flowchart), parts, wiring
diagram, commissioning and what the results mean.

**What you need:** the parts below, Arduino IDE (free) to load the firmware once, and a Modbus RTU master (IoT
gateway, PLC or SCADA) to read the results. **No other software is needed** - the sensor runs on its own.

A small sensor clipped onto a blower or pump bearing housing. It **learns the machine's normal vibration and
sound on site**, then reports a **health score (0-100), the likely cause and an ISO-style vibration zone** to the
plant's IoT gateway or PLC over **Modbus RTU / RS-485**, like any other instrument.

| Detects | How |
|---|---|
| Imbalance | 1x running-speed vibration (band 10-60 Hz) |
| Misalignment | 2x running speed (band 60-120 Hz), axial vibration |
| Looseness, bearing defects | harmonics / defect frequencies (band 120-250 Hz), impacts (kurtosis, crest factor), high-pitched sound |
| Cavitation (pumps) | sound pitch (spectral centroid), 2-8 kHz sound |
| Overheating | housing temperature (NTC) |
| Running hours, starts | vibration above the running threshold |

Faults that the vibration-severity zone alone misses (bearing damage, cavitation) are caught by the learnt
baseline: in simulation both stay in zone A but score 6-10 on the anomaly scale (normal: below 1).

## Parts (prototype, approximate prices in India - check before ordering)
| Part | Purpose | ~ ₹ |
|---|---|---|
| Seeed XIAO nRF52840 Sense | processor, 6-axis IMU, PDM microphone | 1,200-1,700 |
| RS-485 module, 3.3 V, automatic direction (MAX3485 / SP3485 type) | Modbus RTU to the plant bus | 100-250 |
| 24 V -> 5 V buck converter | power from the control panel's 24 V DC | 100-200 |
| NTC 10 kΩ B3950 probe + 10 kΩ resistor | housing temperature | 50-100 |
| IP65 enclosure, metal bracket, cable gland, terminal block | mounting | 300-600 |
| **Total** |  | **~1,750-2,850** |

## Wiring
```
24 V DC (panel) ── buck 5 V ──> XIAO 5V,  GND ── XIAO GND
XIAO D6 (TX) ──> RS-485 DI          RS-485 A / B ──> plant Modbus bus (twisted pair, 120 Ω at the ends)
XIAO D7 (RX) <── RS-485 RO          RS-485 VCC 3V3, GND
                                    (module with DE/RE pins: DE+RE to D2 and set DE_PIN 2 in the sketch)
3V3 ── 10 kΩ ── A0 ── NTC ── GND    (NTC glued to the bearing housing with thermal epoxy)
```
Mount the XIAO **rigidly** on the bearing housing (screwed bracket or epoxy, no foam): vibration through a soft
mount is lost. Keep the microphone hole facing the machine.

## Flash
1. Arduino IDE > Preferences > Additional boards manager URLs:
   `https://files.seeedstudio.com/arduino/package_seeeduino_boards_index.json`
2. Boards Manager: install **Seeed nRF52 mbed-enabled Boards**; select **Seeed XIAO BLE Sense - nRF52840**.
3. Library Manager: install **Seeed Arduino LSM6DS3**.
4. Open `blower_sensor/blower_sensor.ino` (keep the two `.h` files in the same folder), Upload.
5. Serial Monitor at 115200: a `#hello board=blower_sensor ...` line, then `vib,...`, `snd,...`, `env,...`,
   `health,...` lines every 5 s. On USB you can also type `learn start`, `learn stop`, `reset`, `clear`.

## Commissioning
1. Run the machine in known good condition.
2. Write **1** to holding register 2 (command: learn normal) - or type `learn start` on USB. The blue LED is on
   while it learns (default 120 measurements, 10 minutes at 5 s).
3. Green LED: running and normal. Red LED: alarm. Read the registers below from the gateway.

## Modbus RTU (default address 1, 9600 8N1)
Input registers (function 04, register 0 = 30001):

| Reg | Value | Scale |
|---|---|---|
| 0 | status bits | 0 running, 1 learning, 2 baseline ready, 3 warning, 4 alarm, 5 IMU fault, 6 mic fault, 7 temp fault |
| 1 | health | 0-100 (255 = not learnt yet) |
| 2 | anomaly score | ×0.01 (about 1 = normal) |
| 3 | reason | 5 imbalance (1x), 6 misalignment (2x), 7 looseness / bearing, 8 band 250-450 Hz, 3 crest, 4 impacts, 10 sound pitch, 11-13 sound bands, 14 temperature; 0 none |
| 4 | vibration (worst axis) | ×0.01 mm/s RMS, 10-450 Hz |
| 5-7 | vibration x, y, z | ×0.01 mm/s |
| 8 | acceleration RMS | mg |
| 9, 10 | crest factor, kurtosis | ×0.01 |
| 11, 12 | dominant frequency, its amplitude | ×0.1 Hz, ×0.01 mm/s |
| 13-16 | bands 10-60, 60-120, 120-250, 250-450 Hz | ×0.01 mm/s |
| 17 | sound level | ×0.1 dBFS (signed) |
| 18 | sound centroid | Hz |
| 19-21 | sound 50-500, 500-2000, 2000-8000 Hz | ×0.1 dBFS (signed) |
| 22 | temperature | ×0.1 °C (signed; -32768 = no sensor) |
| 23 | zone | 1-4 = A-D |
| 24-25 | run time | seconds (32-bit, high word first) |
| 26, 27 | starts, learnt windows | count |
| 28, 29 | firmware version, uptime | 100 = 1.00, minutes |

Holding registers (functions 03 / 06 / 16, register 0 = 40001): 0 address (1-247), 1 baud (0 9600, 1 19200,
2 38400), 2 command (1 learn, 2 stop learning, 3 reset run time, 4 forget baseline), 3 warning level (300 =
3.00), 4 alarm level (500), 5 running threshold (15 mg), 6-8 zone limits (140 / 280 / 450 = 1.4 / 2.8 / 4.5 mm/s,
ISO 10816-3 group 2 rigid - lower them for small machines), 9 temperature alarm (800 = 80.0 °C), 10 interval
(5 s), 11 learning windows (120).

## Status and limits of this prototype
* Checked in simulation: the signal processing matches its reference model on 75 simulated windows (normal and
  six faults), the Modbus code answers 11 test requests correctly (CRC checked against the Modbus specification
  example), and the whole sketch was compiled and run against simulated hardware.
* **Not yet tested on hardware**: sampling timing, mounting, the RS-485 link, the NTC reading.
* Vibration band 10-450 Hz (1 kHz sampling); ISO 10816-3 specifies 10-1000 Hz - a later version can read the
  IMU's FIFO at 3.3 kHz.
* Settings and the learnt baseline are kept in RAM: they are lost at power-off (learn again, or add flash storage).
* Zone limits default to ISO 10816-3 group 2 (15-300 kW) on a rigid base; small package-plant blowers are often
  below 15 kW - set limits suitable for the machine.

## Reading it from a gateway (example)
A ready gateway program for an ESP32 board (Wi-Fi, sends JSON to your own server) is included: see
[gateway/README.md](gateway/README.md). With a bought industrial gateway set the response timeout to **1500 ms or
more** - the sensor can be busy measuring for up to about 0.7 s before it answers.

Read 30 input registers from address 1: request `01 04 00 00 00 1E 70 02` (the last two bytes are the CRC). Useful first registers:
`30002` health, `30004` reason, `30005` vibration (÷100 = mm/s), `30024` zone, `30023` temperature (÷10 = °C).
Alert suggestion: status bit 4 (alarm) or health below 50 -> notify; show the reason code as text using the table
above.

## Files
* `blower_sensor/blower_sensor.ino` - the sketch (sampling, health logic, LEDs, Modbus and USB output)
* `blower_sensor/blowersense.h` - signal processing, learning, anomaly / health score, zones (plain C)
* `blower_sensor/modbus_rtu.h` - Modbus RTU slave: functions 03, 04, 06, 16 (plain C)
* `docs/GUIDE.md`, `docs/wiring.svg` - illustrated guide and wiring diagram
* `gateway/` - ESP32 Wi-Fi gateway: reads the sensors, sends JSON to a server, keeps readings during outages

## License
* **Firmware and code** (`blower_sensor/`, `gateway/`): **GNU GPL v3.0 or later** - see [LICENSE](LICENSE). You may use, study, change and share it; changed versions you distribute must stay open under the same licence.
* **Documentation and diagrams** (`README.md`, `docs/`, `gateway/README.md`): **[CC BY-SA 4.0](https://creativecommons.org/licenses/by-sa/4.0/)** - share and adapt with credit, under the same licence.

© 2026 Christopher Sathiya Satchi

If this is useful, a ⭐ helps others find it. Test results from real hardware are very welcome - please open an issue.
