# Dinodia Home Panel

A 7-inch wall panel for a Dinodia home. It shows the floor plan; tap a room to control its lights and heating. It talks only to the home's own Dinodia Hub, so it keeps working without internet.

**Status: Mac simulator with made-up sample data.** It does not talk to a Hub yet and has not run on the board.

![Floor plan](docs/floor-plan.png)
![Room controls](docs/room-controls.png)

## Run it (macOS)

    brew install cmake sdl2
    ./run.sh

Press **H** to simulate losing the Hub. The first build downloads LVGL 9.2.2.

## Check it

    ctest --test-dir build
    ./build/panel_sim --tap 250,330 --shot /tmp/panel.bmp   # no window

## Layout

| Path | What it is | Runs on |
|---|---|---|
| `src/ui.c` | Screens, in LVGL | Mac and board |
| `src/model.c` | Rules: room scope, limits, offline | Mac and board |
| `src/sample_home.c` | Made-up sample home | Mac only |
| `sim/` | Window, screenshot mode | Mac only |
| `tests/` | Model tests | Mac only |

## Target board

Waveshare ESP32-P4-WIFI6-Touch-LCD-7B (SKU 32510), 1024 × 600.

## Rules

- Only rooms chosen for the panel in Hub OS show a name, readings or controls.
- While the Hub is unreachable nothing can be changed, and nothing is queued.
- This repository is public: no keys, tokens, addresses or real home data.

## Next

1. Hub connection against a local Hub OS with fake devices, plus panel setup and a limited panel credential in Hub OS.
2. Floor plan data with walls, doors, windows and furniture (today only room rectangles are saved).
3. Board bring-up, then a pilot at the first home.
