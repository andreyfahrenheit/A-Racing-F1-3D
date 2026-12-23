# A-Racing F1 3D v1.0.0

First public release of a flat-shaded 3D Formula racer for the **Arduboy FX**.

![Gameplay preview](https://raw.githubusercontent.com/OWNER/A-Racing-F1-3D/main/docs/preview.gif)

## What's in it

- 3 circuits: FOREST, FIELDS, CITY (hills, banked corners, ramps), 1–9 laps
- 5 AI rivals, arcade physics with slides, skid marks, spins and crashes
- Greyscale 3D on the OLED (switchable to black-and-white), near/far chase camera
- Track select with a rotating 3D track map, countdown, HUD, finish fly-round, results
- Chiptune music, engine sound, tyre squeal, overtake whoosh

## Files

- `ARacingF1.hex`: the program
- `ARacingF1-fxdata.bin`: tracks, art and music for the FX chip

Upload the `.hex` as a sketch and the `.bin` as **FX development data** with Arduboy
Toolset, or put both into a flash cart as one game. Requires an Arduboy FX.

Art, 3D models, music and testing by **SKRTM** · code by **Claude** (Anthropic).
Code: MIT · assets: CC BY-NC 4.0.
