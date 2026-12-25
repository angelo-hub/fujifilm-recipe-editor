---
title: Privacy policy
nav_order: 9
---

# Privacy policy

_Effective December 25, 2026_

This policy covers **Fuji Film Recipes**, the companion app for the recipe remote
(source: [fuji-recipe-sync](https://github.com/angelo-hub/fuji-recipe-sync)), on iOS and
Android, and the remote's firmware.

**In short: the app collects no personal data.** It has no accounts, analytics,
advertising, tracking or crash reporting, and nothing you make in it is sent to the
developer or anyone else.

## What stays on your phone

- **Your recipe library and settings** are stored in the app's private storage on the
  device.
- **Photos you tag with a recipe.** A photo you pick with the system photo picker is copied
  into the app's storage. A photo found with **Match photos** is not copied: the app keeps
  only its library ID so it can show it. On Android, which can't display RAW files, the
  app saves the JPEG preview from inside a RAF file to its storage, and keeps it while a
  scan result or a tag still shows it. The app reads the camera settings in a photo's
  metadata on the device to match it to a recipe.
- **Chats with the recipe assistant.** The assistant runs entirely on the device: Apple
  Foundation Models on iPhone, Gemini Nano on Android. Your prompts and its answers are not
  sent to the developer or any third-party server.

Deleting the app deletes all of this. Photos stay in your photo library either way.

## Devices the app talks to

- **The recipe remote, over Bluetooth.** Recipes and firmware updates go between your
  phone and your own remote. Nothing goes to the internet this way.
- **A Fujifilm camera connected with a USB-C cable.** The app reads and writes the camera's
  custom recipe slots. It does not read photos from the camera.

## Network requests

The app makes a few requests to public services. None of them carries an account or an
advertising identifier, and none sends your recipes, photos or conversations:

| Service | When | What is sent |
|---|---|---|
| [FujiXWeekly](https://fujixweekly.com) (through WordPress.com's public API) | When you browse community recipes | Your search text, the filter you picked and the page number |
| The website of a recipe you import by link | When you import a recipe from its URL | A request for that page, to read its settings and example photos |
| [GitHub](https://github.com/angelo-hub/fujifilm-recipe-editor/releases) | When the app checks for or downloads remote firmware | A request for the latest release |
| [Wikipedia](https://en.wikipedia.org) | Only if you turn on the assistant's web lookup in Settings | The topic the assistant looks up (a film stock, a photographer), never your recipes or the conversation |

Like any web request, these reach the service with your IP address and the app's name and
version. Their own privacy policies apply:
[WordPress.com / Automattic](https://automattic.com/privacy/),
[GitHub](https://docs.github.com/site-policy/privacy-policies/github-general-privacy-statement),
[Wikimedia](https://foundation.wikimedia.org/wiki/Policy:Privacy_policy).

## Permissions

The app asks for these, and uses each only for the purpose shown:

- **Bluetooth:** to find and connect to the remote.
- **Camera** (iOS): this is how iOS names permission to control a camera connected by
  USB-C. The app never uses the phone's own cameras.
- **Photos:** to match photos to recipes and show the photos you tagged. You can grant
  limited access, or none and use the photo picker instead.

## Children

The app collects no personal data from anyone, including children under 13.

## Changes

Any change to this policy is published on this page with a new effective date. Its
history is in the [repository](https://github.com/angelo-hub/fujifilm-recipe-editor/commits/main/docs/privacy.md).

## Contact

Questions about privacy: open an issue at
[github.com/angelo-hub/fujifilm-recipe-editor/issues](https://github.com/angelo-hub/fujifilm-recipe-editor/issues).

Fuji Film Recipes is an independent project, not affiliated with or endorsed by FUJIFILM
Corporation.
