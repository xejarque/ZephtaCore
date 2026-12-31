# Upstream Sync Runbook (`ZephCore` → `ZephtaCore`)

Sync logs: [1.18.3](sync-1.18.3.md), [1.19.0](sync-1.19.0.md), [1.19.1](sync-1.19.1.md), [1.19.2](sync-1.19.2.md).

Repeatable procedure for integrating upstream `X.Y.Z-zephcore` releases into ZephtaCore while keeping the fork's delta small, auditable, and conflict-free. See [ADR 0031](../adr/ztc/0031-upstream-sync-and-fork-seams.md).

## 1. Sync Procedure

Remote names and the build environment differ per machine (check `git remote -v`). Below, `fork` is the remote of
xejarque/ZephtaCore and step 1 fetches the upstream tags from `origin` (liquidraver/ZephCore). On a clone whose
`origin` is the fork, read `fork/...` as `origin/...` and `git fetch origin --tags` as `git fetch upstream --tags`
(`git remote add upstream https://github.com/liquidraver/ZephCore.git` if it is missing; upstream is only read).
On Linux the west workspace is shared (see AGENTS.md "Worktrees"): a sync that moves the Zephyr pin cannot be
built from its worktree there.

1. **Freeze references**: current `fork/dev` SHA, previous upstream tag, new tag (`git fetch origin --tags`).
   Run the baseline host tests (`python3 tests/run.py run`; `--sanitize` on Linux) and web tests
   (`node --test tests/web/*.test.*`).
2. **Worktree and merge** (normal sync, ADR 0031 §1):
   ```sh
   git worktree add -b sync/X.Y.Z ../ZephCore-sync-X.Y.Z fork/dev
   cd ../ZephCore-sync-X.Y.Z
   git config rerere.enabled true
   git merge X.Y.Z-zephcore          # real 2-parent merge; never -s ours
   bash "$HOME/zephyr-seed/setup-worktree.sh"   # macOS; on Linux: source "$HOME/zephyr-env.sh"
   ```
   A rebuild from the tag is only for a broken merge base (ADR 0031 §2); it ends with the `commit-tree` merge there.
3. **Resolve by layer** (never blindly accept either side). Re-justify each fork change in an upstream file against
   the new release: if upstream now solves it, take upstream's and drop the fork copy.
   - **Zephyr pin and radio patches:** `west.yml`, `0003-lora-sx126x-native.patch`, `0021-lora-radio-hooks.patch`,
     `lora_radio_zc.{c,h}`, the LR drivers; sync words, TX preamble, ztc ADR 0018, `busy_when_contended`.
   - **Mesh and Dispatcher:** new upstream LBT/filters (`cad.ceiling`, `twin.guard`, ...) against foreign frames:
     they must not hold MeshCore for a Meshtastic window nor force Meshtastic frames out without CAD.
   - **Prefs, CLI, roles:** `PrefsJson`, `CommonCLI` (+ `_ztc`), 510 contacts, byte-sized offline queue, `#mt-`
     channels, rescue copy.
   - **Room server:** diff `RoomServerMesh.cpp` previous→new release and carry the changes into the virtual room
     (`RepeaterRoom.cpp`), which mirrors it by hand.
   - **Kconfig renames:** grep new upstream confs for symbols the fork renamed (`ZEPHCORE_OFFLINE_QUEUE_SIZE` is now
     `ZEPHCORE_OFFLINE_QUEUE_BYTES`); a conf that sets a removed symbol merges cleanly and fails the build.
   - **Version:** `ZEPHCORE_FIRMWARE_VERSION` = `X.Y.Z-ztc.1` (ztc ADR 0020), `releasenotes/RELEASE_NOTES_X.Y.Z-ztc.1.md`;
     keep upstream's `RELEASE_NOTES_X.Y.Z-zephcore.md`.
4. **Line-level audit** (ADR 0031 §4):
   ```sh
   python3 zephcore/scripts/sync_audit.py --old-base <prev-tag> --old-fork fork/dev \
       --new-base X.Y.Z-zephcore --new-fork HEAD
   ```
   It must report nothing outside `docs/zephtacore/sync-audit-allow.txt`. An entry goes there only with its reason
   (upstream now does it, retired on purpose, moved); never to silence a loss.
5. **Verification gate:**
   - Host tests (`python3 tests/run.py run`, plus `--sanitize` on Linux), web tests, `board_manifest.py check`.
   - `--pristine` builds (`--sysbuild` for ESP32): SX126x, LR1110, LR2021, ESP32-S3, ESP32-C6, one untouched
     control board, compile-only `forwarder`.
   - Bench: mixed MC/MT traffic and RX duty cycle on the 3 radio families, ESP32 boot/OTA/USB reboot, nRF52 BLE/power,
     upgrade and rollback on a disposable copy of the node state.
6. **Land:** merge `sync/X.Y.Z` into `fork/dev` (fast-forward; for a rebuild, the `commit-tree` merge of ADR 0031 §2).

---

## 2. Live Seam Inventory (`// ZTC:` / `# ZTC:`)

Every upstream-owned file modified by ZephtaCore is listed here with its reason. Fewer is the direction (ADR 0031 §5); `git diff --diff-filter=M --name-only X.Y.Z-zephcore HEAD` is the ground truth.

| File | Seam purpose | Sidecar / owner |
|---|---|---|
| `AGENTS.md` | Fork addendum pointing to ADR 0031 & this runbook | `docs/adr/ztc/0031-*`, `docs/zephtacore/UPSTREAM_SYNC.md` |
| `docs/adr/README.md` | 1-line link to `ztc/README.md` | `docs/adr/ztc/README.md` |
| `zephcore/CMakeLists.txt` | `include(zephtacore.cmake)` | `zephcore/zephtacore.cmake` |
| `zephcore/zephtacore.cmake` | Compiles CLI sidecar, `MtKeyFile`, `RescueCopy`, `PowerPolicy`, `helpers/meshtastic/*`, `MtRelayPort`, `RepeaterMeshtastic`, `RepeaterRoom`, `RepeaterBbs`, `RepeaterBbsSync` + `helpers/bbs/*`, `RepeaterBbsFeeds` + `ZephyrWiFiStation.c` for feeds-only builds, `adapters/ota/OtaSelfTag.c` | Fork sidecar CMake |
| `zephcore/Kconfig` | `rsource "Kconfig.zephtacore"`, `ZEPHCORE_MAX_UNSYNCED_POSTS` virtual room dep, PSRAM WiFi heap and net buffers for `ZEPHCORE_REPEATER_BBS_FEEDS` (choice default ahead of `Kconfig.zephyr`) | `zephcore/Kconfig.zephtacore` |
| `tests/CMakeLists.txt` | `include(CMakeLists.ztc.cmake)` | `tests/CMakeLists.ztc.cmake` |
| `zephcore/patches/zephyr/0003-lora-sx126x-native.patch` | Per-direction sync words & TX preamble in `sx126x.{h,c}`; bounded BUSY recovery in `sx126x_hal_common.c`; DIO1 read again after each interrupt pass in `sx126x_hal.c`; `sx126x_set_rx_boost()` writes in a reception only | `LoRaRadio.{h,cpp}`, `ztc_sx_hal_tests.cpp` |
| `zephcore/patches/zephyr/0021-lora-radio-hooks.patch` | `lora_radio_rx_survives()`: a failed interrupt read restarts an async reception | `ztc_sx_hal_tests.cpp` (`ZTC-SXHAL-005`) |
| `zephcore/patches/zephyr-new/drivers/lora/native/common/lora_radio_zc.{h,c}` | `preamble_taken_at_ms` | `LoRaRadio.{h,cpp}` |
| `zephcore/patches/zephyr-new/drivers/lora/native/sx126x/sx126x_zc.c` & `sx126x_ext.h` | `sx126x_set_sync_words()`, `sx126x_set_tx_preamble_len()` | `LoRaRadio.{h,cpp}` |
| `zephcore/patches/zephyr-new/include/zephyr/drivers/lora/ztc_lr_duty.h` | LR11xx split preambles, D5 timing, bounded acquisition and deferred floor survey | LoRaRadio, LR11xx driver and HAL, ZTC-LRSYNC-004/005 |
| `zephcore/patches/zephyr-new/drivers/lora/native/common/ztc_lr_sync.h` | Dual RX preamble IRQ, timed sync word and rearm | LR11xx and LR20xx drivers, `ztc_lr_sync_tests.cpp` |
| `zephcore/patches/zephyr-new/drivers/lora/lr11xx/lr11xx_lora.{h,c}` | Checked modem/TX setup (ZTC-LRTX-001), modem config and boost re-applied after a hardware reset, RX boost write checked and repeated at every RX entry (ZTC-LRRX-002), a failed IRQ read at rest is no error (ZTC-LRSYNC-010), failed packet read is an error (ZTC-LRRX-005), sync words, TX preamble | `LoRaRadio.{h,cpp}` |
| `zephcore/patches/zephyr-new/drivers/lora/lr20xx/lr20xx_lora.{h,c}` | Sync words and RX boost on resume after CAD-busy (ZTC-LRRX-003), failed packet read is an error (ZTC-LRRX-006), TX preamble, 2.4 GHz drive limit `max-tx-power-hf-dbm` with its binding property (ZTC-LR20PWR-001) | `LoRaRadio.{h,cpp}` |
| `zephcore/patches/zephyr-new/include/zephyr/drivers/lora/zc_lora_timing.h` | `zc_lora_rx_duty` / `zc_lora_rx_duty_window()` | `LoRaRadio.cpp`, `ztc_*_tests.cpp` |
| `zephcore/adapters/radio/LoRaRadioOps.h` & `radio_ops_{sx126x,lr1110,lr2021}.cpp` | `SyncKind`, `set_sync_words`, `set_tx_preamble_len` | `LoRaRadio.{h,cpp}` |
| `zephcore/boards/{esp32/*,example_board}/partitions.overlay` | `boot_partition` ends where slot0 starts: Zephyr's Espressif tables give it 112–120 KB and these maps put slot0 at `0x10000` (ADR 0001) | `zephcore/scripts/bbs_layout.py` checks it in the release build |
| `zephcore/adapters/radio/LoRaRadio.{h,cpp}` | Dual-protocol sync/preamble/duty window, `RADIO-4` (`_tx_refusal`), `RADIO-8`, deferred floor survey | `Dispatcher` |
| `zephcore/include/mesh/Packet.h` | `FOREIGN_HEADER`, `isForeign()`, `tx_window` | `ForeignTail.h`, `Dispatcher` |
| `zephcore/include/mesh/StaticPoolPacketManager.h` & `.cpp` | `rescheduleOutbound()` (`recontendForeign`) + `MESH-7` recycled slot clearing | `Dispatcher`, `ForeignTail.h` |
| `zephcore/include/mesh/ContentionTracker.h` & `.cpp` | `computeForeignHash32()` + foreign branch in `computePacketHash32()` | `Mesh` |
| `zephcore/include/mesh/Dispatcher.h` & `src/Dispatcher.cpp` | `sendForeign()`, `ForeignTail`, `onRecvForeign()`, `recontendForeign()`, `TxStall`, `ROLE-1`, `RADIO-4` (a refusal is not a busy channel), TX retry of a foreign frame, duty-budget classification of BBS sync | `TxStall.h`, `ForeignTail.h`, `Mesh` |
| `zephcore/include/mesh/Mesh.h` & `src/Mesh.cpp` | `originFloodDelay()`, `relayForeign()`, `moveForeignWindow()`, secondary virtual identity hooks (by slot: virtual room, BBS) | `helpers/meshtastic/*`, `VirtualRoom.h` |
| `zephcore/include/mesh/Utils.h` & `src/Utils.cpp` | Exposes the existing PSA HMAC for authenticated BBS sync frames | `RepeaterBbsSync.cpp` |
| `zephcore/helpers/CommonCLI.cpp` | On-demand factory values (#41) | Upstream PR candidate |
| `zephcore/helpers/BaseChatMesh.{h,cpp}`, `app/CompanionMesh.{h,cpp}` | Prefer eligible Meshtastic contacts on replacement and on load | ztc ADR 0051 |
| `zephcore/helpers/BaseChatMesh.cpp` | Protect recently heard room and BBS contacts during replacement | `helpers/bbs/BbsContact.h` |
| `zephcore/boards/*/{heltec_t114,heltec_t096,heltec_t1,gat562_30s,heltec_wireless_tracker_v2,xiao_esp32c3,xiao_esp32c6,lilygo_tlora_c6,xiao_mg24}/board.conf` | `CONFIG_ZEPHCORE_MAX_CONTACTS`: check at each sync that upstream's default did not lower it | ztc ADR 0032 |
| `zephcore/src/main_companion.cpp`, `zephcore/app/RepeaterMesh.h` | Shared Public key, BBS summary, offline maintenance and OTA exclusion | `helpers/PublicChannel.h`, `helpers/bbs/BbsAnnouncements.h` |
| `zephcore/helpers/BaseChatMesh.cpp` | `MESH-9` (`_pendingLoopback`) | Upstream PR candidate |
| `zephcore/helpers/MeshTimeSync.h` | `shiftWallStamp()` | Repeater/companion time shift |
| `zephcore/helpers/NodePrefs.h` & `PrefsJson.cpp` | `ping`, `fw`, `mtfw`, `vroom`, `bbs`, `mt`, wake-capped `auto_shutdown_mv`, NaN-safe `saneRadio()`, repeater advert intervals (ztc ADR 0048) | `PrefsJson_ztc.h`, `AutoShutdownCli.h`, `MtConfig.h` |
| `zephcore/helpers/CommonCLI.{h,cpp}` | BBS flash pause/resume (also before `start gdfu`), `bool savePrefs()`, `replyIfUnsaved()`, `zcmd` help/dispatch hook, companion validation, `cli_parse` time check, `password` refuses the virtual room's password | `CommonCLI_ztc.cpp`, `ZCommand.h`, `cli_parse.*`, `cli_reply.h` |
| `zephcore/helpers/ClientACL.{h,cpp}` & `boot_prefs.h` | Configurable ACL filename (`/room_acl`), boot buzzer gate restore | `VirtualRoom.h`, `RepeaterRoom.cpp` |
| `zephcore/adapters/datastore/{IdentityFile.cpp,ZephyrFsFormat.*,ZephyrDataStore.*}` & `RepeaterDataStore.*` | Unreadable identity guard, role-change volume preservation (ztc ADR 0042), settings region opened on every boot (`SettingsStore`), `MtKeyFile`, `RescueCopy`, contact chunk conversion and unread-contact guard (ztc ADR 0032), unread-channel guard, room and BBS identities, `/bbs` excluded from generic format | `MtKeyFile.*`, `RescueCopy.*`, `RescuePolicy.h`, `ContactChunks.*`, `ChannelFile.*` |
| `zephcore/adapters/ota/{wifi_ota,ble_ota}.c`, `build.sh` | Bound internal uploads, check `ZTCOTA1:` board/slot0 compatibility tag (BLE: `ZTC-OTA-002`), discard the rest of a failed upload (`ZTC-OTA-003`), and check packaged flash geometry; no `-update.bin` or `-gdfu.zip` for a BBS partition map | `bbs_layout.py`, `OtaCompat.h`, `OtaSelfTag.c`, ztc ADR 0042 |
| `zephcore/src/main_kiss_modem.cpp`, `docs/kiss_modem_protocol.md` | The SetTxPower byte is signed (`ZTC-KISS-001`); the role change keeps all volumes (ztc ADR 0042) | Upstream PR candidate (the power byte) |
| `zephcore/adapters/wifi/ZephyrWiFiStation.{h,c}` | `zc_wifi_station_is_started()`; a second `zc_wifi_station_start()` is ignored (the BBS feeds share the uplink's station) | `RepeaterBbsFeeds.cpp` |
| `zephcore/adapters/board/zephyr_poweroff.{c,h}` & `app/PowerPolicy.{h,cpp}` | `zephcore_power_off_low_battery()`, `ZEPHCORE_BATTERY_WAKE` LPCOMP prep, `msUntilNextCheck()`, `AutoShutdownCli` | `AutoShutdownCli.h` (ADR 0017) |
| `zephcore/app/RepeaterMesh.{h,cpp}` & `RepeaterUplink.cpp` | Meshtastic repeater hooks, `mc.fw.*` firewall, `#pong` ping bot, virtual room and BBS secondary identities, `setperm` role 0 also removing the key from the room ACL, sender looked up again after a remote command, BBS sync TX accounting, `mc.neighbors`, `zc.stats`/`zc.tx.stalls`, rescue note, `uplink` reply cap, advert timer jitter | `AdvertJitter.h`, `MtRelayPort.{h,cpp}`, `RepeaterMeshtastic.cpp`, `RepeaterRoom.cpp`, `PingBot.h`, `McFirewall.h`, `RxStats.h`, `VirtualRoom.h` |
| `zephcore/app/RoomServerMesh.{h,cpp}` | Read-only guest reply/ACK, failed-login limit under `allow_read_only`, sender looked up again after a remote command, `timeSyncTick()` post/sync cursor shift, `zc.stats`/`zc.tx.stalls`, rescue hooks | `ZInfo.h`, `TxStall.h`, `MeshTimeSync.h` |
| `zephcore/adapters/mqtt/ZephyrMQTTPublisher.{h,c}`, `app/ObserverMesh.cpp` | `mqtt_publisher_set_topics()`: `set mqtt.iata` reaches the publisher (`ZTC-MQTT-001`); a reconnect request ends the retry backoff (`ZTC-MQTT-002`) | Upstream PR candidate |
| `zephcore/adapters/ota/wifi_ota.c` (the `/identity` reply) | Node name escaped with `meshcore_json_escape()` (`ZTC-MQTT-003`) | Upstream PR candidate |
| `zephcore/src/server_main_common.cpp` | External BBS first-boot volume preservation and server `PowerPolicy` tick/wake (`ZEPHCORE_BATTERY_WAKE`) and `RescueCopy` boot sync/format preservation/command follow | `PowerPolicy.{h,cpp}`, `RescueCopy.{h,cpp}` |
| `zephcore/helpers/LoRaConfig.h` & `zephcore/Kconfig` | Meshtastic CR=6 default, byte-budget `ZEPHCORE_OFFLINE_QUEUE_BYTES` (ADR 0030), `DT_HAS_COMPAT` `ZEPHCORE_UI_JOYSTICK` | `zephcore/Kconfig` |
| `zephcore/boards/common/nrf52_partitions_sdv{6,7}.dtsi`, `.github/workflows/build.yml` | Expose the application origin and compile the internal reservation profiles without packaging | `bbs_lite.conf`, `bbs_lite.overlay` |
| `zephcore/app/CompanionCLI.h`, `CompanionMesh.{h,cpp}`, `VContact.cpp`, `src/main_companion.cpp` | Byte-budget `OfflineQueue`, `mc.neighbors`, `#pong`, MT channels (`CompanionMeshtastic`), `ZCommand`, notice stream, BBS direct-route recovery, modem frames and `@B1:` demux, BBS modem repeater commands (reply redirect in `writeFrame`/`sendPush`, response, trace and CLI hooks) | `CompanionMeshtastic.cpp`, `CompanionBbsModem.cpp`, `OfflineQueue.h`, `McNeighbours.h`, `CliReplay.h` (remote CLI replay guard), `meshtastic/MtContactRekey.h` (contacts after a new identity) |
| `zephcore/adapters/ble/ZephyrBLE.{h,cpp}`, `adapters/usb/ZephyrCompanionUSB.{h,cpp}` | `zephcore_ble_get_passkey()` and `zephcore_usb_companion_is_text_session()`, removed upstream in 1.19.2 | `main_companion.cpp`, joystick `system.cpp` |
| `zephcore/adapters/ble/{ZephyrBLE.{h,cpp},ble_gatt_layout.cpp,ble_internal.h}` | BBS modem GATT service and its second link (`ZEPHCORE_COMPANION_BBS_BLE`) | `CompanionBbsModem.cpp` |
| `zephcore/adapters/ble/ZephyrBLE.{h,cpp}`, `src/main_companion.cpp`, `app/CompanionMesh.cpp` (device info), `helpers/ui*/` (`display.*`, `ui_pages.*`, `ui_task.*`, `ui_mesh_actions.*`, `ui_headless_stubs.c`, `joystick_*`, `screens/system.cpp`), `Kconfig` | Random BLE PIN on a node with a screen, and where it is shown (ztc ADR 0053) | `helpers/BlePasskey.h` |
| `zephcore/helpers/ui*/` (`display.*`, `ui_pages.*`, `ui_task.*`, `ui_mesh_actions.cpp`, `joystick_ui_hooks.cpp`, `ui_headless_stubs.c`) | Repeater/companion dashboard metrics, Meshtastic node count & packet summary | `helpers/ui/ui_dash.h` |
| `zephcore/helpers/ui-joystick/screens/contacts.cpp` | No path menu for a Meshtastic contact | `CompanionMeshtastic.cpp` |
| `zephcore/adapters/usb/ZephyrCompanionUSB.{h,cpp}` | Text CLI lines of up to 255 characters, a longer one refused instead of cut | `adapters/usb/cli_text_line.h` |
| `zephcore/CMakeLists.txt`, `cmake/zephyr_patches.cmake`, `scripts/board_manifest.py`, `boards/*` | Firmware version `"1.19.2-ztc.1"` (ADR 0020), auto-enabled `wifi_companion_zephtacore` & `zephcore,companion-uart` confs, patch lock, `zephtacore` manifest variant, 510 contacts, LPCOMP battery-wake, I2C BMP388 guard | `boards/common/zephtacore*.conf`, `wifi_companion_*` |
| `tests/CMakeLists.txt`, `tests/support/dispatcher_fixture.h`, `tests/support/lfs/host_fs.*` | Include `CMakeLists.ztc.cmake`; failing flash reads; foreign-frame fixture hooks (all 7 modified upstream test suites split into `ztc_*_tests.cpp`; obsolete `test_flashsize_choice.py` dropped on Zephyr `add26c03`) | `tests/CMakeLists.ztc.cmake`, `tests/unit/ztc_*_tests.cpp`, standalone `tests/unit/*.cpp`, `tests/harness_tests/test_oled_gate.py` |
| `build.sh`, `gen_provider_catalog.py`, `.github/workflows/{build,tests,pages}.yml` | Separate BBS lab downloads, per-target layout fixtures, build failure exit, `published_variants` (`zephtacore`, and the repeater-only `zephtacore-bbs` of six boards, checked with `bbs_layout.py --experimental`) & SHA-256 catalog digests, `zephtacore` prerelease/Pages deploy, informational MeshBench jobs (`schedule`/`workflow_dispatch` `soak`, ELF `memory.json` capture) in `tests.yml`, `host-tests` release gate in `build.yml`, web & harness CI jobs alongside `forwarder`, `bbs_modem` and `bbs_feeds` compile checks | `custom_builder_web/`, `tests/web/`, `tests/meshbench/`, `.github/workflows/pages.yml` |
| `zephcore/app/ForwarderMesh.{h,cpp}`, `SensorMesh.{h,cpp}` | `bool savePrefs()` and `formatNeighborsReply(reply, cap)` to match the fork's `CommonCLICallbacks`; `SensorMesh` looks the sender up again after a remote command | `CommonCLI.h` |
| `zephcore/helpers/sensors/LPPDataHelpers.h` | Humidity read in 0.5 % steps, as it is sent | `ztc_sensor_tests.cpp` (`ZTC-SENSOR-002`) |
| `README.md`, `SECURITY.md`, `LICENSE`, `.gitignore` | Fork identity, licence split (Apache-2.0 Zephyr code), ignores | `README.es.md`, `LICENSE-Apache-2.0.txt` |
| `docs/{ARCHITECTURE,BUILDING,CLI_commands,DESIGN,PROVIDER_CATALOG}.md` | Pointers and CLI reference for behaviour the fork changes | `docs/zephtacore/` |

*(Sidecars in `zephcore/app/`: `MtRelayPort.{h,cpp}`, `RepeaterMeshtastic.cpp`, `RepeaterRoom.cpp`, `RepeaterBbs.cpp`, `RepeaterBbsSync.cpp`, `RepeaterBbsFeeds.cpp`, `CompanionMeshtastic.cpp`, `CompanionBbsModem.cpp`.)*

---

## 3. Upstream PR Backlog (`liquidraver/ZephCore`)

- **ESP32 boot partition** (1.19.2 and `origin/dev` 8f64b79d0): Zephyr `ca4d48e76` grew `boot_partition` to 112–120 KB, over
  slot0 at `0x10000`. MCUboot still fits (under 52 KB), but the link no longer stops it at 64 KB.

Generic improvements currently carried in ZephtaCore that do not depend on Meshtastic and should be upstreamed as small, independent PRs to shrink the fork's footprint (note: ztc ADR 0018 `HEADER_ERR` rejection, `RADIO-5` LR20xx TCXO fallback and Zephyr `add26c03` `MMU_PAGE_SIZE=0x10000` are already resolved in `1.18.3-zephcore`):

- **LR11xx IRQ acknowledgement** Preserve terminal events raised after the snapshot with the existing selective clear helper. See [forced IRQ race](lr-rx/STABILITY.md).
- **SX126x late interrupt** `sx126x_hal_dio1_irq_enable()` runs the interrupt work again while DIO1 is still high, as the LR11xx and LR20xx do: an event between GetIrqStatus and ClearIrqStatus leaves no edge (`ZTC-SXHAL-003`). Also for Zephyr. Missing in `origin/dev` on 2026-12-23.
- **Reception after a bus error** `lora_radio_rx_survives()` (`lora_radio.c`, all native radios): one failed read or clear of the interrupt status put the chip to sleep and dropped the callback, and nobody listened until the next transmit (`ZTC-SXHAL-005`). Missing in `origin/dev` on 2026-12-23.
- **SX126x BUSY recovery** `sx126x_hal_wait_busy()` and `sx126x_hal_wakeup()` called each other without end while BUSY stayed high; the recovery now sends one wake edge and returns `-ETIMEDOUT` (`ZTC-SXHAL-001`). Also in `origin/dev` on 2026-12-23.
- **LR11xx TX setup** Propagate SDK errors before SetTx, including packet RAM and IRQ setup. See [TX experiments](lr-rx/TX.md).

1. *(upstream in 1.19.2: `oled_power.c` is gone)*
2. **Bounds & pool hygiene fixes (`429894aa`):** `BaseChatMesh::importContact` pending loopback overwrite guard (`MESH-9`) and `StaticPoolPacketManager::allocNew` recycled-slot clearing (`MESH-7`). `MESH-4` and `MESH-13` are upstream since 1.19.2.
3. **Dispatcher expiry deadline (`ROLE-1`, `3e66ddb1`):** `Dispatcher::msUntilNextMaintenance()` when `!_radio->isTxActive()`. The TX wake part is upstream since 1.19.2 (`notifyNextDue()`).
   - Over the duty budget the wake is for the next own admin packet when it is due before the refill (`ZTC-DISPATCH-020`); upstream asks for the refill only and drops the sooner wake.
   - `Dispatcher::msUntilNextMaintenance()` TX expiry deadline (`ROLE-1`, `3e66ddb1`) when `!_radio->isTxActive()`.
4. **`LoRaRadio` refusal and RSSI fixes (`RADIO-4`, `RADIO-8`):**
   - `txStartRefusal()` (`RADIO-4`) so driver errors do not increment LBT starvation / relax adaptive CAD.
   - Remove duplicate `_last_rssi`/`_last_snr` write in `LoRaRadio::rxCallbackStatic()` (`RADIO-8`: single writer in `recvRaw()`).
   - `.busy_when_contended = true` in `lr11xx_lora.c` and `lr20xx_lora.c` (`RADIO-10`, `3e66ddb1`): a header can arrive while the IRQ work holds the lock and has not set `rx_packet_active` yet; SX126x already answers "receiving" there.
   - `lr11xx_rx_read()` and `lr20xx_rx_read()` ignored a failed SPI read of the packet status and content and delivered what the buffer held (ZTC-LRRX-005, -006).
5. **`CommonCLI` `savePrefs()` error propagation + NaN-safe `saneRadio()` + boot buzzer restore (`a40d9d61`):** `bool savePrefs()` + `replyIfUnsaved()` so failed flash writes do not report `OK`, NaN-safe `freq` range check in `PrefsJson::saneRadio()`, and restoring `buzzer_quiet` in `boot_prefs.h`.
6. **Storage safety fixes (`IdentityFile`, `ZephyrDataStore`; the atomic `"w"` mode of `ZephyrFS` is upstream since 1.19.2):** unreadable-file guards in `IdentityFile.cpp`, and the `MAX_ADVERT_PKT_LEN` bound on the length read from flash in `ZephyrDataStore::getBlobByKey()` (`97276ae1`).
6b. **CLI input checks (range checks of `lat`, `lon` and `int.thresh` are upstream since 1.19.2) (`a40d9d61`):** `clock sync` refuses `0xFFFFFFFF` (the `+ 1` wraps to 0 past the build-epoch floor); `sf`/`cr` range-checked before the `uint8_t` cast (`tempradio`, `set radio`); negative `advert.interval`/`flood.advert.interval` refused; a companion answers `Error: not supported on companion` to `password`, `guest.password` and the advert intervals it does not store; the unknown-key `get` reply bounded by `replyCap()`; `set radio` error text from `ZC_RADIO_BW_RANGE_STR`.
7. **Server & uplink polish:**
   - `ZephyrMQTTPublisher.c` / `ObserverMesh.cpp`: `set mqtt.iata` rebuilt the topics of the mesh only; the publisher kept its boot copies until a restart (`ZTC-MQTT-001`). `backoff_sleep()` ignored a reconnect request for up to 300 s (`ZTC-MQTT-002`). Both missing in `origin/dev` on 2026-12-29.
   - `wifi_ota.c`: escape the node name in `/identity` with upstream's `meshcore_json_escape()` (`ZTC-MQTT-003`). Missing in `origin/dev` on 2026-12-29.
   - `RoomServerMesh`: ACK and reply `"Error: room is read-only"` when a guest attempts to post so companion apps stop retrying (`c6e4958c` drops without ACK).
   - `RoomServerMesh::timeSyncTick()`: shift `posts[k].post_timestamp`, `client->extra.room.sync_since`, and `push_post_timestamp` on a forward time-sync step.
   - `RoomServerMesh::onAnonDataRecv()`: count a wrong non-blank password under `allow_read_only`, and with the limit spent give guest access without comparing passwords.
   - `RepeaterMesh`, `RoomServerMesh`, `SensorMesh::onPeerDataRecv()`: look the sender up again after `handleCommand()`; a `setperm` that removes a client shifts the ACL and the reply went to another one.
   - `wifi_ota.c`: Zephyr's HTTP server goes on delivering the body after an error response, and the handler took the rest as a new image: written from the start of slot1, marked for upgrade and rebooted (`ZTC-OTA-003`). Missing in `origin/dev` on 2026-12-29.
   - `main_kiss_modem.cpp`: the SetTxPower byte was clamped to 30 as unsigned, so -9 dBm became the maximum power; MeshCore passes it to `setTxPower(int8_t)` (`ZTC-KISS-001`). Missing in `origin/dev` on 2026-12-29.
   - `RepeaterUplink`: bound `handleUplinkCommand()` replies with `cap` instead of `CLI_REPLY_SIZE`.
   - `LPPData::getMultiplier()`: humidity is 2, not 10 (`LPP_RELATIVE_HUMIDITY_MULT`); a sensor alert compared a fifth of the reading. MeshCore has the same 10.
8. **Build, DTS & board ergonomics:**
   - `cmake/zephyr_patches.cmake`: `file(LOCK ...)` guard so concurrent `west build` invocations sharing one Zephyr checkout do not race on patch application.
   - `boards/common/sensors-i2c.dtsi` (+ `lilygo_techo.dts`): do not auto-probe `bosch,bmp388` at `0x77` because its Zephyr driver soft-resets `0x7E` before reading chip ID.
   - `CMakeLists.txt` + `thinknode_m9/board.overlay`: `zephcore,companion-uart` chosen node auto-enabling `serial_companion.conf`.
   - Heltec V3, V4, V4.3, V4 R8 and Wireless Tracker V2 device trees: `ESP32_GPIO_SLEEP_HOLD_EN` on the display's reset line. It floated in light sleep while the panel kept its supply (#178).
   - `zephcore/Kconfig` + `gat562_30s` / `wio_tracker_l1_1w` Kconfigs: `ZEPHCORE_UI_JOYSTICK` default driven from `$(dt_nodelabel_enabled,joystick_up)`.
9. **Future generic feature candidates:** Byte-sized companion offline queue (ADR 0030), 510 contacts, pinned RX duty-cycle window unit tests (`tests/unit/ztc_lora_timing_tests.cpp`, see [rxduty-sleep-window.md](rxduty-sleep-window.md)), low-battery LPCOMP auto-shutdown/wake on `gat562_30s` & `promicro_sx1262` (ADR 0017), `RescueCopy` (ADR 0021).
10. *(upstream in 1.19.2: LBT floor of 16, liquidraver/ZephCore#137)*
11. **Open upstream PRs the fork already carries:** liquidraver/ZephCore#125 (held reply), #126 (contact dump stays with the asking client), #127 (`ro.password` change revokes its logins; the fork also covers the sensor), #128 (pending ACK keyed by the peer; the fork also covers Meshtastic DMs, the BBS modem and contact replacement). Take upstream's once merged and keep the fork's extra paths. Candidate, not sent: `CompanionMesh::deleteContact()` with `helpers/ListCursor.h` (joystick deletion saved, no contact skipped in a dump). Candidate, not sent: the random BLE PIN of ztc ADR 0053, which upstream ZephCore lacks and MeshCore has.
