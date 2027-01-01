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
- No updates over the air yet; updates need the USB cable.
