#!/bin/sh
# core.h + game.h -> sim/game.wasm (the browser simulator runs the game's own code)
cd "$(dirname "$0")"
clang --target=wasm32 -O2 -nostdlib -ffreestanding -nostdinc -isystem "$(clang -print-resource-dir)/include" \
  -Isim -Wl,--no-entry -Wl,--allow-undefined -o sim/game.wasm sim/sim.c
