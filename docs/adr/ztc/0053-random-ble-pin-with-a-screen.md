# ztc ADR 0053 — Random Bluetooth PIN on a node with a screen

Status: accepted (2026-12-24). Not tried on hardware.

## Context

Without a PIN set by the user, every companion paired with `CONFIG_ZEPHCORE_BLE_PASSKEY`, 123456, which is public. The
button UI showed no PIN anywhere, and the joystick UI's "BLE Code" showed `000000`, which did not pair.

MeshCore (`examples/companion_radio/main.cpp`, `main` 0ec90837) draws a random PIN at each boot when none is set and the
display started, and shows it on the home page. Without a display it uses 123456.

## Decision

- As MeshCore: no saved PIN and a working screen give a random six-digit PIN, drawn at boot and when the app sets the
  PIN to 0, and not stored (`helpers/BlePasskey.h`, host tested). No screen, or a build with its own
  `ZEPHCORE_BLE_PASSKEY`, keeps the build's. At boot it is drawn when the Bluetooth stack is up and before it
  advertises: before that the ESP32 hardware RNG has no entropy source (Zephyr `drivers/entropy/entropy_esp32.c`).
- "Working" is what the display driver reports at boot (`mc_display_ready()`), so a board that supports a screen and has
  none fitted keeps 123456.
- The PIN is shown on the Bluetooth page and in "BLE Code", not on the home page as in MeshCore, so it is not always
  in view. The button UI opens the Bluetooth page when a phone asks for the PIN: some builds have a screen and no
  buttons to get there. During the splash it ends the splash and opens the page. The page keeps the PIN until the link is encrypted and says "Connected" only then: the phone is
  already linked while it asks. "BLE Code" shows the PIN whatever the link's state, and does not open by itself.
- The device info frame carries the saved PIN, 0 when there is none, as MeshCore. It carried 123456.

## Consequences

- Bonds are kept: the PIN is only used to pair. A new phone needs a look at the screen, and 123456 no longer works there.
- A screen that cannot report that it is missing or broken (one on a write-only bus) hides the PIN. The way out is to set
  a PIN over USB from an app.
- A node without a screen still pairs with 123456 until its user sets a PIN; the documentation says so.
