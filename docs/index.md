---
title: Home
nav_order: 1
---

# Fuji Recipe Remote

A small handheld that writes film-simulation recipes into a Fujifilm X-M5's
**C1–C3 custom slots**. Pick a recipe on its OLED with three buttons, or send one
from the phone app, and the remote writes it to the camera over USB.

```
phone app ──Bluetooth LE──▶ ESP32-S3 remote ──USB (PTP)──▶ X-M5
```

The camera only accepts custom-slot writes over USB, so the remote sits between
the phone and the camera.

## What it does

- Reads the names in C1–C3 and shows them on the home screen.
- Writes a recipe into a slot: film simulation, grain, colour chrome, FX blue,
  white balance and shift, dynamic range, highlight, shadow, colour, sharpness,
  noise reduction, clarity and the slot name.
- Backs up each slot before writing it, so **Undo** puts back what was there.
- Keeps a library of up to 32 recipes, synced from the
  [companion app](app.md) over Bluetooth.
- Updates its own firmware from the app ([firmware updates](updates.md)).

## Get started

1. [Build the hardware](hardware.md): an ESP32-S3 board, a 0.96" OLED and three buttons.
2. [Install the firmware](install.md) from your browser, no toolchain needed.
3. [Use it](usage.md) with your camera.

The firmware is open source under the MIT license:
[angelo-hub/fujifilm-recipe-editor](https://github.com/angelo-hub/fujifilm-recipe-editor).
Fujifilm, X-M5 and the film simulation names are trademarks of FUJIFILM Corporation;
this project is not affiliated with it.
