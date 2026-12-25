---
title: Hardware
nav_order: 2
---

# Hardware and wiring

## Parts

- ESP32-S3-N16R8 dev board (DevKitC-1 or a clone with two USB-C ports: **USB** and **COM**)
- 0.96" I2C OLED, 128×64, SSD1306 (pins GND / VCC / SCL / SDA)
- Three push buttons (any momentary switch; an "8 push buttons" module works, with only three keys wired)
- A USB-C cable to the camera

All wiring is on the board's bottom header. Every GND pin is the same ground.

## OLED

| OLED | ESP32-S3 |
| ---- | -------- |
| GND  | GND      |
| VCC  | 3V3      |
| SDA  | GPIO 18  |
| SCL  | GPIO 17  |

If SDA and SCL are swapped, the firmware notices and swaps them (the boot log
prints `oled: found on SDA=.. SCL=..`). Some modules have no pull-up on SDA and
only answer to software I2C; the firmware falls back to it automatically. A 4.7 kΩ
resistor from each of SCL and SDA to 3V3 lets the faster hardware I2C work.

## Buttons

Internal pull-ups, active low: each button connects its GPIO to GND.

| ESP32-S3 | Function                                           |
| -------- | -------------------------------------------------- |
| GPIO 4   | Prev (up)                                          |
| GPIO 5   | Next (down)                                        |
| GPIO 6   | OK: short press selects, long press (≥ 0.6 s) goes back |
| GND      | the other side of every button                     |

## Camera

- Camera USB-C → the board's native **USB** port (GPIO 19/20).
- Power and flash the board through the **COM** (UART) port.
- Bridge the **IN-OUT** solder pads so the USB port supplies 5 V to the camera.
- On the camera: **Connection Setting → PC Connection Mode → USB RAW CONV./BACKUP RESTORE**.

## Pins to leave alone

| Pins           | Why                         |
| -------------- | --------------------------- |
| 19, 20         | native USB (the camera)     |
| 35, 36, 37     | octal PSRAM on the N16R8    |
| 0, 3, 45, 46   | strapping pins              |
| 48             | on-board RGB LED            |
| 43, 44         | serial console (TX / RX)    |

## Enclosure

A parametric, 3D-printable case lives in
[`hardware/enclosure/`](https://github.com/angelo-hub/fujifilm-recipe-editor/tree/main/hardware/enclosure),
in two variants: `soldered` (a USB-C breakout wired to GPIO 19/20) and `adapter`
(an OTG adapter inside the case). Its README lists the parts to print, the
hardware and the USB wiring. It has five switch positions. The firmware reads
the three on GPIO 4, 5 and 6 described above.
