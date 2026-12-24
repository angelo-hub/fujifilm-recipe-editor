---
title: Companion app
nav_order: 5
---

# Companion app

[Fuji Recipe Sync](https://github.com/angelo-hub/fuji-recipe-sync) is a React Native
app for iOS and Android. It connects to the remote over Bluetooth LE and:

- edits your recipe library and syncs it to the remote,
- reads C1–C3 from the camera through the remote and writes or undoes a slot,
- imports recipes from links and recipe sites,
- [updates the remote's firmware](updates.md).

The remote advertises as **Fuji Remote**. Open the app, tap **Find remote**, then
pick it from the list. The app reconnects to it on its own from then on.

The app and the firmware talk the [Fuji Link protocol](protocol.md).
