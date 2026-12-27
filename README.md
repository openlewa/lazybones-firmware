# Lazybones Firmware — M5StickC Plus2 Edition

A STEM-learning and gaming firmware for the **M5StickC Plus2** (ESP32, 135×240 display, 3 buttons, PDM microphone, buzzer, IMU, battery).

Based on the Bruce ESP32 firmware; **all offensive-security features are removed from this build**.  
License: **GNU AGPL v3** (see [LICENSE](LICENSE)).

---

## Features

| Feature | Description |
|---------|-------------|
| **TamaFi** | Virtual pet with real passive BLE + WiFi scans. Pet mood and evolution react to the radio environment around you. No connections made — purely observational. |
| **HA Voice** | Home Assistant voice assistant over the WebSocket API. Push-to-talk with the PDM microphone; recognised speech and HA reply shown on the display. |
| **Calculator** | Scientific calculator (expressions, trig, logs, constants, variables) + y=f(x) function grapher with zoom/pan. |
| **WiFi connect** | Connect to WiFi networks (required for HA Voice). No attack features. |
| **Files** | Browse and manage files on the internal filesystem. |
| **Clock** | Date/time display and NTP sync. |
| **Config** | Display brightness, theme, timezone, and other device settings. |
| **Others** | Microphone spectrum / WAV recorder, QR code generator. |

---

## Hardware

Designed for the **M5StickC Plus2** (`m5stack-cplus2` PlatformIO environment):

| Peripheral | Note |
|------------|------|
| Display | ST7789 135×240, SPI |
| Buttons | UP (GPIO35), DOWN (GPIO39), SEL/M5 (GPIO37) |
| PDM microphone | CLK=GPIO0, DATA=GPIO34 |
| Buzzer | GPIO2 |
| IMU | MPU6886, I2C (SDA=GPIO21, SCL=GPIO22) |
| Battery gauge | Analog at GPIO38 |

---

## Building and Flashing

### Prerequisites

```bash
# Install PlatformIO Core
pip install platformio

# Clone the repository
git clone https://github.com/openlewa/lazybones-firmware.git
cd lazybones-firmware

# Initialise submodules
git submodule update --init --recursive
```

### Build

```bash
# Build for M5StickC Plus2 (the default environment)
pio run -e m5stack-cplus2

# Build and flash
pio run -e m5stack-cplus2 --target upload

# Monitor serial output
pio device monitor -b 115200
```

### Flash a pre-built binary

```bash
esptool.py --port /dev/ttyUSB0 --baud 1500000 \
  write_flash --flash_size 8MB \
  0x0 .pio/build/m5stack-cplus2/firmware.bin
```

---

## Home Assistant Voice Setup

### 1. Create a Long-Lived Access Token in Home Assistant

1. Open Home Assistant → **Profile** (bottom left).
2. Scroll to **Long-Lived Access Tokens** → **Create Token**.
3. Give it a name (e.g. `lazybones`) and copy the token.

### 2. Configure the Device

**Option A — On-device config menu (recommended):**

1. Connect the M5StickC Plus2 to WiFi via the **WiFi** menu.
2. Open **HA Voice** from the main menu.
3. On the first run (or by pressing **UP** from the HA Voice screen), the config menu opens:
   - **Edit URL** — enter your HA WebSocket URL, e.g. `ws://192.168.1.100:8123/api/websocket`  
     (use `wss://` for HTTPS instances).
   - **Edit Token** — paste your long-lived access token.
   - **Save & Back**.

**Option B — Upload a config file:**

Create `/ha_voice.json` on the device's LittleFS filesystem:

```json
{
  "url": "ws://192.168.1.100:8123/api/websocket",
  "token": "eyJhbGciOiJIUzI1NiIsInR5cCI6IkpXVCJ9..."
}
```

Upload via the Bruce web UI (WiFi → Config → Web UI → Files).

### 3. Using the Voice Assistant

1. Connect to WiFi.
2. Open **HA Voice** from the main menu.
3. Press **SEL** to start recording. Speak your command.
4. Press **SEL** again to stop (or wait for the 8-second timeout).
5. The recognised speech and Home Assistant's reply appear on the display.

The assistant uses your default HA Assist pipeline. Configure pipeline voices, wake word, and language in **Home Assistant → Settings → Voice Assistants**.

---

## TamaFi

TamaFi is a virtual pet that reacts to the WiFi and Bluetooth environment around you.

### Gameplay

| Action | Button |
|--------|--------|
| Open menu | SEL |
| Navigate menu | UP / DOWN |
| Select action | SEL (in menu) |
| Stroke pet (quick comfort) | UP (outside menu) |
| Close menu / exit | ESC (UP+DOWN together) |

**Care actions:** Feed, Play (mini-game), Sleep, Medicine.

**Radio scans:** The pet automatically runs a passive BLE scan every 60 s and a passive WiFi scan every 90 s. BLE devices nearby boost happiness; WiFi congestion determines the pet's zone (Quiet/City/Crowded) which affects mood and rare item drops.

**Persistence:** Pet state is saved every 30 s to `/tamafi_save.json` on LittleFS. The pet ages in real time — a new pet hatches in 1 minute and reaches adulthood in 30 minutes.

---

## Calculator

| Operation | Button |
|-----------|--------|
| Move cursor | UP / DOWN |
| Press key | SEL |
| Clear expression | Navigate to CLR, press SEL |
| Backspace | Navigate to DEL, press SEL |
| Evaluate | Navigate to `=`, press SEL |
| Graphing mode | Navigate to GRF, press SEL |
| Toggle DEG/RAD | Navigate to RAD/DEG, press SEL |
| Exit | ESC (UP+DOWN) |

**Supported:** `+` `-` `*` `/` `^`, parentheses, implicit multiplication (`2pi`, `3sin(x)`), `sin` `cos` `tan` `asin` `acos` `atan`, `sqrt` `cbrt`, `log` `ln` `log2` `log10`, `exp`, `abs` `floor` `ceil` `round`, `pow(a,b)`, constants `pi` `e` `tau` `phi`, variable `x`, `ans`.

**Graph controls:**

| Button | Action |
|--------|--------|
| UP | Zoom in |
| DOWN | Zoom out |
| SEL | Pan right |
| PREV (UP in menu) | Pan left |
| ESC | Exit graph |

---

## Running the Expression Parser Tests (Host)

The expression parser is pure C++ with no Arduino dependencies and can be tested on any machine:

```bash
cd tests
make test
# Expected: 70 passed, 0 failed
```

---

## Security Notes

- **TamaFi radio scans are entirely passive.** No BLE connections are made; only advertisement counts are used. WiFi scans use the standard `WiFi.scanNetworks()` API without associating to any network. Device identifiers (BSSIDs, MAC addresses) are counted but never stored or transmitted.
- **HA Voice sends audio only to the configured Home Assistant instance** and to no other endpoint.
- The build flag `-DLAZYBONES_DEVICE=1` removes all offensive-security menu items (deauther, evil portal, karma attack, netcut, sniffer, RF attacks, RFID cloning, bad USB, etc.) from the m5stack-cplus2 firmware.

---

## Contributing

This firmware is a fork of [Bruce ESP32 firmware](https://github.com/pr3y/Bruce) (AGPL-3.0).  
Feature branches should use the prefix `cursor/` and suffix `-acac`.

## License

GNU AGPL v3 — see [LICENSE](LICENSE).
