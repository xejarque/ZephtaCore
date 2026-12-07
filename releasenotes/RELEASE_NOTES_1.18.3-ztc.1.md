# ZephtaCore 1.18.3-ztc.1

Built on **ZephCore `1.18.3-zephcore`** (`c6e4958c`) and Zephyr `add26c03`.

## Upstream ZephCore `1.18.3` Changes Included

- **LoRa & LBT contention:** Adopts upstream `1.18.3` `LbtBackoff` (`lbtBackoffSlots`, reception-end counting, retry on RX end), `cad.ceiling` (5–59 s, default 15 s, without interrupting an active reception), and `lbt.stats`. Retires `backoff.multiplier` and legacy reactive per-dupe backoff on MeshCore frames; Meshtastic frames keep their dedicated `mt::TxWindow` re-contention (`Dispatcher::recontendForeign()`, ADR 0028).
- **Shared radio core & drivers:** Built on `lora_radio_zc` shared operation handling across SX126x, LR11xx, and LR20xx; LR20xx driver v2.1.0 + PRAM `0x16` + TX power tables; retained Heltec `0x08B5` RX workaround across sleep.
- **Mesh, security & roles:** Repeater `twin.guard` (default on), `MacFailThrottle` per-source decryption rate limit, `Identity::isSmallOrder()` rejection, login/replay hardening, and upstream `forwarder` two-radio role (compile-tested in CI; excluded from release binaries).
- **Clock, GPS & companion:** Backward clock steps slew at 11/12 speed (`ADR 0013`) instead of blocking; adds `advert.loc`, `gps firstfix`, `ble.name`, deferred BLE OTA UI notifications, and route resend fix.
- **Hardware & build:** T-Impulse Plus charger/GPS/USB fixes, RAK slot power cut, sensecap_solar PWM LED, Wi-Fi station reconnect backoff, KISS v2 capabilities, catalog-free self-registering host test runner (`TEST(...)`), and Zephyr `add26c03` devicetree flash-size handling (`MMU_PAGE_SIZE=0x10000` in Kconfig, removing the obsolete `CONFIG_ESPTOOLPY_FLASHSIZE_*` guard test).

## ZephtaCore Features Preserved

- **Meshtastic Bridge (Companion & Repeater):** Dual-sync-word reception and queuing on the shared radio (`Packet::FOREIGN_HEADER` + `ForeignTail`), PKI DMs (`mtkeys`), NodeInfo/Position/Telemetry/Traceroute (`mt.trace`), `mt.zerohop`, `#mt-*` channels in the companion app, `mt.neighbors` / `mc.neighbors`, `mt.fw.*` / `mc.fw.*` receive limits, and `#bot`/`Bots` ping bot.
- **Virtual Room Server (`mc.room.*`) & Extension CLI (`mt.*`, `mc.*`, `zc.*`):** Secondary room identity/ACL on repeaters and structured `help` tree.
- **Reliability & Hardware:** Settings NVS rescue copy (`zc.rescue`, ADR 0021), atomic `ZephyrFS` writes, LPCOMP battery-wake low-battery shutdown (`gat562_30s`, `promicro_sx1262`, ADR 0017), 510 contacts on capable boards, byte-budget companion offline queue (`CONFIG_ZEPHCORE_OFFLINE_QUEUE_BYTES`, ADR 0030), e-paper MeshCore/Meshtastic dashboard, and ZephtaCore Web Builder & Flasher (`custom_builder_web/`).

## What changes for users of 1.18.2-ztc.4

- **Busy channel, MeshCore packets:** they now follow upstream's listen-before-talk retry (`LbtBackoff`, `cad.ceiling`)
  instead of the fork's re-draw of ztc ADR 0019, which now applies to Meshtastic frames only. `get/set backoff.multiplier`
  is gone and a saved value is ignored.
- **Receive limits (`mc.fw.*`):** a flood REQ, RESPONSE, TXT_MSG, PATH or ANON_REQ addressed to this repeater, or to its
  virtual room, is no longer screened: upstream keeps every packet for this node before any filter runs.
- **Virtual room login:** a password login only raises a known client's role, never lowers it, as upstream's room server
  does. A client is lowered by `mc.room.access readonly|private`, not by logging in with a weaker password.
- **510 contacts:** going back to a firmware with fewer contacts keeps only the first ones it loads; the rest are lost at
  its next save.

## New: BBS on the repeater (ztc ADR 0032)

- A repeater on a board with a `/bbs` flash volume (today the Heltec WiFi LoRa 32 V4.3) can host a BBS: a second chat
  contact, "<name> BBS", with boards, private mail, user list, node status, bulletins, wall and polls, in Spanish or
  English. Any MeshCore app talks to it in plain text; clients can use the `@B1:` protocol. It is off until
  `mc.bbs.enable on`; see `mc.bbs.*` in the CLI reference.
- **Heltec V4.3: one flash over USB is needed.** The partition table changes (two 5.75 MB app slots, a 4.05 MB
  `/bbs` volume at `0xB90000`); an OTA update cannot change it. `storage` and `/lfs` keep their place, so settings
  and keys stay unless the chip is erased.
- The BBS answers only users whose advert it has heard since it started: after a repeater reboot, a user may need to
  send an advert before the BBS replies. A busy BBS leaves some messages unanswered (16, then one every 4 s).
- A factory reset also erases `/bbs`.
- **Games:** chess and checkers against another user or the BBS bot (either colour), and text doors (Wordle, Hangman,
  Blackjack, Trivia) with a Hall of Fame. A user may have 4 active matches per game; door points are capped at 100
  a day. A read-only or private BBS lets only users with write access play doors. Not yet tested on hardware.
- **Phase 1 BBS data is kept:** `/bbs/users.dat` from an earlier ztc build is converted on the first start.
- **Companion BBS modem (opt-in build):** a companion built with `boards/common/bbs_modem.conf` accepts a second
  BLE connection for a BBS client (`zephcore/tools/retro_bbs_web/`) next to the MeshCore app. Release binaries do not
  include it. Not yet tested on hardware.

## Sync Architecture (ADR 0031)

- Rebuilt onto `1.18.3-zephcore` with a Thin-Seam & Sidecar layout (`zephcore/zephtacore.cmake`, `tests/CMakeLists.ztc.cmake`, `docs/adr/ztc/`, `docs/zephtacore/UPSTREAM_SYNC.md`) leaving upstream MeshCore-ported files and upstream unit test suites free of fork feature bloat.
