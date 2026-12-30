# Grok Build notifier — LilyGO T-Display-S3

Desk firmware for a **LilyGO T-Display-S3 v1.2** (ESP32-S3R8, 16 MB flash, 8 MB OPI PSRAM, 1.9" ST7789 170×320 on the 8-bit i80 bus). The panel runs in **landscape 320×170** and shows live Grok Build cloud-agent state from the Cloud Agents API v1.

The board has no microphone or speaker. This project replaces whatever was previously flashed (for example NerdMiner V2).

## Hardware

| Function | GPIO |
| --- | --- |
| LCD power enable (drive HIGH) | 15 |
| Backlight | 38 |
| LCD RST / CS / DC / WR / RD | 5 / 6 / 7 / 8 / 9 |
| LCD D0–D7 | 39, 40, 41, 42, 45, 46, 47, 48 |
| Button A (BOOT) | 0 |
| Button B | 14 |

Pin map and panel offsets (`offset_x = 35`, colour inversion on) follow LilyGO’s T-Display-S3 documentation and the common LovyanGFX setup for this board.

## What it shows

- **Idle** — clock (Europe/Rome), date, “no active agents”
- **CREATING / RUNNING / WAITING_FOR_BACKGROUND_WORK / FINISHED / ERROR / CANCELLED / EXPIRED** — animated face plus agent name, repo, elapsed time
- **Overview** — up to four agents at a glance, with A/B hints
- Clear status screens for **no Wi-Fi**, **invalid key (401/403)**, and **API unreachable**
- First-boot **captive portal** for Wi-Fi, API key, and optional custom API base URL

The UI follows the approved 320×170 contact sheet: dark background, Space Grotesk-derived smooth fonts, round avatar on the left, details on the right.

## Controls

| Input | Action |
| --- | --- |
| **A** (GPIO0) short | Next agent; after the last agent, open overview. In overview, move the selection. |
| **B** (GPIO14) short | On a detail screen, open overview. In overview, open the selected agent. |
| **B** long (~0.8 s) | Dim or wake the backlight |
| **A+B** held 5 s at boot, or ~1.2 s while running | Clear saved API key / portal settings and restart into setup |

Auto-focus: a run that just **finished** or **errored** is shown for about 25 seconds, then the display returns to the newest active agent, or to idle.

## Create an API key

1. Open the Grok Build dashboard → **API Keys**.
2. Create a **user API key** (or a service-account key) with permission to read Cloud Agents.
3. Copy the secret immediately. It is shown once.
4. The firmware sends `Authorization: Bearer <key>`. The API also accepts Basic auth with the key as the username.

Docs: [Cloud Agents API endpoints](https://docs.grok.com/build/agents-window/cloud-agent/api/endpoints) and the [API overview](https://docs.grok.com/build/agents-window/api). Default base URL: `https://api.cursor.com`.

The firmware polls about every 12 seconds, backs off on HTTP 429 using `Retry-After`, and only fetches run records for recently active agents.

## First-time setup

On first boot, or after a config reset, the display starts a Wi-Fi access point named `GrokBuild-XXXX`.

1. Join that AP from a phone or laptop.
2. Open `http://192.168.4.1` if the captive page does not appear.
3. Enter your Wi-Fi SSID and password.
4. Paste the API key.
5. Leave the API base URL as `https://api.cursor.com`, or point it at the mock server below.
6. Save. The board joins Wi-Fi, syncs NTP, and starts polling.

Credentials and the API key are stored in NVS (`Preferences`). They are never compiled into the firmware and the key is not printed on serial.

TLS uses the ESP-IDF certificate bundle (`WiFiClientSecure::setCACertBundle`). HTTP is allowed only when the configured base URL starts with `http://` (for the local mock).

## Build

```bash
python3 -m pip install platformio
cd <this-repo>
pio run
```

The default environment is `lilygo-t-display-s3` (16 MB flash, OPI PSRAM, USB CDC on boot).

Host tests for the state-mapping logic:

```bash
./tools/run_host_tests.sh
```

Regenerate fonts (optional):

```bash
python3 tools/gen_fonts.py --ttf tools/fonts/SpaceGrotesk-Variable.ttf --out src/fonts
```

Space Grotesk is licensed under the SIL Open Font License; see `tools/fonts/OFL.txt`.

## Flash on Linux

Install esptool (`python3 -m pip install esptool`) and make sure your user can open the serial port:

```bash
sudo usermod -aG dialout,uucp "$USER"
```

Log out and back in after changing groups. `dialout` is the usual Debian/Ubuntu group; some distributions use `uucp`.

### Download mode

1. Hold **BOOT** (button A / GPIO0).
2. Tap **RST**.
3. Release **BOOT**.

The board enumerates as a USB serial device, typically `/dev/ttyACM0`.

### Single merged image (recommended)

`release/firmware-merged.bin` is written for `0x0`:

```bash
esptool.py --chip esp32s3 --port /dev/ttyACM0 --baud 921600 \
  write_flash 0x0 release/firmware-merged.bin
```

Newer esptool builds use hyphens (`esptool write-flash`). Either form is fine as long as the image is written at `0x0`.

### Separate images

```bash
esptool.py --chip esp32s3 --port /dev/ttyACM0 --baud 921600 write_flash \
  0x0 release/bootloader.bin \
  0x8000 release/partitions.bin \
  0xe000 release/boot_app0.bin \
  0x10000 release/firmware.bin
```

Or from PlatformIO with the board already in download mode:

```bash
pio run -t upload
pio device monitor
```

## Mock API (no real agents)

```bash
python3 tools/mock_api.py --host 0.0.0.0 --port 8787
```

In the captive portal, set **API base URL** to `http://<your-pc-lan-ip>:8787`. Any non-empty key works; the key `bad` returns 401 so you can check the invalid-key screen.

The mock implements `GET /v1/me`, `GET /v1/agents`, `GET /v1/agents/{id}`, and `GET /v1/agents/{id}/runs/{runId}` with the field names from the public v1 docs (`items`, `latestRunId`, run `status`, `durationMs`, `repos[].url`, `git.branches[].repoUrl`).

## Project layout

```
platformio.ini          PlatformIO env for T-Display-S3
src/                    Firmware (display, UI, poller, portal)
lib/notifier_core/      Portable state mapping
src/fonts/              Rasterized Space Grotesk VLW fonts
tools/mock_api.py       Host mock of the Cloud Agents API
tools/pio_merge.py      Post-build merged image
release/                Flashable binaries after `pio run`
test/                   Host unit tests
```

## Unverified on hardware

This tree is built in CI/cloud without the physical T-Display-S3 attached. Display rotation, colour order, button polarity, and captive-portal join should be confirmed on the device. If the image is upside down, change `LCD_ROTATION` in `src/pins.h` from `1` to `3`.
