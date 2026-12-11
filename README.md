# ESP32-Analog-remote

Automated rolling-shutter remote button pusher built with a **Seeed Studio XIAO ESP32-C6** (also compatible with **XIAO ESP32-S3**) and a **Tower Pro SG-50** micro servo.

The SG-50 uses a double-sided horn positioned over the remote's **UP (`^`)** and **DOWN (`v`)** buttons. On every boot, the ESP32 connects to Wi-Fi, syncs **Eastern European Time (EET/EEST with automatic Daylight Saving Time)** over NTP, and presses the UP/DOWN buttons at your configured daily hours.

<p align="center">
  <img src="images/assembled_remote.jpg" alt="Assembled XIAO ESP32-C6 and SG-50 rolling shutter remote trigger" width="480" />
</p>

## Features

- **Zero third-party libraries** — uses only the built-in ESP32 Arduino core (`WiFi`, `time`, hardware `LEDC` PWM), compatible with Arduino-ESP32 core **v2.x** and **v3.x**.
- **XIAO ESP32-C6 external antenna RF switch** — automatically enables `GPIO3` (`WIFI_ENABLE` LOW) and selects the external U.FL antenna on `GPIO14` (`WIFI_ANT_CONFIG` HIGH), configurable via `USE_EXTERNAL_ANTENNA` in [`shutter_remote/config.h`](shutter_remote/config.h).
- **Reboot-safe EET/EEST clock** — fetches time from `pool.ntp.org`, `time.google.com`, and `time.cloudflare.com` with POSIX timezone `EET-2EEST,M3.5.0/3,M10.5.0/4` (automatically handles winter UTC+2 / summer UTC+3 transitions).
- **Silent & gear-safe servo control** — detaches PWM and holds the signal line LOW between presses so the SG-50 never buzzes, jitters, or overheats.
- **Built-in Serial Calibration CLI** — plug into USB-C at `115200` baud to test `u` / `d` / `n` and dial in exact angles with `a <0-180>`.

---

## Wiring & Soldering Guide (SG-50 → XIAO ESP32-C6 / ESP32-S3)

| SG-50 Wire Color | Function | XIAO Pad | XIAO ESP32-C6 GPIO | XIAO ESP32-S3 GPIO |
| :--- | :--- | :--- | :--- | :--- |
| **Red** | Power (+5 V) | **`5V`** | USB VBUS (5 V) | USB VBUS (5 V) |
| **Brown** | Ground | **`GND`** | Ground | Ground |
| **Orange / Yellow** | PWM Signal | **`D0`** | `GPIO0` | `GPIO1` |

### Pinout Diagram (Top View, USB-C at the TOP)

```text
           [   USB-C   ]
      D0  [o]         [o]  5V   <-- SG-50 RED (+5V)
      D1  [o]         [o]  GND  <-- SG-50 BROWN (GND)
      D2  [o]         [o]  3V3
      D3  [o]         [o]  D10
      D4  [o]         [o]  D9
      D5  [o]         [o]  D8
      D6  [o]         [o]  D7
   (U.FL antenna)
```

> **Tip (sideways orientation, USB-C on the RIGHT, U.FL antenna at TOP-LEFT):**
> - **Top row, rightmost pad (next to USB-C):** `D0` → **Orange/Yellow** (Signal)
> - **Bottom row, rightmost pad (next to USB-C):** `5V` → **Red** (+5 V)
> - **Bottom row, 2nd pad from the right:** `GND` → **Brown** (GND)
>
> Always double-check the silkscreen labels (`5V`, `GND`, `D0`) printed on the underside of the XIAO PCB before soldering.

### Important Electrical Notes

- **Power via USB-C (5 V / ≥ 1 A wall adapter):** The `5V` pad outputs 5 V directly from USB-C VBUS. It has **no voltage** if running only on a LiPo battery.
- **3.3 V signal is safe:** The SG-50 runs on 4.8–6 V power and cleanly accepts the XIAO's 3.3 V PWM signal on `D0` without a level shifter.
- **External vs. internal antenna (XIAO ESP32-C6):** `USE_EXTERNAL_ANTENNA` in `config.h` is `true` by default for an attached U.FL antenna. Set it to `false` if you disconnect the external antenna and want to use the onboard ceramic antenna instead.
- **Optional stability tip:** If the board ever reboots when the servo starts moving, solder a **100 µF – 470 µF (≥ 6.3 V)** electrolytic capacitor across `5V` and `GND` (respecting `+` / `-` polarity).

---

## Setup & Flashing (Arduino IDE)

1. **Install the ESP32 board package** in Arduino IDE:
   - Open **File → Preferences**, add to *Additional Boards Manager URLs*:
     ```text
     https://espressif.github.io/arduino-esp32/package_esp32_index.json
     ```
   - Open **Tools → Board → Boards Manager**, search **`esp32`** (by Espressif Systems), and install it (v3.x required for XIAO ESP32-C6).
2. **Create your Wi-Fi credentials file:**
   - Copy [`shutter_remote/secrets.example.h`](shutter_remote/secrets.example.h) to `shutter_remote/secrets.h`.
   - Enter your **2.4 GHz** Wi-Fi SSID and password (`secrets.h` is gitignored).
3. **Edit your schedule & servo angles** in [`shutter_remote/config.h`](shutter_remote/config.h):
   - Default schedule: **07:30 → UP**, **21:30 → DOWN** (local EET/EEST time).
4. **Select board & upload:**
   - Open [`shutter_remote/shutter_remote.ino`](shutter_remote/shutter_remote.ino) in Arduino IDE.
   - **Tools → Board → esp32 → `XIAO_ESP32C6`** *(or `XIAO_ESP32S3` if using an S3)*
   - **Tools → USB CDC On Boot → `Enabled`** (so Serial Monitor output works over USB-C)
   - Select the board's COM / `/dev/cu.usbmodem*` port and click **Upload**.

*(PlatformIO users can copy `secrets.example.h` → `secrets.h` and run `pio run -e seeed_xiao_esp32c6 -t upload` from the repository root.)*

---

## How Autostart Works After Boot / Power Outage

You do **not** need to configure any autostart service or script. When you upload an Arduino sketch, the compiled firmware is written permanently into the XIAO ESP32-S3's internal flash memory.

Every time power is applied (or after a power outage / reset), the ESP32-S3 bootloader immediately executes `setup()` and `loop()`:
1. Moves the SG-50 to `SERVO_ANGLE_NEUTRAL` and detaches PWM.
2. Connects to your Wi-Fi (retrying automatically if your router is still booting).
3. Syncs the current Eastern European Time (EET/EEST) via NTP.
4. Resumes monitoring the daily schedule automatically.

---

## Calibrating the Servo Angles

1. Connect the XIAO ESP32-S3 to your computer over USB-C and open **Serial Monitor** at **115200 baud** (line ending: **Newline**).
2. Send commands to find the sweet spot where each wheel cleanly clicks its button without straining the servo:
   - `n` — move to `SERVO_ANGLE_NEUTRAL`
   - `a 85`, `a 75`, `a 65`, … — test exact angles (holds 1.5 s then detaches)
   - `u` — test full UP press cycle
   - `d` — test full DOWN press cycle
   - `t` — print current synced EET/EEST time and active schedule
3. Update `SERVO_ANGLE_NEUTRAL`, `SERVO_ANGLE_UP`, `SERVO_ANGLE_DOWN`, and `BUTTON_PRESS_MS` in [`shutter_remote/config.h`](shutter_remote/config.h) and re-upload.
   - *If UP and DOWN are inverted on your mount, simply swap `SERVO_ANGLE_UP` and `SERVO_ANGLE_DOWN`.*
