# Wiring

Hardware:
- ESP32-S3-N16R8 dev board (DevKitC-1 clone, two USB-C ports)
- 0.96" I2C OLED, 128×64 (SSD1306, pins GND/VCC/SCL/SDA)
- "8 Push Buttons" module (K1–K8 + G, each key shorts Kn to G). Only 3 keys are wired.

All wiring is on the bottom header. Every GND pin is the same ground.

## OLED

| OLED | ESP32-S3 |
|------|----------|
| GND  | GND      |
| VCC  | 3V3      |
| SDA  | GPIO 18  |
| SCL  | GPIO 17  |

If SDA/SCL are the other way round, the firmware detects it and swaps them
(see the boot log line `oled: found on SDA=.. SCL=..`).
This module answers only to software I2C (the hardware I2C probe fails), so the
firmware falls back to bit-banged I2C automatically. A 4.7k resistor from SCL
and SDA to 3V3 would likely let the faster hardware I2C work.

## Buttons (internal pull-ups, active low)

| ESP32-S3 | Function |
|----------|----------|
| GPIO 4   | Prev (up)   |
| GPIO 5   | Next (down) |
| GPIO 6   | OK — short press select, long press (≥0.6 s) back |
| GND      | Module G    |

## Camera

Camera USB-C → the board's native **USB** port (GPIO 19/20).
Flash and power the board through the **COM** (UART) port.
Bridge the **IN-OUT** solder pads so the USB port supplies 5V to the camera.
On the camera: Connection Setting → USB RAW CONV./BACKUP RESTORE.

## Pins to leave alone

- 19, 20: native USB (camera)
- 35, 36, 37: used by the octal PSRAM on N16R8
- 0, 3, 45, 46: strapping pins
- 48: onboard RGB LED
- 43, 44 (TX/RX): serial console
