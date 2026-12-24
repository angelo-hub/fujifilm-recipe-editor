---
title: Firmware updates
nav_order: 6
---

# Firmware updates

With firmware 0.3.0 or newer, the companion app updates the remote over Bluetooth.

1. Connect to the remote in the app and open **Settings**.
2. Under **Remote firmware** the app compares the remote's version with the latest
   [release](https://github.com/angelo-hub/fujifilm-recipe-editor/releases/latest).
3. Tap **Update**. The remote's screen shows **UPDATING** and a progress bar. It
   takes a minute or two; keep the phone close and the app open.
4. The remote restarts into the new firmware and the app reconnects.

## Safety

- The new image goes into the inactive app slot, so the running firmware is not
  touched until the image is complete.
- The remote checks the image's SHA-256 against the one published with the
  release, and refuses images built for another project.
- A new image boots **on trial**. If it crashes or resets before it finishes
  starting up, the bootloader goes back to the previous firmware.
- If the phone disconnects mid-update, the remote drops the partial image and
  keeps running what it had.
- Your recipe library and slot backups are kept.

On 0.2.0 the app shows how to [install 0.3.0 over USB](install.md#upgrading) once.
