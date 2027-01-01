# The wall screen

Waveshare ESP32-P4-WIFI6-Touch-LCD-7B: 7 inch, 1024x600, touch. Same screens and Hub link as the Mac simulator (`../src`); this folder holds only what the real hardware needs.

| Where | What |
|---|---|
| `main/main.c` | Starts the display, touch, Wi-Fi and the Hub link |
| `main/wifi_esp.c` | Looking for, joining and remembering Wi-Fi |
| `main/port_esp.c` | Secure connection, keys, storage, finding the Hub |
| `main/bench.c` | Test controls over USB. Only in `sample` and `test` builds, never in a home |
| `tools/` | `bench.py` taps and pictures, `smooth.sh` timing, `check_crypto.py` checks the security code |
| `../toolkit/` | Not in git. ESP-IDF 5.5.7, its compilers, logs and the screen's original software |

## Build and install

Plug a data cable into the port marked USB TO UART. `ls /dev/cu.usbmodem*` gives PORT.

    ./build.sh flash PORT           the version for a home
    ./build.sh sample flash PORT    sample home with test controls
    ./build.sh test flash PORT      real Wi-Fi and Hub link with test controls

On a new Mac, unpack ESP-IDF v5.5.7 as `toolkit/esp-idf-v5.5.7` and run its `install.sh esp32p4` with `IDF_TOOLS_PATH` set to `toolkit/espressif`.

## Put the original software back

    . ./env.sh; esptool.py -p PORT -b 921600 write_flash 0 ../toolkit/factory-backup/original-32MB.bin

This removes the panel's Wi-Fi and pairing. Remove the panel on the Hub page too.

## Known limits

- The Wi-Fi password and the panel's key are in ordinary flash, not encrypted. Encrypting them burns a one-time setting into the chip: owner's decision.
- The Wi-Fi chip (ESP32-C6) has older factory software that does not report its version. Finding networks works with it.
- 16-bit colour: 24-bit was too slow, so large surfaces are plain instead of softly shaded.

## Updates over Wi-Fi

The Hub carries the signed panel software inside its own release. The panel asks after each sign-in (every 9 minutes or so), downloads in the background, checks size, SHA-256 and the release key's signature, waits until nobody has touched it for 2 minutes, writes the spare slot, and restarts. A new version is on trial until it has shown the home from the Hub; a crash, or 10 minutes without that, brings the old one back. Each version gets three tries. Wi-Fi and pairing are kept.

**To make one**
1. Raise `version.txt`, commit, `./build.sh`.
2. `tools/release.sh` keeps the file as `../releases/<sha256>.bin` (not in git) and prints the owner's signing command (YubiKey).
3. That writes `Hub OS/Dev/panel-firmware/panel.json`. Commit it and make a Hub release as usual; the clean build adds the file.

**To test on the board:** `tools/build_versions.sh`, flash 0.9.0, `python tools/try_update.py PORT` (about 6 minutes). Afterwards put the normal build back with the cable. Its key is a throwaway in `toolkit/update-test`.
