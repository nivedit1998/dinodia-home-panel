# Dinodia Home Panel

A 7-inch wall panel for a Dinodia home. It shows the floor plan; tap a room to control its lights and heating. It talks only to the home's own Dinodia Hub, so it keeps working without internet.

**Status: Mac simulator with made-up sample data.** It does not talk to a Hub yet and has not run on the board.

![Floor plan](docs/floor-plan.png)
![Room controls](docs/room-controls.png)
![Light control](docs/light-control.png)

## Run it (macOS)

    brew install cmake sdl2
    ./run.sh            # straight to the floor plan
    ./run.sh --setup    # first-time setup
    ./run.sh --idle 5   # idle clock after 5 seconds (normally 60)

Tap a room, tap a tile to switch it, tap its arrow or press and hold for the full control. Keys: **H** drops the Hub, **B** switches automatic boiler control, **N** renames a room. The first build downloads LVGL 9.2.2.

## Screens

Setup (hello, Wi-Fi, password, finding the Hub, code, connected), floor plan with floor switcher, room (radiators, boiler, lights), light, panel settings, Hub not reachable, idle clock.

## Check it

    ctest --test-dir build
    ./build/panel_sim --script --wait 1000 --tap 200,330 --wait 600 --shot /tmp/room.bmp --stats

`scripts/stress.py` runs random taps; point it at a build made with `-fsanitize=address,undefined`.

## Layout

| Path | What it is | Runs on |
|---|---|---|
| `src/model.c` | Rules: room scope, limits, offline; stand-in for the Hub | Mac and board |
| `src/plan.c` | Floor plan | Mac and board |
| `src/sheet.c` | Room, device and settings card | Mac and board |
| `src/setup.c` | First-time setup (simulated) | Mac and board |
| `src/ui.c`, `src/widgets.c` | Home, idle, shared pieces | Mac and board |
| `src/sample_home.c` | Made-up sample home | Mac only |
| `sim/`, `tests/`, `scripts/` | Window, screenshots, checks | Mac only |
| `fonts/` | Generated from Inter (OFL) and Tabler Icons (MIT) | Mac and board |

## First version

Lights, radiators and boilers only. Under automatic boiler control the Hub sets the boiler from radiator demand and undoes manual changes, so the panel shows it On or Off and locks it.

Room and device names come from the Hub, which already receives them from the Platform (`overrideName`, then `customerLabel`, then the original name). The panel has no account login. Bundled letters are basic Latin only; accented names need a larger font set before real homes.

## Motion

Chosen to suit the ESP32-P4: position, size and colour only. No blur, shadows, gradients or bitmap scaling, and fades go to black. Opening a room redraws nearly the whole screen for 0.28 s and is the heaviest moment. **Frame rate on the real board has not been measured.**

## Target board

Waveshare ESP32-P4-WIFI6-Touch-LCD-7B (SKU 32510), 1024 × 600.

## Rules

- Only rooms chosen for the panel in Hub OS show a name, furniture, readings or controls.
- While the Hub is unreachable nothing can be changed, and nothing is queued. Old readings are greyed, not shown as current.
- Sliders and the heating dial send one command, on release.
- This repository is public: no keys, tokens, addresses or real home data.

## Next

1. Hub connection against a local Hub OS with fake devices, plus panel setup and a limited panel credential in Hub OS.
2. Floor plan data with walls, doors, windows and furniture (today only room rectangles are saved).
3. Board bring-up, then a pilot at the first home.
