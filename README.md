# tdisplay-grok-notifier

[![CI](https://github.com/theDavidCoen/tdisplay-grok-notifier/actions/workflows/ci.yml/badge.svg)](https://github.com/theDavidCoen/tdisplay-grok-notifier/actions/workflows/ci.yml)
[![License: MIT](https://img.shields.io/badge/License-MIT-blue.svg)](LICENSE)

Desk firmware for a **LilyGO T-Display-S3 v1.2**. The panel runs in landscape 320x170 and shows live Grok Build cloud-agent state from the Cloud Agents API.

The board has no microphone or speaker. This project is an independent notifier. It is not affiliated with xAI, SpaceXSI, or LilyGO.

## Preview

The images below use example agent names and repositories.

![UI contact sheet](docs/contact-sheet.png)

![Additional screens](docs/contact-sheet-v2.png)

![More animations](docs/contact-sheet-v3.png)

![Running agent](docs/running.gif)

![Multi-agent overview](docs/overview.gif)

## Hardware

LilyGO T-Display-S3 v1.2: ESP32-S3R8, 16 MB flash, 8 MB OPI PSRAM, 1.9 inch ST7789 170x320 on the 8-bit i80 bus.

| Function | GPIO |
| --- | --- |
| LCD power enable (drive HIGH) | 15 |
| Backlight | 38 |
| LCD RST / CS / DC / WR / RD | 5 / 6 / 7 / 8 / 9 |
| LCD D0-D7 | 39, 40, 41, 42, 45, 46, 47, 48 |
| Button A (BOOT) | 0 |
| Button B | 14 |

Pin map and panel offsets (`offset_x = 35`, colour inversion on) follow LilyGO T-Display-S3 documentation and the common LovyanGFX setup for this board.

The firmware uses landscape rotation 1. In that orientation the USB-C port and both buttons are on the right edge of the display. Button B (GPIO14) is the top button. Button A (BOOT, GPIO0) is the bottom button. The overview screen shows a small `B` at the top right and a small `A` at the bottom right, next to those buttons.

## Features

- Boot wake-up animation on power-on, before Wi-Fi join
- Resting idle when no agent is working: centered dim avatar, breathing glow, floating sleep marks, no text
- Animated face for CREATING, RUNNING, WAITING_FOR_BACKGROUND_WORK, FINISHED, ERROR, CANCELLED, and EXPIRED
- Long-run variant after 30 minutes on the same RUNNING agent
- Multi-agent main screen when 2 to 4 agents are active at once
- Overview list of agents, plus a detail screen with name, repository, and elapsed time
- Status screens for no Wi-Fi, invalid API key (401/403), API unreachable, and HTTP 429
- Night mode from 23:00 to 07:00 Europe/Rome
- First-boot captive portal for Wi-Fi, API key, and an optional API base URL
- Up to 3 saved Wi-Fi networks, joined by strongest 2.4 GHz RSSI
- USB serial setup at 115200 when the portal is inconvenient
- TLS with the ESP-IDF certificate bundle
- HTTP only when the configured base URL starts with `http://`, for the local mock

The display stays on the last good agent state when a single detail or run request fails. "API unreachable" appears only after three consecutive failed polls of the agent list.

## Screens

| Screen | When it appears | Preview |
| --- | --- | --- |
| Boot wake-up | Power-on, before connecting | ![Boot wake-up](docs/12-boot-wakeup.gif) |
| Resting idle | No agent is working | ![Resting idle](docs/09-resting-idle.gif) |
| CREATING, RUNNING, WAITING, FINISHED, ERROR, CANCELLED, EXPIRED | One focused agent | ![Running agent](docs/running.gif) |
| Long run | The focused run has been RUNNING for 30 minutes or more | ![Long run](docs/13-long-run.gif) |
| Multiple agents | 2 to 4 agents are active, and the display is not in a manual detail or overview | ![Multiple agents](docs/14-multi-agents.gif) |
| Overview | Button navigation | ![Overview](docs/overview.gif) |
| API unreachable | Three failed list polls in a row | ![API unreachable](docs/10-api-unreachable.gif) |
| No Wi-Fi | Saved network is down, or a join is retrying | ![No Wi-Fi](docs/11-no-wifi.gif) |
| Rate limited | HTTP 429, or the Retry-After wait that follows it | ![Rate limited](docs/15-rate-limited.gif) |
| Invalid API key | HTTP 401 or 403, or no key saved | ![Invalid API key](docs/16-invalid-key.gif) |
| Night mode | 23:00 to 07:00 Europe/Rome, while idle | ![Night mode](docs/17-night.gif) |

Resting idle replaces the earlier idle clock. The avatar sits in the center, dim, with a breathing glow and floating sleep marks.

Long run keeps the RUNNING layout and adds tired eyes, a sweat drop, and the footer label `Long run`.

The multiple-agents screen splits into one mini avatar per active agent, colored by state, with a short name and status. Button A and button B still open the detail screen and the overview.

API unreachable shows a dazed avatar, the title, and a retry countdown. It is shown only after the three-failed-poll rule.

No Wi-Fi shows the avatar looking around, a crossed Wi-Fi icon, `No Wi-Fi`, and `Searching for network...`. If the last seen signal is -80 dBm or weaker, the second line shows the RSSI instead, for example `Weak signal  -90 dBm`.

Rate limited shows an hourglass, `Slowing down`, and a countdown taken from `Retry-After`. A detail or run request that returns 429 keeps the last known agent state. A list poll that returns 429 shows this screen until the wait ends.

Invalid API key shows the avatar holding a padlock, `Invalid API key`, and `Reconfigure via USB or portal`. Save a new key with the captive portal or `set-key`.

Night mode uses Europe/Rome local time after NTP sync. While no agent is active, the panel shows a very dim sleeping avatar with a nightcap, no text, and a lower backlight. A button press or a state change wakes the display for 45 seconds. Active agents still use the normal screens, with a dimmer backlight. Holding B still toggles the manual dim level.

## Buttons

| Input | Action |
| --- | --- |
| A (GPIO0) short | Next agent, immediately. After the last agent, open overview. In overview, move the selection. From the multiple-agents screen, open the first active agent. |
| B (GPIO14) short | Open overview from a detail or multi-agent screen, immediately. In overview, open the selected agent. |
| B long (about 0.8 s) | Dim or wake the backlight |
| A+B held 3 s | Clear saved settings and restart into setup. The screen counts down while both buttons are held. |
| A held 8 s | Same config reset, using only the BOOT button. The screen counts down after 2 s. |

Auto-focus: a run that just finished or errored is shown for about 25 seconds, then the display returns to the multiple-agents screen when 2 to 4 agents are active, otherwise to the newest active agent, or to resting idle.

Holding BOOT (GPIO0) across a hardware reset enters the ROM download mode. Clear settings with A+B while the firmware is running, or with `reset-config` on serial.

On the overview screen, `B` is drawn at the top right beside the upper button, and `A` is drawn at the bottom right beside the lower button. The labels stay in the header and footer bands so they do not cover the agent list.

## Create an API key

1. Open the Grok Build dashboard and go to API Keys.
2. Create a key of type **Grok Build** with permission to read Cloud Agents.
3. Copy the secret immediately. It is shown once.
4. The firmware sends `Authorization: Bearer <key>`.

Default API base URL: `https://api.cursor.com`.

The firmware polls the agent list about every 15 seconds, backs off on HTTP 429 using `Retry-After`, and fetches run records only for active or recently changed agents. Requests share one TLS connection and are spaced out. A detail or run timeout keeps the previous state.

## First-time setup

On first boot, or after a config reset, the display starts a Wi-Fi access point named `GrokBuild-XXXX`.

1. Join that AP from a phone or laptop.
2. Open `http://192.168.4.1` if the captive page does not appear.
3. Enter your Wi-Fi SSID and password.
4. Optionally fill Wi-Fi 2 and Wi-Fi 3. Leave a password blank to keep the stored password for that same SSID. Clear an optional SSID to remove that slot.
5. Paste the API key.
6. Leave the API base URL as `https://api.cursor.com`, or point it at the mock server below.
7. Save. The board joins Wi-Fi, syncs NTP, and starts polling.

Credentials and the API key are stored in NVS. They are never compiled into the firmware, and the key is not printed on serial.

The board can store up to 3 Wi-Fi networks. Slot 1 uses the original NVS keys `wifi_ssid` and `wifi_pass`, so an application-only update keeps a network saved by earlier firmware. Slots 2 and 3 use `wifi_ssid2`, `wifi_pass2`, `wifi_ssid3`, and `wifi_pass3`.

The radio uses country IT, channels 1 to 13, and modem sleep off. On each connect it scans, keeps only 2.4 GHz results, and joins the saved network with the strongest RSSI, using that network's strongest BSSID. If that join fails, it tries the other saved networks that were seen, strongest first, then any saved SSID that was not in the scan. After a full round fails, it waits with the existing backoff from 5 seconds to 60 seconds and scans again. After the board has joined a network once, a later drop never reopens the setup portal. It shows the No Wi-Fi screen and keeps retrying. The portal opens only for first-time setup, a failed first join, or an explicit reset.

A desk board can sit far enough from the access point that RSSI is around -90 dBm. That weak 2.4 GHz signal is enough to explain brief drops. Move the board closer to the AP, or use the 2.4 GHz radio with a clearer path. The firmware does not treat a weak signal as a setup failure. When the last reading is -80 dBm or weaker, the No Wi-Fi screen shows that RSSI.

## USB serial setup

The same settings can be written from a PC over the USB-Serial/JTAG port at **115200**. Commands are one line each. Every command replies with `OK ...` or `ERR ...`.

```bash
pio device monitor -b 115200
```

or `screen /dev/ttyACM0 115200`. Type a command and press Enter.

| Command | Effect |
| --- | --- |
| `set-wifi <ssid><TAB><password>` | Save Wi-Fi slot 1. SSID and password are separated by a tab, so an SSID may contain spaces. Example: `set-wifi Home LAN`, then Tab, then the password. An empty password is allowed for an open network: `set-wifi OpenNet`, then Tab. |
| `add-wifi <ssid><TAB><password>` | Save the network in the next free slot. If that SSID is already stored, update its password. Fails with `ERR wifi slots full` when all 3 slots are used. |
| `del-wifi <n>` | Delete slot 1, 2, or 3. Later slots move up so the saved list stays compact. |
| `set-key <key>` | Save the API key. Keys up to 512 characters are accepted. The reply reports only the length. |
| `set-url <base_url>` | Optional. Save the API base URL. Send `set-url` alone to restore `https://api.cursor.com`. |
| `show-config` | Print the three Wi-Fi slots, whether a key is set, and the API base URL. SSIDs are shown. The key and Wi-Fi passwords are never printed. |
| `reset-config` | Clear NVS and reboot into setup. |
| `reboot` | Restart the board. |
| `help` | List the commands. |

Values are stored in the same NVS keys the captive portal uses. After `set-wifi`, `add-wifi`, or `del-wifi`, the board scans again and joins the strongest saved 2.4 GHz network. `show-config` looks like:

```text
OK wifi1=Home LAN wifi2=Office wifi3=(unset) key=set url=https://api.cursor.com
```

Serial logs report boot, Wi-Fi state, and HTTP status codes. They never include the API key or the Wi-Fi password.

## Build with PlatformIO

```bash
python3 -m pip install platformio
cd tdisplay-grok-notifier
pio run
```

The default environment is `lilygo-t-display-s3` (16 MB flash, OPI PSRAM, USB CDC on boot).

Host tests for state mapping and the serial command parser:

```bash
./tools/run_host_tests.sh
```

Regenerate fonts (optional):

```bash
python3 tools/gen_fonts.py --ttf tools/fonts/SpaceGrotesk-Variable.ttf --out src/fonts
```

Space Grotesk is licensed under the SIL Open Font License. See `tools/fonts/OFL.txt`.

## Flashing

Install esptool (`python3 -m pip install esptool`) and make sure your user can open the serial port:

```bash
sudo usermod -aG dialout,uucp "$USER"
```

Log out and back in after changing groups. `dialout` is the usual Debian/Ubuntu group. Some distributions use `uucp`.

### Download mode

1. Hold **BOOT** (button A / GPIO0).
2. Tap **RST**.
3. Release **BOOT**.

The board enumerates as a USB serial device, typically `/dev/ttyACM0`.

### First install

`release/firmware-merged.bin` is the first-install image. Write it at `0x0`:

```bash
esptool.py --chip esp32s3 --port /dev/ttyACM0 --baud 921600 \
  write_flash 0x0 release/firmware-merged.bin
```

Newer esptool builds use hyphens (`esptool write-flash`). Either form is fine as long as the image is written at `0x0`.

This merged image fills the gap at `0x9000` with `0xFF`. That gap is the NVS partition, so a first install, or any later write of `firmware-merged.bin`, erases the saved Wi-Fi settings and API key. Use it on a blank board, or when you intend to set the board up again.

### Update without erasing saved config

For an update, write only the application image at `0x10000`. `release/firmware-update.bin` is that application image. `release/firmware.bin` is the same file.

```bash
esptool.py --chip esp32s3 --port /dev/ttyACM0 --baud 921600 \
  write_flash 0x10000 release/firmware-update.bin
```

`release/firmware-update.hex` is an update image that writes the bootloader, partition table, `boot_app0`, and application, and skips the NVS range at `0x9000`:

```bash
esptool.py --chip esp32s3 --port /dev/ttyACM0 --baud 921600 \
  write_flash 0x0 release/firmware-update.hex
```

The separate images below also leave NVS untouched, because none of them is written at `0x9000`:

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

A normal PlatformIO upload writes the bootloader, partitions, `boot_app0`, and application at their own offsets. It does not rewrite the NVS partition.

## Mock API

```bash
python3 tools/mock_api.py --host 0.0.0.0 --port 8787
```

In the captive portal, or with `set-url`, set the API base URL to `http://<your-pc-lan-ip>:8787`. Any non-empty key works. The key `bad` returns 401 so you can check the invalid-key screen.

The mock uses example names only. It implements `GET /v1/me`, `GET /v1/agents`, `GET /v1/agents/{id}`, and `GET /v1/agents/{id}/runs/{runId}` with the field names from the public v1 docs (`items`, `latestRunId`, run `status`, `durationMs`, `repos[].url`, `git.branches[].repoUrl`).

## Troubleshooting

- **No serial output.** Use the USB-Serial/JTAG port at 115200. After a reset, wait for `Grok Build notifier boot` or `Grok Build notifier ready`.
- **Wi-Fi connects on the second try.** The firmware disconnects the radio before each new join and does not call `WiFi.begin()` while STA is still connecting.
- **Wi-Fi drops after a few minutes.** The board stays on the No Wi-Fi screen and keeps retrying, with backoff from 5 seconds to 60 seconds. It does not return to the setup portal after a successful join. Channel 12 and 13 need the IT country setting, which this firmware applies at connect time.
- **Weak signal.** An RSSI near -90 dBm is a weak 2.4 GHz link and can drop even when the password is correct. The No Wi-Fi screen shows the RSSI when it is -80 dBm or weaker. Move the board closer to the access point.
- **Dual-band router, same SSID.** The ESP32-S3 uses 2.4 GHz only. The firmware scans saved networks and joins the strongest 2.4 GHz BSSID.
- **Second or third network.** Use the portal fields, or `add-wifi`. `show-config` lists each slot SSID and never prints a password.
- **HTTP -1 or HTTP -11 on a run fetch.** These are connection refused and read timeout. The display keeps the last known agent state. The unreachable screen appears only after three failed list polls in a row.
- **API unreachable.** Check Wi-Fi, the API base URL, and that the key can read Cloud Agents. Serial shows the list HTTP status.
- **Rate limited.** HTTP 429 shows `Slowing down` and waits for `Retry-After` before polling again.
- **Invalid key.** Create a new Grok Build key and save it with the portal or `set-key`.
- **Settings disappeared after flashing.** `firmware-merged.bin` written at `0x0` erases NVS. Flash `firmware-update.bin` at `0x10000`, or `firmware-update.hex`, to keep the saved Wi-Fi and API key.
- **Portal does not appear.** Hold A+B for 3 seconds, or send `reset-config`, then join `GrokBuild-XXXX`.
- **Image is upside down.** Change `LCD_ROTATION` in `src/pins.h` from `1` to `3`.

## Project layout

```
platformio.ini          PlatformIO env for T-Display-S3
src/                    Firmware (display, UI, poller, portal, serial)
lib/notifier_core/      Portable state mapping and serial parser
src/fonts/              Rasterized Space Grotesk VLW fonts
docs/                   UI preview images
tools/mock_api.py       Host mock of the Cloud Agents API
tools/render_preview.py  Regenerates the UI preview images in docs/
tools/pio_merge.py      Post-build merged image and NVS-safe update image
release/                Flashable binaries after `pio run`
test/                   Host unit tests
```

## License

This project is licensed under the MIT License. See [LICENSE](LICENSE).

Copyright (c) 2026 David Coen.

## Disclaimer

tdisplay-grok-notifier is an independent project. It is not affiliated with, endorsed by, or sponsored by xAI, SpaceXSI, or LilyGO. Product names are used only to describe the hardware and the API this firmware talks to.
