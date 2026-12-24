---
title: Fuji Link protocol
nav_order: 7
---

# Fuji Link protocol

The app and the remote exchange newline-terminated JSON over one Bluetooth LE
service. The full reference lives with the app:
[docs/PROTOCOL.md](https://github.com/angelo-hub/fuji-recipe-sync/blob/main/docs/PROTOCOL.md).

| What           | UUID                                   |
| -------------- | -------------------------------------- |
| Service        | `f0f1e000-5c1d-4d8e-9a3b-1f2e3d4c5b6a` |
| RX (app → ESP) | `f0f1e001-5c1d-4d8e-9a3b-1f2e3d4c5b6a` |
| TX (ESP → app) | `f0f1e002-5c1d-4d8e-9a3b-1f2e3d4c5b6a` |

Every request has an `id` and an `op`; the remote answers each with one reply that
repeats the `id`.

| op                                     | what                                             |
| -------------------------------------- | ------------------------------------------------ |
| `hello`                                | firmware version, camera state, library revision, `ota` support |
| `library.get`, `library.put`           | read or replace the recipe list                  |
| `slots`                                | read C1–C3 from the camera                       |
| `slot.write`, `slot.undo`              | write a recipe to a slot, or put the backup back |
| `ota.begin`, `ota.data`, `ota.end`, `ota.abort` | firmware update                         |

## Firmware update

```json
{"id":1,"op":"ota.begin","size":682192,"sha256":"cb8e…"}
{"id":1,"ok":true,"chunk":8192}
{"id":2,"op":"ota.data","off":0,"data":"<base64, at most chunk bytes>"}
{"id":2,"ok":true,"received":8192}
…
{"id":85,"op":"ota.end"}
{"id":85,"ok":true}
```

After the `ota.end` reply the remote restarts into the new image. An error reply
at any step cancels the update; so does disconnecting.
