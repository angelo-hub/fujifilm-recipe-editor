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

## Repository

A [Turborepo](https://turborepo.com) with pnpm workspaces:

| Path                               | What                                                                |
| ---------------------------------- | ------------------------------------------------------------------- |
| [`firmware/`](firmware)            | ESP-IDF firmware for the remote (PlatformIO)                        |
| [`hardware/`](hardware)            | the 3D-printed enclosure                                            |
| [`apps/api`](apps/api)             | opt-in recipe sharing API (Hono, Postgres, images on Cloudflare R2) |
| [`apps/web`](apps/web)             | the public recipe gallery (Astro, no client JavaScript)             |
| [`packages/share`](packages/share) | the sharing contract the API, site and app agree on                 |
| [`docs/`](docs)                    | the docs site (GitHub Pages)                                        |

Everything works locally and offline: the remote, the app and your recipe
library never need the server. Sharing a recipe to the gallery is opt-in, has
no accounts, and strips all metadata from sample photos. See
[apps/api](apps/api/README.md).

Where it's heading: [PLAN.md](PLAN.md).

## Quick start

Firmware:

```sh
pip install platformio
cd firmware
pio run -t upload -t monitor
```

Sharing site and API (Node and pnpm versions are in `.tool-versions`):

```sh
pnpm install
pnpm services:up                 # Postgres + RustFS (stands in for R2), needs Docker
cp apps/api/.env.example apps/api/.env
pnpm --filter @fuji/api db:migrate
pnpm dev                         # API on :3000, site on :4321
```

Or flash the latest release from the browser on the
[install page](https://angelo-hub.github.io/fujifilm-recipe-editor/install.html).
Once 0.3.0 or newer is on the remote, the app updates it over Bluetooth.

## Releases

Versions come from [release-please](https://github.com/googleapis/release-please)
and Conventional Commits. See [docs/contributing.md](docs/contributing.md).

## License

[MIT](LICENSE). Not affiliated with or endorsed by Fujifilm.
