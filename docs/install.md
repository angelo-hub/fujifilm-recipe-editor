---
title: Install the firmware
nav_order: 3
---

# Install the firmware

## From your browser

Connect the board's **COM** port to your computer, then press the button below.
It needs Chrome or Edge on a desktop (Web Serial). The installer flashes the latest
release and keeps the recipe library already on the remote.

<script type="module" src="https://unpkg.com/esp-web-tools@10.1.1/dist/web/install-button.js?module"></script>
<esp-web-install-button manifest="{{ '/firmware/manifest.json' | relative_url }}">
  <button slot="activate" class="btn btn-primary">Install Fuji Recipe Remote</button>
  <span slot="unsupported">Your browser cannot flash devices. Use Chrome or Edge on a desktop, or esptool below.</span>
  <span slot="not-allowed">Flashing needs a secure (https) page.</span>
</esp-web-install-button>

If the board isn't found, hold **BOOT**, tap **RST**, release **BOOT**, and try again.

## With esptool

Download `bootloader.bin`, `partitions.bin`, `ota_data_initial.bin` and
`fuji-remote-ota.bin` from the
[latest release](https://github.com/angelo-hub/fujifilm-recipe-editor/releases/latest), then:

```sh
pip install esptool
esptool.py --chip esp32s3 --port /dev/cu.usbserial-XXXX --baud 921600 write_flash \
  0x0 bootloader.bin 0x8000 partitions.bin 0x10000 ota_data_initial.bin 0x20000 fuji-remote-ota.bin
```

## From source

The firmware is ESP-IDF, built with [PlatformIO](https://platformio.org):

```sh
pip install platformio
cd firmware
pio run -t upload -t monitor
```

`firmware/data/recipes.json` is the starter recipe list built into the firmware. The phone
app replaces it on the device, and the device keeps what the app sent.

## Upgrading from 0.2.0
{: #upgrading }

Firmware 0.3.0 switched to a partition table with two app slots, which
over-the-air updates need. The bootloader and partition table can only change over
USB, so install 0.3.0 once with one of the methods above. Your recipe library and
slot backups stay where they were. After that, the [app updates the remote](updates.md).
