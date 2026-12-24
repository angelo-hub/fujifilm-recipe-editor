<img src="assets/icon.svg" width="64" height="64" alt="">

# Fuji Recipe Remote

ESP32-S3 firmware for a handheld that writes film-simulation recipes into a
Fujifilm X-M5's C1–C3 custom slots over USB. Pick a recipe on the OLED with three
buttons, or send one from the [companion app](https://github.com/angelo-hub/fuji-recipe-sync)
over Bluetooth LE.

```
phone app ──Bluetooth LE──▶ ESP32-S3 remote ──USB (PTP)──▶ X-M5
```

**Docs:** <https://angelo-hub.github.io/fujifilm-recipe-editor/>, covering
[hardware](docs/hardware.md), [install](docs/install.md), [usage](docs/usage.md),
[firmware updates](docs/updates.md) and the [protocol](docs/protocol.md).

## Quick start

```sh
pip install platformio
pio run -t upload -t monitor
```

Or flash the latest release from the browser on the
[install page](https://angelo-hub.github.io/fujifilm-recipe-editor/install.html).
Once 0.3.0 or newer is on the remote, the app updates it over Bluetooth.

## Releases

Versions come from [release-please](https://github.com/googleapis/release-please)
and Conventional Commits. See [docs/contributing.md](docs/contributing.md).

## License

[MIT](LICENSE). Not affiliated with or endorsed by Fujifilm.
