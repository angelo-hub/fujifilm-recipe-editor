---
title: Contributing and releases
nav_order: 8
---

# Contributing and releases

## Layout

| Path                | What                                                  |
| ------------------- | ----------------------------------------------------- |
| `src/main.c`        | start-up: display, buttons, camera, Bluetooth         |
| `src/ptp.c`         | USB host and the PTP session with the camera          |
| `src/fuji.c`        | Fujifilm custom-slot properties, backup and undo      |
| `src/recipes.c`     | the recipe library (built-in JSON, then NVS)          |
| `src/ui.c`          | the three-button menu on the OLED                     |
| `src/ble.c`, `src/link.c` | the Bluetooth service and the app protocol      |
| `src/ota.c`         | over-the-air updates                                  |
| `docs/`             | this site (Jekyll, GitHub Pages)                      |

## Commits

Commit messages follow [Conventional Commits](https://www.conventionalcommits.org):
`feat: …`, `fix: …`, `docs: …`, `chore: …`. They decide the next version.

## Releases

[release-please](https://github.com/googleapis/release-please) keeps a release pull
request open on `main`. It bumps `version.txt` (which becomes the firmware's
version) and updates `CHANGELOG.md`. Merging it:

1. tags `vX.Y.Z` and publishes the GitHub release,
2. builds the firmware and attaches `fuji-remote-ota.bin`, the USB-flash pieces,
   `firmware.json` (read by the app) and `manifest.json` (read by the browser installer),
3. redeploys this site so the installer serves the new release.

The companion app has its own release-please setup and versions.
