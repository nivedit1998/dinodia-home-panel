# Dinodia Home Panel

A 7-inch wall panel for a Dinodia home. It shows the floor plan; tap a room to control its lights and heating. It talks only to the home's own Dinodia Hub, so it keeps working without internet.

**Status: Mac simulator.** It runs the iOS app's sample home, and can pair with a disposable test Hub on the same Mac. It then updates live and controls that Hub's light, radiator and boilers. It can also find Hubs by mDNS and remember the one it paired with (`--network`, kept in the Mac's Keychain), tested only against Hubs on the same Mac. It has controlled a radiator through a real Hub. It has not been run on the board.

![Floor plan](docs/floor-plan.png)
![Room controls](docs/room-controls.png)
![Light control](docs/light-control.png)

## Run it (macOS)

    brew install cmake sdl2 openssl@3
    ./run.sh            # straight to the floor plan
    ./run.sh --setup    # first-time setup
    ./run.sh --all-types # also one of every other device kind
    ./run.sh --idle 5   # idle clock after 5 seconds (normally 60)

Tap a room, tap a tile to switch it, tap its arrow or press and hold for the full control. Keys, to see each state:

| Key | What happens |
|---|---|
| **0** | Starts again, as if just plugged in |
| **H** / **W** | Loses or restores the Hub / the Wi-Fi |
| **S** | Devices answer slowly (3 seconds) |
| **F** | Devices refuse every request |
| **B** | Automatic boiler control |
| **N** | Renames a room and a light |
| **U** | A software update |
| **E** | No rooms chosen for this panel |
| **R** | Panel removed on the Hub |

In setup: password `wrongpass` is refused, "Neighbour" has no Hub, and on "Home Wi-Fi Guest" the first code runs out.
 The first build downloads LVGL 9.2.2.

## Pair it with the test Hub

    ./try-test-hub.sh   # needs ../Hub OS/Dev; closing the window wipes the test Hub

Set the panel up as far as its QR. Open the printed installer page, enter the printed job code, choose a screenshot of the QR, name the panel and pick its rooms. The browser warns about the test certificate. Choose Hallway for a light and a radiator you can control; the Study light is view only. To change things from the Hub's side, see `docs/home-panel-step-2.md` in Hub OS/Dev. Wi-Fi and the two-room plan are stand-ins, and pairing is forgotten when the window closes. After five minutes the QR replaces itself.

### With the real Hub server

    ./try-hub-server.sh # the Hub software itself, with a made-up home, on this Mac only

The panel finds it by itself and remembers it: close the panel, open it again from the same Terminal, and it connects. Add `--everyday` to the Hub's command for lights, a blind, a lock, a heater with modes and a Matter boiler, described by the Hub's own code for real devices. Stopping wipes both.

## Screens

Setup (welcome, looking for networks, password, joining, finding the Hub, QR, connected, and what can go wrong at each), starting, floor plan with floor switcher, room, device, empty room, panel settings, reconnecting, no Wi-Fi, no Hub, no rooms, panel removed, pair again, updating, idle clock.

## Check it

    ctest --test-dir build
    node tests/taps.cjs                 # quick, slow and repeated taps on the sample home
    node tests/joint.cjs                # the panel and the test Hub together, over TLS
    node tests/live.cjs                 # live updates and control, against the test Hub
    node tests/keep.cjs                 # finds its Hub by mDNS, and still knows it after closing (Mac only, nothing leaves it)
    node tests/lan.cjs                  # the real Hub server's LAN listener: power cut, certificate change, downgrade
    node tests/control.cjs              # the same with a stand-in (tests/standin.cjs), for gaps and a silent Hub
    ./build/panel_sim --script --wait 1000 --tap 200,330 --wait 600 --shot /tmp/room.bmp --stats

`scripts/stress.py` runs random taps; point it at a build made with `-fsanitize=address,undefined`.

## Layout

| Path | What it is | Runs on |
|---|---|---|
| `src/store.c` | The panel's live copy of the Home, filled from Hub messages | Mac and board |
| `src/model.c` | Arranges that copy by floor and room; rules for taps, limits, offline | Mac and board |
| `src/plan.c` | Floor plan | Mac and board |
| `src/sheet.c` | Room, device and settings card | Mac and board |
| `src/link.c` | Pairing, certificate pins, sign-in and the snapshot (`contract/`) | Mac and board |
| `src/events.c` | The live feed: a small WebSocket client | Mac and board |
| `src/port.h` | The cryptography and TLS the board must supply; `sim/port_mac.c` is the Mac's | Mac and board |
| `src/setup.c` | First-time setup; Wi-Fi is simulated | Mac and board |
| `src/status.c` | Full-screen states and the connection message | Mac and board |
| `src/brand.c`, `src/brand_art.c` | Dinodia mark, spinner, progress ring, main button (`scripts/make_brand.cjs`) | Mac and board |
| `src/ui.c`, `src/widgets.c` | Home, idle, shared pieces | Mac and board |
| `src/sample_home.c` | The iOS app's sample flat (`scripts/make_floorplan.py`) | Mac only |
| `sim/hub.c`, `sim/data/` | Pretend Hub and its sample messages (`scripts/make_sample.py`) | Mac only |
| `third_party/cjson/` | cJSON 1.7.18 (MIT) | Mac; the board has it in ESP-IDF |
| `sim/`, `tests/`, `scripts/` | Window, screenshots, checks | Mac only |
| `fonts/` | Generated from Inter (OFL) and Tabler Icons (MIT) | Mac and board |

## Data

Same shape as the tenant iOS app: areas, devices, controls and control states from the Hub's `dinodia.v1` messages, joined by ID. The floor plan carries area IDs only.

    snapshot (everything)  ->
    events (one change)    ->  store.c  ->  model.c  ->  screens
    names set in the app   ->     |
                                  +->  commands back to the Hub

- A tap shows at once, with a ring on that tile if the answer takes a moment. A refused or unanswered request returns to the last report, and that tile shakes and says "Didn't work".
- Every screen follows from this data, including connection, updates and removal (`home_t`). Each tile and each room remembers what it last showed and redraws only itself, only when that changes.
- Readings past `validUntil` are greyed with their age, from `lastReported` (state evidence version 2).
- A missed or restarted event stream triggers a new snapshot. One difference: the app re-reads the snapshot after every event; the panel applies the change from the event.
- Names use the app's `tenant-device-context` fields. `panel.boilerAutomatic` is for the sample home only; a Hub marks the boiler's own controls instead.

Check the messages with the real Hub's validators:

    ./build/test_model /tmp/log.jsonl
    node scripts/check_contract.cjs "../Hub OS/Prod" /tmp/log.jsonl

The proposed messages between the panel and Hub OS are in `contract/`.

## Devices

Every device the Hub sends is shown, with the tenant app's picture for it: lights, radiators, boilers, plugs and switches, fans, blinds, speakers, sensors, locks and anything else. Radiators and boilers with a target get the heating dial; others get a tile: tap it to switch, and its arrow (or a long press) opens each control (switch, slider, choices, button or reading). Locks are shown but never unlocked from the panel. Free-text controls are left to the phone. Limits per room: 16 tiles and 6 heaters; per device, 4 controls beyond the standard ones.

As in the tenant app, every device has its own tile. Lights come first, then heating, then the rest. A room's only heater shows its dial straight away, with off, auto or heat where the device has them; with several, each has a tile with − and + that opens its dial. On the floor plan, tap a room's bulb to switch all its lights, or the room to open it; the same room, or the settings icon, again closes it. A device's technical readings and settings are left to the app. There are no tabs.

With a Hub, the floor plan is the Home's saved one: its rooms, drawn with walls, one page for each floor. Furniture is drawn from each room's name, for decoration only (`src/floors.c`). Saved plans hold no doors or windows, so none are drawn; only the sample home has those. Rooms without a saved place are on a page called "Other rooms".

Under automatic boiler control the Hub sets the boiler from radiator demand and undoes manual changes, so the panel locks that boiler (any control marked `automatic_heating`) and shows On or Off. Any other boiler stays adjustable. Run `await post('fixture', { action: 'automatic', enabled: true })` in the installer page's console to see it with the test Hub.

Room and device names come from the Hub, which already receives them from the Platform (`overrideName`, then `customerLabel`, then the original name). The panel has no account login. Bundled letters are basic Latin only; accented names need a larger font set before real homes.

## Motion

Chosen to suit the ESP32-P4: position, colour, opacity, lines and arcs. No blur, shadows or bitmap scaling; the only gradient fill is on the main button. Share of the screen redrawn at worst: a tile 3%, a light and its room 16%, nothing at all while the home is still. Opening a room redraws nearly the whole screen for 0.28 s and is the heaviest moment. **Frame rate on the real board has not been measured.**

## Target board

Waveshare ESP32-P4-WIFI6-Touch-LCD-7B. Build, install and restore steps: [board/README.md](board/README.md).

## Rules

- Only rooms chosen for the panel in Hub OS show a name, furniture, readings or controls.
- While the Hub is unreachable nothing can be changed, and nothing is queued. Old readings are greyed, not shown as current.
- Sliders and the heating dial send one command, on release.
- This repository is public: no keys, tokens, addresses or real home data.

## Next

1. Network link (snapshot, event socket, commands) to a local Hub OS with fake devices, plus panel setup, a limited panel credential, names and `boilerAutomatic` from Hub OS.
2. Floor plan data with walls, doors, windows and furniture (today only room rectangles are saved).
3. Board bring-up, then a pilot at the first home.
