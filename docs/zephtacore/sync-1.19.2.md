# ZephCore 1.19.2 sync

**Inputs:** upstream `1.19.1-zephcore` (`e6da09fa`, the merge base), `1.19.2-zephcore` (`c35dfe13`, 42 commits) and
ZephtaCore `dev` (`505b934b`). Real two-parent merge on `sync/1.19.2`, 71 files in conflict. Zephyr pin
`e642f1831` to `96283452`. Target: `1.19.2-ztc.1`.

## Decisions

| Area | Resolution |
| --- | --- |
| Radio | Upstream's TX watchdog replaces the fork's TX abort (RADIO-1). Upstream's `recalibrate` result replaces RADIO-6. AGC reset removed. LR11xx RX boost is written in `rx_prepare` (ZTC-LRRX-002 retired). Dual-protocol sync words and preamble, RADIO-4, RADIO-8, LR20xx boost on resume and the deferred floor survey stay. 0003 and 0021 merged on patched sources and regenerated. |
| Zephyr patches | 0023 dropped: the new pin has the fix (liquidraver/ZephCore#136). 0024 is upstream's. |
| Dispatcher | Upstream's `notifyNextDue()` replaces the fork's TX wake guard; frozen LBT backoff taken. A foreign frame's one TX retry waits its own window and goes through CAD. |
| LBT floor, MESH-4, MESH-13, uplink reply cap, lat/lon and int.thresh checks, atomic `"w"` writes, neighbour list overflow, `oled_power.c` | Upstream has them; the fork copies are gone. |
| Low-battery | Upstream's mode (ADR 0020) and the fork's auto-shutdown (ztc ADR 0017) are separate opt-ins. Eco also stops Meshtastic repeating (fork decision, open to confirmation). |
| Contacts | Upstream's default of 250 and its stepped save; the fork's 510 board overrides, unread guard and Meshtastic-first eviction stay. |
| Offline queue | Upstream's `OfflineQueue`, sized in bytes by the fork (ztc ADR 0030). `lora_e5_mini` 346 to 354 bytes. |
| Shared secrets | Upstream's cache of 8 (ztc ADR 0050 amended). |
| GDFU | Taken. `start gdfu` and `start gdfu.proxy` pause BBS maintenance first; `build.sh` publishes no `-gdfu.zip` for a BBS partition map. |
| Virtual room | RoomServerMesh changes of 1.19.2 carried into `RepeaterRoom.cpp`. |

Fixed while merging, all of them clean merges that were wrong: a radio driver error counted as a busy channel by the
frozen backoff; `get mc.neighbors` mixing wall clock and uptime; `zephcore_ble_get_passkey()` and
`zephcore_usb_companion_is_text_session()`, removed upstream and still used by the fork; a missing declaration in the
regenerated SX126x patch.

`sync_audit.py` compares added lines only. A truncated `repeater_admin.cpp` (lines common to both sides) passed it
and was caught by the joystick build; a check of the lines that base, fork and upstream share found no other.

## Checks

- Host tests 867/867 (macOS, no sanitizers), web 143/143, test harness, 48 board manifests, the 13 Zephyr patches
  apply to `96283452`, `sync_audit.py` clean.
- Built: companion for ThinkNode M1, Wio Tracker L1, T1000-E, ProMicro LR2021, T114, GAT562 30S, Heltec V3, XIAO
  ESP32-C6, TTGO LoRa32 and RAK4631 with the BBS modem; repeater for ThinkNode M1, ProMicro LR2021, Heltec V4.3, XIAO
  ESP32-S3 with uplink, RAK4631 with Radiacode, BBS Lite on RAK4631 and T1000-E; forwarder, room server, sensor, KISS
  modem and observer.
- `lora_e5_mini` companion does not fit: FLASH over by 7,908 bytes. It was already over by 6,140 on `dev` before the
  sync; upstream 1.19.2 fits with 13 KB free.

Not done: sanitizers (Linux only), `linux_native`, the CI run, and every hardware check of the runbook (mixed traffic
and RX duty cycle on the three radio families, ESP32 boot/OTA/USB reboot, nRF52 BLE and power, upgrade and rollback).

## Open

- Without the fork's TX abort, a lost TX relies on upstream's watchdog: not tried on hardware.
- Upstream estimates a reception's start with the MeshCore preamble also for a Meshtastic frame, so the backoff left
  over can be a few symbols short.
- The BBS keeps its own 200/300 ms reply delays.
- A full packet pool can drop a long Meshtastic frame without freeing its tail slot (older than this sync).
- GDFU checks the board, not the partition map (`ZTCOTA1:` is checked by WiFi OTA only).
