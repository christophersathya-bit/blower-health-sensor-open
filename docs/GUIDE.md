# Guide: how the blower / pump health sensor works and how to build it

This guide is for someone **new to electronics**. It explains what the sensor does, which parts to buy, how
to connect them and how to read the results. Technical details (all Modbus registers): [README](../README.md).

## 1. How it works

```mermaid
flowchart LR
    subgraph S["On the blower: the sensor"]
        direction TB
        A["1. Sense<br/>vibration, sound, temperature"] --> B["2. Measure every 5 s<br/>levels and frequencies"]
        B --> C["3. Compare with normal<br/>learnt on site in 10 min"]
        C --> D["4. Result<br/>health, cause, zone A-D"]
    end
    subgraph P["Plant system"]
        direction TB
        E["5. RS-485 cable<br/>gateway reads registers"] --> F["6. IoT module + server<br/>stores every reading"]
        F --> G["7. Analysis<br/>trends and alerts"]
        G --> H["8. Warning<br/>operator's phone"]
    end
    D -- "Modbus RTU" --> E
```

**In plain words:** the sensor sits on the blower and constantly *feels* (vibration) and *listens* (sound) to
it. During the first 10 minutes it learns what **normal** feels and sounds like for *that* blower. After
that, every 5 seconds it compares the blower with its normal state and writes three things into its Modbus
registers:

* a **health score** from 0 to 100,
* the **likely cause** if something changed (imbalance, misalignment, looseness / bearing, cavitation, heat),
* a **vibration zone** A-D (A = new machine, D = damage risk).

The plant's IoT module reads these registers over the RS-485 cable, exactly like it reads a pH or flow meter.

## 2. Parts to buy

| Part | Exact type | What it does |
|---|---|---|
| **Main board** | Seeed **XIAO nRF52840 Sense** - it must be the *Sense* version | The "brain": vibration sensor (IMU) and microphone are built in; it runs the program |
| **RS-485 module** | "TTL to RS-485 module, **3.3 V, auto direction**" (MAX3485 or SP3485 chip) | Converts the board's signal to the Modbus RS-485 signal of the plant |
| **Power converter** | **Buck converter 24 V -> 5 V**, at least 500 mA (small DC-DC module) | Turns the panel's 24 V into the 5 V the board needs |
| **Temperature probe** | **NTC 10 kΩ, B = 3950** probe + one **10 kΩ resistor** | Measures how hot the bearing housing gets |
| **Box and mounting** | IP65 plastic box, small metal bracket, cable gland, terminal block | Protects the electronics, holds the board **firmly** on the blower |

Approximate cost per sensor: **₹1,750-2,850** (check current prices before ordering).

## 3. Wiring

![Wiring of the blower health sensor](wiring.svg)

| From | To | Purpose |
|---|---|---|
| Panel **24 V +** and **GND** | Buck converter **IN+ / IN-** | Power in |
| Buck converter **OUT+ (5 V)** and **OUT-** | XIAO **5V** and **GND** | Power to the board |
| XIAO **D6 (TX)** | RS-485 **DI** | Data out |
| XIAO **D7 (RX)** | RS-485 **RO** | Data in |
| XIAO **3V3** and **GND** | RS-485 **VCC** and **GND** | Power to the RS-485 module |
| RS-485 **A** and **B** | IoT module Modbus **A** and **B** | The Modbus cable (twisted pair) |
| XIAO **3V3** -> 10 kΩ resistor -> XIAO **A0** -> NTC -> **GND** | Temperature probe | Temperature reading |

### Three important tips
1. **Only 24 V DC goes into the buck converter.** Never connect 230 V mains to any of these parts.
2. **Mount the board rigidly** on the bearing housing (screwed or glued bracket, no foam) - otherwise the
   vibration does not reach the sensor. Glue the NTC to the housing with thermal epoxy.
3. **If A and B are swapped**, Modbus simply does not answer - nothing is damaged. Swap the two wires.

## 4. Load the program (once)
1. Install **Arduino IDE** (free). Preferences > Additional boards manager URLs:
   `https://files.seeedstudio.com/arduino/package_seeeduino_boards_index.json`
2. Boards Manager: install **Seeed nRF52 mbed-enabled Boards**; select **Seeed XIAO BLE Sense - nRF52840**.
3. Library Manager: install **Seeed Arduino LSM6DS3**.
4. Open `blower_sensor/blower_sensor.ino`, connect the XIAO with USB-C, press **Upload**.
5. Tools > Serial Monitor (115200): lines starting with `vib,`, `snd,`, `env,`, `health,` appear every 5 s.

## 5. Commissioning at the plant
1. Install and wire as above; the blower must run **in known good condition**.
2. Start learning: the IoT module writes **1** to holding register **40003** (or type `learn start` in the
   Serial Monitor). The **blue LED** is on while it learns (about 10 minutes).
3. Afterwards: **green LED** = running and normal, **red LED** = alarm, all off = blower stopped.
4. Relearn after maintenance that changes the machine (new bearing, belt, motor): write 1 again.

## 6. What the results mean

| Register | Meaning | What the operator does |
|---|---|---|
| 30002 health | 100 = like when learnt; below 70 = changed; below 40 = act | Plan a check / act now |
| 30004 reason 5 | More vibration at running speed: **imbalance** (dirt on impeller, worn part) | Clean / balance |
| 30004 reason 6 | Twice running speed: **misalignment** (coupling, belt, motor base) | Check alignment and mounting |
| 30004 reason 7 | Harmonics, defect frequencies: **looseness or bearing wear** | Tighten bolts, check bearings |
| 30004 reason 10 / 13 | High-pitched sound: **bearing wear (blowers) or cavitation (pumps)** | Check bearings, suction side |
| 30004 reason 14 | **Temperature** higher than normal | Check lubrication, load, cooling |
| 30024 zone | A / B fine, C plan repair, D damage risk | Follow the zone |

## 7. Getting the readings to the server
Two ways - pick one:

* **Build a gateway (cheap, for testing):** ESP32 board + another RS-485 module + buck converter. It reads the
  sensors every 10 s and sends the readings over Wi-Fi. Program and wiring:
  [gateway/README.md](../gateway/README.md).
* **Buy an industrial gateway (for the plant):** "Modbus RTU to 4G gateway". Set it to read function 04, start 0,
  30 registers, 9600 baud, every 10 s, **response timeout 1500 ms or more**.

If the plant already has a gateway for the pH, DO and flow meters, the blower sensor just joins the same
RS-485 cable (give every device its own address).

## 8. Troubleshooting
| Problem | Check |
|---|---|
| Modbus does not answer | A/B swapped? Same baud rate (9600 8N1) and address (1)? 120 Ω terminator at the bus ends |
| Health stays 255 | Not learnt yet: send learn (40003 = 1) with the blower running |
| Always "stopped" | Board not rigidly mounted, or running threshold too high (40006, default 15 mg) |
| Temperature -3276.8 °C | NTC or 10 kΩ resistor not connected to A0 |
| Many false alarms | Learn again during a longer period of normal running (40012), or raise the warning level (40004) |

*Prototype: tested in simulation, not yet on real hardware. Report results so the thresholds can be tuned.*

---
This guide and the wiring diagram are licensed under [CC BY-SA 4.0](https://creativecommons.org/licenses/by-sa/4.0/). Firmware: GPL-3.0-or-later (see [LICENSE](../LICENSE)).
