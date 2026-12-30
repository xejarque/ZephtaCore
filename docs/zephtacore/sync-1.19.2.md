# ZephCore 1.19.2 sync

**Inputs:** upstream `1.19.1-zephcore` (`e6da09fa`, the merge base), `1.19.2-zephcore` (`c35dfe13`, 42 commits) and
ZephtaCore `dev` (`505b934b`). Real two-parent merge on `sync/1.19.2`, 71 files in conflict. Zephyr pin
`e642f1831` to `96283452`. Target: `1.19.2-ztc.1`.

## Decisions

| Area | Resolution |
| --- | --- |
| Radio | Upstream's TX watchdog replaces the fork's TX abort (RADIO-1). Upstream's `recalibrate` result replaces RADIO-6. AGC reset removed. LR11xx RX boost: upstream writes it in `rx_prepare` only; the fork keeps its checked write at every RX entry (`lr11xx_rx_boost_sync`, ZTC-LRRX-002), as a CAD skips `rx_prepare`. Dual-protocol sync words and preamble, RADIO-4, RADIO-8, LR20xx boost on resume and the deferred floor survey stay. 0003 and 0021 merged on patched sources and regenerated. |
| Zephyr patches | 0023 dropped: the new pin has the fix (liquidraver/ZephCore#136). 0024 is upstream's. |
| Dispatcher | Upstream's `notifyNextDue()` replaces the fork's TX wake guard; frozen LBT backoff taken. A foreign frame's one TX retry waits its own window and goes through CAD. |
| LBT floor, MESH-4, MESH-13, uplink reply cap, lat/lon and int.thresh checks, atomic `"w"` writes, neighbour list overflow, `oled_power.c` | Upstream has them; the fork copies are gone. |
| Low-battery | Upstream's mode (ADR 0020) and the fork's auto-shutdown (ztc ADR 0017) are separate opt-ins. Eco also stops Meshtastic repeating (fork decision, open to confirmation). |
| Contacts | Upstream's stepped save and default of 250. Upstream also dropped the per-board limits of the XIAO C3 and both C6 boards. The fork sets 510 on T114, T096, T1, GAT562 30S, MG24, Wireless Tracker V2 and C3, and 270 on the C6 boards (ztc ADR 0032). The unread guard stays; at load, Meshtastic contacts are told by their mark, the identity not being read yet (ztc ADR 0051). |
| Offline queue | Upstream's `OfflineQueue`, sized in bytes by the fork (ztc ADR 0030). `lora_e5_mini` 346 to 354 bytes. |
| Shared secrets | Upstream's cache of 8 (ztc ADR 0050 amended). |
| GDFU | Taken. `start gdfu` and `start gdfu.proxy` pause BBS maintenance first. The published BBS repeaters keep the bootloader's map (the BBS is an app-only view inside slot0), so their `-gdfu.zip` is published like their `-update.bin`. |
| Virtual room | RoomServerMesh changes of 1.19.2 carried into `RepeaterRoom.cpp`. |

Fixed while merging, all of them clean merges that were wrong: a radio driver error counted as a busy channel by the
frozen backoff; `get mc.neighbors` mixing wall clock and uptime; `zephcore_ble_get_passkey()` and
`zephcore_usb_companion_is_text_session()`, removed upstream and still used by the fork; a missing declaration in the
regenerated SX126x patch.

Found in the second review and fixed: an LR11xx that hangs was never reset, as the new Zephyr core reads a stale
interrupt before the wake-up and the fork's `irq_get` reports the failed read (ZTC-LRSYNC-010); a key import left the re-keyed
Meshtastic contacts unsaved for 5 s; over the duty budget an own delayed reply lost its wake (ZTC-DISPATCH-020); the MeshCore
ping bot had lost its 300 ms with upstream's `SERVER_RESPONSE_DELAY 0`.

`sync_audit.py` compares added lines only. A truncated `repeater_admin.cpp` (lines common to both sides) passed it
and was caught by the joystick build; a check of the lines that base, fork and upstream share found no other.

## Checks

- Host tests 870/870 (macOS; ASan and UBSan without leak detection), web 143/143, test harness, 48 board manifests, the 13 Zephyr patches
  apply to `96283452`, `sync_audit.py` clean.
- Built with `zephtacore.conf`, the published configuration: companion for Wio Tracker L1, T1000-E, Heltec V3, T096,
  T1, XIAO ESP32-C6 and T-LoRa C6, and repeater for ThinkNode M1. Before the contact and LR11xx changes, also companion
  and repeater for RAK4631, T1000-E, T114, GAT562 30S, ThinkNode M1, Wio Tracker L1 and L1 1W, companion for Heltec
  Wireless Tracker and TTGO T-Beam, and at 510 contacts T114, GAT562 30S, XIAO MG24, XIAO ESP32-C3 and Wireless
  Tracker V2.
- Static RAM at 510 contacts: T1000-E 82.1 %, T096 83.9 %, T1 84.1 %, T114 84.7 %, MG24 85.7 %, GAT562 30S 88.7 %,
  Wio Tracker L1 89.8 %; dram0 C3 94.3 %, Wireless Tracker V2 95.2 %. The Wio's figure includes the joystick screens,
  which upstream moved from the heap to static memory.
- `lora_e5_mini` companion does not fit: FLASH over by 7,908 bytes (measured without `zephtacore.conf`). It was
  already over by 6,140 on `dev` before the sync; upstream 1.19.2 fits with 13 KB free.

Not done: leak detection (Linux only), `linux_native`, the CI run with the full matrix, and every hardware check of the
runbook (mixed traffic and RX duty cycle on SX126x and LR20xx, ESP32 boot/OTA/USB reboot, nRF52 BLE and power,
upgrade and rollback). The LR11xx driver takes upstream's new standby and wake-up handling under the fork's reception
fixes. Its RX duty cycle trials were run afterwards on a T1000-E (2026-12-30, a61eb224): 230 of 230 probes with the
duty cycle running and no chip reset; see [lr-rx](lr-rx/README.md#validación-tras-la-sincronización-con-zephcore-1192).

## Open

- Without the fork's TX abort, a lost TX relies on upstream's watchdog: not tried on hardware.
- Upstream estimates a reception's start with the MeshCore preamble also for a Meshtastic frame, so the backoff left
  over can be a few symbols short.
- The BBS keeps its own 200/300 ms reply delays.
- A full packet pool can drop a long Meshtastic frame without freeing its tail slot (older than this sync).
- `bbs_modem.conf` (opt-in, in no release) on the classic ESP32 and the C6: the new Zephyr allows one BLE connection in
  the controller by default, so the second link needs `ESP32_BT_CTLR_LE_MAX_CONN` and more heap. nRF is not affected.
- GDFU does not bound the image to the space below the BBS, as WiFi OTA does. It checks the board only; the `ZTCOTA1:` board and slot0 tag is checked by WiFi OTA alone (issue filed).
