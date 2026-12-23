# A-Racing F1 3D

**A flat-shaded 3D Formula racer for the Arduboy FX, in the spirit of the early-90s polygon arcade racers.**

![Gameplay preview](docs/preview.gif)

Real-time filled-polygon 3D on an 8-bit ATmega32u4 with 2.5 KB of RAM: three hand-modelled
circuits with hills, banked corners and ramps, five rival cars, greyscale on the
monochrome OLED, and a chiptune soundtrack. All track geometry, art and music are
streamed from the FX flash chip.

## Features

- **Full 3D**: flat-shaded polygon tracks, scenery and cars, drawn with the painter's
  algorithm plus a per-column occlusion line; a 3D-modelled player car and rivals with
  roll on banked corners and pitch on climbs and descents.
- **Greyscale** on the 1-bit OLED (display start-line toggling), with dithered
  half-tones for road, grass, sky and buildings. Switch to plain black-and-white anytime.
- **Arcade-style physics**: grip and slides, tyre skid marks, spins and wall crashes,
  and wheel-to-wheel racing against 5 AI rivals.
- **3 circuits**: FOREST, FIELDS and CITY (with ramps), each with its own panoramic
  backdrop; race 1–9 laps.
- **Two cameras**: chase camera near or far.
- **Arcade presentation**: title screen, track select with a rotating 3D track map,
  3-2-1-GO countdown, live HUD (lap, position, km/h), finish fly-round, results with
  race time and best lap.
- **Sound**: menu, track select, start, results and finish-fanfare tunes, engine note
  that follows revs and gears, tyre squeal, overtake whoosh. Respects the Arduboy
  system sound setting.

| | | |
|:-:|:-:|:-:|
| ![Title](docs/title.png) | ![Track select](docs/setup.png) | ![Results](docs/results.png) |
| ![Forest](docs/forest.png) | ![Fields](docs/fields.png) | ![City](docs/city.png) |

*Screenshots and the preview are captured from the game code running in a desktop
simulator, with greyscale approximated.*

## Controls

| Where | Button | Action |
|---|---|---|
| Menus | ↑ ↓ | Select |
| | A | Confirm |
| | B | Back |
| Track select | ← → | Change track / number of laps |
| Race | A | Accelerate |
| | B | Brake / reverse |
| | ← → | Steer |
| | ↑ | Near / far camera |
| | ↓ | Greyscale / black-and-white |
| | ↑ + ↓ | Quit race |

**OPTIONS** on the title screen: sound on/off, default camera.

## Requirements

An **Arduboy FX** (or an Arduboy with an FX mod chip). The game does not run on an
original Arduboy without the FX flash: its tracks, art and music live there.

## Installing

### Option 1: Arduboy Toolset (development data)

1. Download `ARacingF1.hex` and `ARacingF1-fxdata.bin` from the
   [Releases](../../releases) page.
2. In [Arduboy Toolset](https://github.com/MrBlinky/Arduboy-Python-Utilities) (or the
   Arduboy Toolset GUI), connect the Arduboy and upload the `.hex` as a **sketch**.
3. Upload `ARacingF1-fxdata.bin` as **FX development data**. It is written to the end
   of the FX chip and does not touch your flash cart's games.

Re-upload both files together when updating: the sketch knows where its data lives.

### Option 2: a flash cart

Add the `.hex` and `ARacingF1-fxdata.bin` as one game in a flash-cart builder (e.g.
the Arduboy Toolset cart editor). The game reads the data page that the builder
patches into the program, so it runs from any slot.

## Building from source

1. Install the Arduino IDE with the **Arduboy** board package and the **Arduboy2**
   library (only `Arduboy2Base` is used).
2. Open `ARacingF1/ARacingF1.ino`, select the Arduboy board, then
   **Sketch → Export Compiled Binary** to get the `.hex` (or upload directly).
   The program fills almost all of the 28 KB of program flash.
3. Upload `ARacingF1/fxdata.bin` as FX development data (see above).

### Rebuilding the FX data

Needed only after changing tracks, models, art or music (Python 3 with Pillow and NumPy):

```sh
cd ARacingF1
python3 obj2h.py      # Blender .obj tracks and cars -> tracks.h, car.h, opp.h + track data
python3 art.py        # title, menus, backdrops, rotating track maps
python3 midi2fx.py    # music/*.mid -> tunes
python3 fxbuild.py    # everything -> fxdata.bin + fxdata.h
```

Then rebuild the sketch too, since `fxdata.h` and `tracks.h` change with the data.

### Desktop simulator

The same game code compiles to WebAssembly (`build_sim.sh`, needs `clang` and `wasm-ld`)
and runs in a browser page with WebAudio sound (`sim/mkpage.py` makes a single HTML
file). `sim/preview/` records scripted sessions and makes the preview GIF above.

## Project layout

```
ARacingF1/            the sketch (open ARacingF1.ino)
  core.h              3D engine: fixed-point maths, transform, clipping, polygon fill, physics
  game.h              screens, race logic, rivals, HUD (platform independent)
  ARacingF1.ino       Arduboy platform layer: buttons, display, sound, EEPROM
  GrayMode.h          greyscale driver
  beeper.h            tunes, engine, squeal (Timer3)
  fxlite.h            minimal FX flash driver
  *.py                data tools; *.obj/*.mtl, *.png, music/  source assets
  sim/                WebAssembly simulator
docs/                 screenshots, preview, development log (Ukrainian)
release/              prebuilt FX data
```

## Credits

- **Art, 3D models and track design, music, testing: SKRTM**
- **Code: Claude** (Anthropic's AI model), written in collaboration with SKRTM
- Greyscale technique based on the start-line toggling used in DoomFX for the Arduboy FX.

## License

- **Code** (`*.ino`, `*.h` except generated data, `*.py`, `*.c`, `*.js`, `*.sh`,
  `sim/`): [MIT](LICENSE).
- **Assets** (3D models and tracks `*.obj`/`*.mtl`, images `*.png`, music `*.mid`, and
  the data generated from them: `fxdata.bin`, `tracks.h`, `car.h`, `opp.h`):
  [CC BY-NC 4.0](LICENSE-ASSETS.md) © 2026 SKRTM.
