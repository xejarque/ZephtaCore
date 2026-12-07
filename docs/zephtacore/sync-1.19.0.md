# ZephCore 1.19.0 sync plan

**Inputs:** upstream `1.18.3-zephcore` (`c6e4958c`), `1.19.0-zephcore` (`0076c921`), and ZephtaCore `dev` (`e39074d5`). The old tag is the merge base. Integrate with a real two-parent merge on `sync/1.19.0`, not a rebuild or a squash. Target: `1.19.0-ztc.1` on `xejarque/ZephtaCore:dev`; merging the PR and publishing the release are separate steps.

## Upstream inventory (39 paths)

Counts are unique and refer to the endpoint diff, not the sum of per-commit stats. All seven non-merge commits are included: `27e75940` (GDFU), `388a5e92` (companion serial), `7dc2dbc3` (trace hop cap/room deduplication), `53a4b05d` (RouteHold), `76c473af` (version/notes), `62073a26` (MeshCore parity fixes), and `0076c921` (ACK follow-ups).

| Area | Incoming behavior and necessary reconciliation | Paths (relative to repository root) |
| --- | --- | --- |
| Direct messages, routing, ACKs (7) | Keep a proven route for the eight most recently tracked peers; release after two unacknowledged sends, an explicit reset or a missed ACK indication. Flood a repeat ACK once, prioritize flooded ACK/PATH relays, use the increased flood ACK wait, and cap trace hops. Preserve fork contact handling, foreign-frame scheduling/CAD, and the existing MeshCore hop bound. | `zephcore/app/CompanionMesh.cpp`, `zephcore/app/CompanionMesh.h`, `zephcore/helpers/BaseChatMesh.cpp`, `zephcore/helpers/BaseChatMesh.h`, `zephcore/helpers/RouteHold.h`, `zephcore/src/Mesh.cpp`, `tests/unit/route_hold_tests.cpp` |
| Concurrent companion transports (3) | Reply to the requesting BLE, USB or Wi-Fi client; mirror opportunistically without allowing another transport to block or duplicate delivery. Keep unsolicited messages/notices broadcast and preserve the fork's notice stream and web tools. | `zephcore/app/CompanionSerial.h`, `zephcore/helpers/MultiSerialInterface.h`, `tests/unit/companion_serial_tests.cpp` |
| Roles, ACL, CLI and settings (9) | Match standalone room request dedup in the virtual room. Refuse an unknown key when all ACL slots are admins, reject invalid `setperm` prefixes, and preserve established privileges on guest login. Add repeater `ro.password` and distinct password validation; preserve read-only/guest eviction and persistence boundaries, fork CLI hooks, rescue copy, and save-error propagation. On supported nRF52 GDFU bootloaders, `start ota` returns the target ID before reboot. | `zephcore/app/RepeaterMesh.cpp`, `zephcore/app/RoomServerMesh.cpp`, `zephcore/helpers/ClientACL.cpp`, `zephcore/helpers/ClientACL.h`, `zephcore/helpers/CommonCLI.cpp`, `zephcore/helpers/NodePrefs.h`, `zephcore/helpers/PrefsJson.cpp`, `tests/unit/client_acl_tests.cpp`, `tests/unit/prefs_json_tests.cpp` |
| Input validation (5) | Drop invalid UTF-8 messages/commands, preserve valid text, and expose upstream error flag `0x100` for repeater/room, including the virtual room where it has the same receive path. Reject non-geographic GPS coordinates and report `rej coord`. Keep binary and fork-specific traffic outside the text filter. | `zephcore/helpers/TxtDataHelpers.h`, `zephcore/helpers/gps_guard.cpp`, `zephcore/include/mesh/Dispatcher.h`, `tests/unit/gps_guard_tests.cpp`, `tests/unit/helper_tests.cpp` |
| Radio defaults and boards (7) | Carry the upstream SX1262 adjacent-channel fix (register `0x8B5`) as a capability default and remove redundant overrides without losing unrelated fork board settings. Verify it does not affect LR radios. | `zephcore/Kconfig`, `zephcore/boards/esp32/heltec_wifi_lora32_v4/board.conf`, `zephcore/boards/esp32/heltec_wifi_lora32_v43/board.conf`, `zephcore/boards/esp32/heltec_wifi_lora32_v4_r8/board.conf`, `zephcore/boards/esp32/heltec_wireless_tracker_v2/board.conf`, `zephcore/boards/nrf52840/heltec_t096/board.conf`, `zephcore/boards/nrf52840/rak3401_1watt/board.conf` |
| Host integration (4) | Register the new suites, keep fork suites, and carry the identity and filesystem host boundary changes plus companion/contact regressions. | `tests/CMakeLists.txt`, `tests/support/identity_utils_boundary.cpp`, `tests/support/zephyr/fs/fs.h`, `tests/unit/chat_contacts_tests.cpp` |
| Version and documentation (4) | Keep upstream notes intact; set the fork version, add separate fork release notes, and reconcile architecture and CLI docs without dropping fork sections. | `zephcore/CMakeLists.txt`, `docs/ARCHITECTURE.md`, `docs/CLI_commands.md`, `releasenotes/RELEASE_NOTES_1.19.0-zephcore.md` |

## Integration and verification gates

1. Run baseline host and web tests against the frozen fork commit. In the merge, resolve the five preview conflicts (`ARCHITECTURE.md`, `CLI_commands.md`, firmware CMake version, `CompanionMesh.cpp`, and `CommonCLI.cpp`) by intent, not wholesale side selection. Review cleanly merged fork seams as well: virtual room, Meshtastic concurrency/windows, compact touchpoints in CLI/ACL/storage, fork build variants and CI. Verify the west pin and patch inputs do not change unless required by the merged code.
2. Reconcile all 39 paths against the candidate and run `sync_audit.py` with the frozen refs. Every genuinely superseded or moved line must have a reason; a conflict-free merge or count of paths is not acceptance evidence by itself. Update the seam inventory and set `1.19.0-ztc.1` with its own notes.
3. Run host tests (including sanitizers on Linux), web tests, manifest and patch validation. Build changed board/role combinations and representative pristine SX126x/LR1110/LR2021/ESP32-S3/ESP32-C6 images plus an unchanged control and compile-only `forwarder`; ESP32 repeater builds use sysbuild. Report RAM/flash deltas for changed common paths against a matched baseline where builds are available.
4. Bench before release (not covered by the host suites):
   - Companion: confirm one flooded ACK on repeat, route recovery after missed ACKs, and attribution to the original peer after the contact list changes while an ACK is pending. Exercise BLE/USB/Wi-Fi with one blocked client: replies reach the requesting app once and unsolicited events still fan out.
   - Rooms and repeater: exercise access tiers, duplicate requests, and a full admin-only ACL on the standalone and virtual room paths. Confirm rejected input does not advance replay state and a failed preference save is reported as unsaved.
   - Radios and updates: exercise mixed MeshCore/Meshtastic RX duty cycle and CAD on all three radio families, ESP32 boot/OTA/USB reboot, and nRF52 BLE/power and GDFU target ID/reboot. Upgrade and roll back using a disposable state snapshot; verify identity, preferences, contacts, and pairing.
   Do not equate host/build success with hardware coverage.
5. Push only the sync branch and open a PR against fork `dev` with exact check outcomes and outstanding bench work. Preserve merge ancestry; do not squash or rebase the sync. Do not publish a release or merge the PR during this task.

## Review and fixes (2026-12-07)

**Correction.** The first version of this sync replaced upstream's `AckEntry::contact_idx` with a peer key and recorded it as an upstream change. 1.19.0 still uses `contact_idx`. The replacement and its `reset_path` addition were reverted; the change is proposed upstream.

| Finding | In the fork | Upstream PR |
| --- | --- | --- |
| A stored room post cut at 151 bytes can split a character, and 1.19 receivers drop it | Fixed, standalone and virtual room | [#124](https://github.com/liquidraver/ZephCore/pull/124) |
| A held reply dropped with its client left the queued message to be confirmed by another app | Fixed | [#125](https://github.com/liquidraver/ZephCore/pull/125) |
| A command from a second app moves a running contact dump to it | Open | [#126](https://github.com/liquidraver/ZephCore/pull/126) |
| Read-only logins survive a change of `ro.password` until reboot | Open | [#127](https://github.com/liquidraver/ZephCore/pull/127) |
| A pending ACK is tied to a contact slot that `removeContact()` can shift | Open (upstream behaviour kept) | [#128](https://github.com/liquidraver/ZephCore/pull/128) |
| The web restore could leave the default admin password under the distinct-password rule | Fixed (fork only) | not applicable |

A backup whose admin and guest passwords are equal restores the admin password and reports the guest one as refused, leaving it empty (on a repeater: open guest access). Set a different guest password afterwards.

Checks after the fixes: host 517/517 and web 133/133 on macOS (no sanitizers), `sync_audit.py` clean; pristine builds of `t1000_e`, `thinknode_m1`, `rak4631` and `heltec_wifi_lora32_v3` companions and `rak4631` repeater and room server. The other builds recorded in `odd/tasks/zephcore-1.19.0.md` predate the fixes. RAK4631 companion against `e39074d5`: +2,096 B flash, +512 B RAM.

**Hardware (T1000-E and ThinkNode M1, 2026-12-07/08).** Run on a local test build of this branch plus the unmerged chunk-file contacts commits (ADR 0032), not on the PR head alone.

- Direct messages both ways: 6 of 6 delivered once and acknowledged; first send by flood, later ones direct; `reset_path` returns to flood, then direct. The flood wait was 6500 ms (24 airtimes).
- Room server on the M1, T1000-E as member: without the post cut a 155-byte post with a two-byte character across byte 151 never arrived; with it, it arrived as 150 bytes.
- T1000-E contacts under ADR 0032: 510 restored over USB and kept across a reboot; 161 contacts written by a build without it migrated with none lost.
- A UF2 update from the chunk-file build to this branch alone hides the contacts, and the left-over chunk files take most of the 128 KB `/lfs` (only 161 of 340 re-added contacts were stored), as ADR 0032 warns.

Not run: multi-hop route hold, lost-ACK repeat, concurrent apps, access tiers, GDFU, ESP32.
