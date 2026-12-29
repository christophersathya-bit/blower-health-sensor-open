# Gateway: from the sensor to the server (ESP32, Wi-Fi)

The blower sensor only answers Modbus questions on its RS-485 cable. The **gateway** asks it every 10 seconds and
sends the answer to the web server over Wi-Fi as JSON. This folder is a cheap gateway you can build yourself for
testing and small sites. For a permanent installation an industrial "Modbus RTU to 4G gateway" can do the same job
(see the end of this page).

```
blower sensor(s) --RS-485 (A/B)--> ESP32 gateway --Wi-Fi--> your web server --> storage / alerts
```

## What it does
* Reads registers 30001-30030 of every sensor in `SENSORS` (several sensors can share one cable - give each a
  different address) every `POLL_S` seconds, with a second try if the answer is missing or damaged.
* Turns the numbers into readable JSON: health, zone A-D, cause in words, vibration in mm/s, temperature in °C,
  run hours, and an `alert` flag (alarm bit set or health below 50).
* Sends it with HTTP POST to `SERVER_URL` with the header `X-Api-Key`.
* **Network down?** Up to 60 readings are kept and sent when the connection is back; `age_s` tells the server how
  old each one is, so the times stay correct.
* **Commands from the server:** the server may answer a reading with lines such as `learn 1` (start learning
  normal on sensor 1). The same commands can be typed in the Arduino Serial Monitor (115200):
  `learn N`, `stoplearn N`, `reset N` (run time), `forget N` (baseline), `set N 4000x value`, `read`.
* On-board LED on = all readings delivered.

## Parts
| Part | Type |
|---|---|
| ESP32 board | any "ESP32 DevKit" (ESP32-WROOM-32) |
| RS-485 module | same as the sensor: 3.3 V, auto direction (MAX3485 / SP3485) |
| Power | 24 V -> 5 V buck converter (same type as the sensor) |

## Wiring
| ESP32 | RS-485 module | Purpose |
|---|---|---|
| GPIO17 (TX2) | DI | data out |
| GPIO16 (RX2) | RO | data in |
| 3V3 / GND | VCC / GND | power for the module |
| - | A / B | to the sensor's A / B (A to A, B to B) |

Buck converter 5 V -> ESP32 **5V** (or VIN) pin, GND -> GND. A module with DE and RE pins instead of auto direction:
join DE and RE, connect them to GPIO4 and set `PIN_DE = 4`.

## Load the program
1. Arduino IDE: Preferences > Additional boards manager URLs:
   `https://espressif.github.io/arduino-esp32/package_esp32_index.json`
2. Boards Manager: install **esp32 by Espressif Systems**; select **ESP32 Dev Module**. No other libraries needed.
3. Open `gateway/gateway.ino` and change the settings at the top: Wi-Fi name and password, `SERVER_URL`,
   `API_KEY`, `SITE`, the sensor addresses.
4. Upload, open the Serial Monitor (115200): one JSON line per sensor every 10 s, then a status line
   (`sent`, `waiting`, errors, Wi-Fi address).

## Your server
The gateway works with any web server that accepts an HTTP POST with a JSON body:
* Endpoint: `SERVER_URL` (for example `http://192.168.1.50:8080/api/reading`), header `X-Api-Key: <API_KEY>`.
* Answer with any **2xx** status to accept the reading; otherwise (or with no answer) the gateway keeps it and tries again later.
* Optional: the answer body may contain commands, one per line (`learn 1`, `stoplearn 1`, `reset 1`, `forget 1`, `set 1 4000x value`); the gateway passes them to the sensor.

A few lines of Python (Flask / FastAPI), Node-RED, or any IoT platform that accepts HTTP JSON is enough to start. Over the internet use **https** (paste the server's root certificate into `ROOT_CA`), a strong `API_KEY`, and a login on any page that shows the data.

## JSON sent for each reading
```json
{"age_s":0,"site":"plant-1","sensor":1,"gw_uptime_s":3600,"ok":true,"running":true,"learning":false,"learnt":true,
 "warning":false,"alarm":false,"alert":false,"health":87,"anomaly":1.23,"reason":7,
 "reason_text":"band 120-250 Hz (looseness / bearing defect)","zone":"B","vib_mm_s":2.45,"vib_xyz_mm_s":[1.00,2.45,0.80],
 "acc_rms_mg":512,"crest":4.12,"kurtosis":3.80,"peak_hz":49.8,"peak_mm_s":2.10,"bands_mm_s":[0.30,0.40,1.90,0.60],
 "sound_dbfs":-41.2,"sound_centroid_hz":2150,"sound_bands_dbfs":[-45.0,-52.0,-61.0],"temp_c":38.4,"run_hours":57.12,
 "starts":12,"learnt_windows":120,"fw":1.00,"sensor_uptime_min":999,"faults":{"imu":false,"mic":false,"temp":false}}
```
`health` is `null` until the sensor has learnt, `temp_c` is `null` without a temperature probe. A sensor that does
not answer gives `{"ok":false,"error":"no answer (check power, A/B wires, address, baud rate)", ...}`.

## Using a bought industrial gateway instead
Any Modbus RTU gateway works (USR IOT, Teltonika, Robustel, Milesight ...). Set it to: 9600 baud, 8N1, slave
address 1, **function 04, start 0 (30001), 30 registers**, every 10 s, **response timeout 1500 ms or more** (the
sensor can be busy measuring for up to about 0.7 s), and convert values with the scales in the main README.

## Tested so far (simulation)
* Request / answer code checked against the sensor's own Modbus code: 13 checks, including damaged answers,
  wrong address, refused requests, CRC against the Modbus specification example and an independent calculation.
* The complete gateway program ran on a PC against the **real sensor program** on a simulated RS-485 cable (sensor
  answering 0.3-0.8 s late, like the real one while measuring) and a test server: learning started by a
  server command, 48 of 48 readings received, imbalance / bearing / cavitation alerts and "blower stopped" shown,
  a 6 s Wi-Fi outage recovered with no reading lost and correct times, a missing second sensor reported as
  "no answer".
* **Not yet tested on a real ESP32**, Wi-Fi or RS-485 cable.

© 2026 Christopher Sathya Satchi. Code: GPL-3.0-or-later (see [LICENSE](../LICENSE)). This page: [CC BY-SA 4.0](https://creativecommons.org/licenses/by-sa/4.0/).
# Gateway: from the sensor to the server (ESP32, Wi-Fi)

The blower sensor only answers Modbus questions on its RS-485 cable. The **gateway** asks it every 10 seconds and
sends the answer to the web server over Wi-Fi as JSON. This folder is a cheap gateway you can build yourself for
testing and small sites. For a permanent installation an industrial "Modbus RTU to 4G gateway" can do the same job
(see the end of this page).

```
blower sensor(s) --RS-485 (A/B)--> ESP32 gateway --Wi-Fi--> your web server --> storage / alerts
```

## What it does
* Reads registers 30001-30030 of every sensor in `SENSORS` (several sensors can share one cable - give each a
  different address) every `POLL_S` seconds, with a second try if the answer is missing or damaged.
* Turns the numbers into readable JSON: health, zone A-D, cause in words, vibration in mm/s, temperature in °C,
  run hours, and an `alert` flag (alarm bit set or health below 50).
* Sends it with HTTP POST to `SERVER_URL` with the header `X-Api-Key`.
* **Network down?** Up to 60 readings are kept and sent when the connection is back; `age_s` tells the server how
  old each one is, so the times stay correct.
* **Commands from the server:** the server may answer a reading with lines such as `learn 1` (start learning
  normal on sensor 1). The same commands can be typed in the Arduino Serial Monitor (115200):
  `learn N`, `stoplearn N`, `reset N` (run time), `forget N` (baseline), `set N 4000x value`, `read`.
* On-board LED on = all readings delivered.

## Parts
| Part | Type |
|---|---|
| ESP32 board | any "ESP32 DevKit" (ESP32-WROOM-32) |
| RS-485 module | same as the sensor: 3.3 V, auto direction (MAX3485 / SP3485) |
| Power | 24 V -> 5 V buck converter (same type as the sensor) |

## Wiring
| ESP32 | RS-485 module | Purpose |
|---|---|---|
| GPIO17 (TX2) | DI | data out |
| GPIO16 (RX2) | RO | data in |
| 3V3 / GND | VCC / GND | power for the module |
| - | A / B | to the sensor's A / B (A to A, B to B) |

Buck converter 5 V -> ESP32 **5V** (or VIN) pin, GND -> GND. A module with DE and RE pins instead of auto direction:
join DE and RE, connect them to GPIO4 and set `PIN_DE = 4`.

## Load the program
1. Arduino IDE: Preferences > Additional boards manager URLs:
   `https://espressif.github.io/arduino-esp32/package_esp32_index.json`
2. Boards Manager: install **esp32 by Espressif Systems**; select **ESP32 Dev Module**. No other libraries needed.
3. Open `gateway/gateway.ino` and change the settings at the top: Wi-Fi name and password, `SERVER_URL`,
   `API_KEY`, `SITE`, the sensor addresses.
4. Upload, open the Serial Monitor (115200): one JSON line per sensor every 10 s, then a status line
   (`sent`, `waiting`, errors, Wi-Fi address).

## Your server
The gateway works with any web server that accepts an HTTP POST with a JSON body:
* Endpoint: `SERVER_URL` (for example `http://192.168.1.50:8080/api/reading`), header `X-Api-Key: <API_KEY>`.
* Answer with any **2xx** status to accept the reading; otherwise (or with no answer) the gateway keeps it and tries again later.
* Optional: the answer body may contain commands, one per line (`learn 1`, `stoplearn 1`, `reset 1`, `forget 1`, `set 1 4000x value`); the gateway passes them to the sensor.

A few lines of Python (Flask / FastAPI), Node-RED, or any IoT platform that accepts HTTP JSON is enough to start. Over the internet use **https** (paste the server's root certificate into `ROOT_CA`), a strong `API_KEY`, and a login on any page that shows the data.

## JSON sent for each reading
```json
{"age_s":0,"site":"plant-1","sensor":1,"gw_uptime_s":3600,"ok":true,"running":true,"learning":false,"learnt":true,
 "warning":false,"alarm":false,"alert":false,"health":87,"anomaly":1.23,"reason":7,
 "reason_text":"band 120-250 Hz (looseness / bearing defect)","zone":"B","vib_mm_s":2.45,"vib_xyz_mm_s":[1.00,2.45,0.80],
 "acc_rms_mg":512,"crest":4.12,"kurtosis":3.80,"peak_hz":49.8,"peak_mm_s":2.10,"bands_mm_s":[0.30,0.40,1.90,0.60],
 "sound_dbfs":-41.2,"sound_centroid_hz":2150,"sound_bands_dbfs":[-45.0,-52.0,-61.0],"temp_c":38.4,"run_hours":57.12,
 "starts":12,"learnt_windows":120,"fw":1.00,"sensor_uptime_min":999,"faults":{"imu":false,"mic":false,"temp":false}}
```
`health` is `null` until the sensor has learnt, `temp_c` is `null` without a temperature probe. A sensor that does
not answer gives `{"ok":false,"error":"no answer (check power, A/B wires, address, baud rate)", ...}`.

## Using a bought industrial gateway instead
Any Modbus RTU gateway works (USR IOT, Teltonika, Robustel, Milesight ...). Set it to: 9600 baud, 8N1, slave
address 1, **function 04, start 0 (30001), 30 registers**, every 10 s, **response timeout 1500 ms or more** (the
sensor can be busy measuring for up to about 0.7 s), and convert values with the scales in the main README.

## Tested so far (simulation)
* Request / answer code checked against the sensor's own Modbus code: 13 checks, including damaged answers,
  wrong address, refused requests, CRC against the Modbus specification example and an independent calculation.
* The complete gateway program ran on a PC against the **real sensor program** on a simulated RS-485 cable (sensor
  answering 0.3-0.8 s late, like the real one while measuring) and a test server: learning started by a
  server command, 48 of 48 readings received, imbalance / bearing / cavitation alerts and "blower stopped" shown,
  a 6 s Wi-Fi outage recovered with no reading lost and correct times, a missing second sensor reported as
  "no answer".
* **Not yet tested on a real ESP32**, Wi-Fi or RS-485 cable.

© 2026 Christopher Sathya Satchi. Code: GPL-3.0-or-later (see [LICENSE](../LICENSE)). This page: [CC BY-SA 4.0](https://creativecommons.org/licenses/by-sa/4.0/).
# Gateway: from the sensor to the server (ESP32, Wi-Fi)

The blower sensor only answers Modbus questions on its RS-485 cable. The **gateway** asks it every 10 seconds and
sends the answer to the web server over Wi-Fi as JSON. This folder is a cheap gateway you can build yourself for
testing and small sites. For a permanent installation an industrial "Modbus RTU to 4G gateway" can do the same job
(see the end of this page).

```
blower sensor(s) --RS-485 (A/B)--> ESP32 gateway --Wi-Fi--> your web server --> storage / alerts
```

## What it does
* Reads registers 30001-30030 of every sensor in `SENSORS` (several sensors can share one cable - give each a
  different address) every `POLL_S` seconds, with a second try if the answer is missing or damaged.
* Turns the numbers into readable JSON: health, zone A-D, cause in words, vibration in mm/s, temperature in °C,
  run hours, and an `alert` flag (alarm bit set or health below 50).
* Sends it with HTTP POST to `SERVER_URL` with the header `X-Api-Key`.
* **Network down?** Up to 60 readings are kept and sent when the connection is back; `age_s` tells the server how
  old each one is, so the times stay correct.
* **Commands from the server:** the server may answer a reading with lines such as `learn 1` (start learning
  normal on sensor 1). The same commands can be typed in the Arduino Serial Monitor (115200):
  `learn N`, `stoplearn N`, `reset N` (run time), `forget N` (baseline), `set N 4000x value`, `read`.
* On-board LED on = all readings delivered.

## Parts
| Part | Type |
|---|---|
| ESP32 board | any "ESP32 DevKit" (ESP32-WROOM-32) |
| RS-485 module | same as the sensor: 3.3 V, auto direction (MAX3485 / SP3485) |
| Power | 24 V -> 5 V buck converter (same type as the sensor) |

## Wiring
| ESP32 | RS-485 module | Purpose |
|---|---|---|
| GPIO17 (TX2) | DI | data out |
| GPIO16 (RX2) | RO | data in |
| 3V3 / GND | VCC / GND | power for the module |
| - | A / B | to the sensor's A / B (A to A, B to B) |

Buck converter 5 V -> ESP32 **5V** (or VIN) pin, GND -> GND. A module with DE and RE pins instead of auto direction:
join DE and RE, connect them to GPIO4 and set `PIN_DE = 4`.

## Load the program
1. Arduino IDE: Preferences > Additional boards manager URLs:
   `https://espressif.github.io/arduino-esp32/package_esp32_index.json`
2. Boards Manager: install **esp32 by Espressif Systems**; select **ESP32 Dev Module**. No other libraries needed.
3. Open `gateway/gateway.ino` and change the settings at the top: Wi-Fi name and password, `SERVER_URL`,
   `API_KEY`, `SITE`, the sensor addresses.
4. Upload, open the Serial Monitor (115200): one JSON line per sensor every 10 s, then a status line
   (`sent`, `waiting`, errors, Wi-Fi address).

## Your server
The gateway works with any web server that accepts an HTTP POST with a JSON body:
* Endpoint: `SERVER_URL` (for example `http://192.168.1.50:8080/api/reading`), header `X-Api-Key: <API_KEY>`.
* Answer with any **2xx** status to accept the reading; otherwise (or with no answer) the gateway keeps it and tries again later.
* Optional: the answer body may contain commands, one per line (`learn 1`, `stoplearn 1`, `reset 1`, `forget 1`, `set 1 4000x value`); the gateway passes them to the sensor.

A few lines of Python (Flask / FastAPI), Node-RED, or any IoT platform that accepts HTTP JSON is enough to start. Over the internet use **https** (paste the server's root certificate into `ROOT_CA`), a strong `API_KEY`, and a login on any page that shows the data.

## JSON sent for each reading
```json
{"age_s":0,"site":"plant-1","sensor":1,"gw_uptime_s":3600,"ok":true,"running":true,"learning":false,"learnt":true,
 "warning":false,"alarm":false,"alert":false,"health":87,"anomaly":1.23,"reason":7,
 "reason_text":"band 120-250 Hz (looseness / bearing defect)","zone":"B","vib_mm_s":2.45,"vib_xyz_mm_s":[1.00,2.45,0.80],
 "acc_rms_mg":512,"crest":4.12,"kurtosis":3.80,"peak_hz":49.8,"peak_mm_s":2.10,"bands_mm_s":[0.30,0.40,1.90,0.60],
 "sound_dbfs":-41.2,"sound_centroid_hz":2150,"sound_bands_dbfs":[-45.0,-52.0,-61.0],"temp_c":38.4,"run_hours":57.12,
 "starts":12,"learnt_windows":120,"fw":1.00,"sensor_uptime_min":999,"faults":{"imu":false,"mic":false,"temp":false}}
```
`health` is `null` until the sensor has learnt, `temp_c` is `null` without a temperature probe. A sensor that does
not answer gives `{"ok":false,"error":"no answer (check power, A/B wires, address, baud rate)", ...}`.

## Using a bought industrial gateway instead
Any Modbus RTU gateway works (USR IOT, Teltonika, Robustel, Milesight ...). Set it to: 9600 baud, 8N1, slave
address 1, **function 04, start 0 (30001), 30 registers**, every 10 s, **response timeout 1500 ms or more** (the
sensor can be busy measuring for up to about 0.7 s), and convert values with the scales in the main README.

## Tested so far (simulation)
* Request / answer code checked against the sensor's own Modbus code: 13 checks, including damaged answers,
  wrong address, refused requests, CRC against the Modbus specification example and an independent calculation.
* The complete gateway program ran on a PC against the **real sensor program** on a simulated RS-485 cable (sensor
  answering 0.3-0.8 s late, like the real one while measuring) and a test server: learning started by a
  server command, 48 of 48 readings received, imbalance / bearing / cavitation alerts and "blower stopped" shown,
  a 6 s Wi-Fi outage recovered with no reading lost and correct times, a missing second sensor reported as
  "no answer".
* **Not yet tested on a real ESP32**, Wi-Fi or RS-485 cable.

© 2026 Christopher Sathya Satchi. Code: GPL-3.0-or-later (see [LICENSE](../LICENSE)). This page: [CC BY-SA 4.0](https://creativecommons.org/licenses/by-sa/4.0/).
