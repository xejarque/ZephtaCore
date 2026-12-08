# ZephtaCore 1.19.0-ztc.1

Based on **[ZephCore 1.19.0](RELEASE_NOTES_1.19.0-zephcore.md)** (`0076c921`).

Republished on 2026-12-09: this build replaces the first 1.19.0-ztc.1 (`e93f5bd`), which lost contact changes above about 320 contacts on nRF52 boards without external flash.

## What's new

- **MeshCore direct messages:** Companions keep recently proven paths, can recover a lost ACK with a one-time flooded ACK on repeat, and wait longer for replies to flooded messages. Repeaters prioritize flooded ACKs and path replies. The on-air format is unchanged.
- **Multiple companion apps:** A reply goes to the requesting BLE, USB, or Wi-Fi app first. Other apps can receive a copy without blocking it; unsolicited messages and notices are still broadcast.
- **GDFU updates on nRF52:** On supported bootloaders, `start ota` reports the target ID before rebooting into radio update mode.
- **Repeater permissions:** `set ro.password` configures a read-only login. Admin, guest, and read-only passwords must differ. Guest login no longer lowers an existing higher role, a full admin-only ACL refuses a new key, and `setperm` rejects empty and one-character keys.
- **Validation:** Room requests are deduplicated; malformed UTF-8 messages and commands are dropped; the GPS guard reports out-of-range coordinates as `rej coord`. Repeater and room receive stats report malformed text with flag `0x100`.
- **SX1262:** The adjacent-channel receiver fix previously enabled on some boards now defaults on for all SX1262 boards.

- **More contacts (companion):** 510 instead of 350 on T1000-E, RAK4631, RAK3401 1 W, RAK WisMesh Tag, ProMicro SX1262, ProMicro LR2021, ThinkNode M3, ThinkNode M6, Ikoka Nano 30 dBm and Muziworks R1 Neo. On every companion, contacts are now kept in small files and a save rewrites only the ones that changed; Meshtastic keys are kept in their contact (ztc ADR 0032).
- **Contacts are saved again on nRF52 boards without external flash:** above about 320 contacts, changes used to be lost at the next reboot.

## Fixes on top of 1.19.0

- **Rooms:** a long post is no longer cut in the middle of an accented letter or emoji, which made 1.19 companions drop it (standalone and virtual room).
- **Multiple apps:** a queued message is no longer discarded when the app that asked for it disconnects before receiving it.
- **Web node backup:** restoring always sets the admin password, also with the new rule that passwords must differ. If a backup has the same admin and guest password, the guest one is reported as refused and left empty: set a different one.

## Upgrading from 1.18.3-ztc.1

> **Companions: this update deletes the contacts.** They are added again from adverts and Meshtastic NodeInfo; identity, settings and channels are kept. Going back to an older firmware loses them again, and the new contact files keep their flash space there, so factory reset the node in that case.

Use the normal upgrade path rather than formatting the node. Back up node state before updating. This release adds an optional setting to `prefs.json` but does not change the legacy binary prefs layout. MeshCore and Meshtastic continue to share the radio through their existing protocol-specific paths.

See the [sync inventory and verification plan](../docs/zephtacore/sync-1.19.0.md) for the complete upstream delta and release checks.
