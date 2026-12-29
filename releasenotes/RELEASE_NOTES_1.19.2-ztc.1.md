# ZephtaCore 1.19.2-ztc.1

Everything in [ZephCore 1.19.2](RELEASE_NOTES_1.19.2-zephcore.md), plus what ZephtaCore adds.

> [!IMPORTANT]
> **Wio Tracker L1 Pro 1W:** earlier builds drove its power amplifier with 22 dBm. The module maker recommends at most
> 12 and warns that more than 15 can destroy it. Update this board, or run `set tx 12` until you do.

> [!WARNING]
> **Some companions now store 250 contacts instead of 350** (the XIAO ESP32-C3 had 300, the XIAO ESP32-C6 and T-LoRa C6
> 270): Heltec T114, T096 and T1, GAT562 30S, XIAO ESP32-C3 and C6, LilyGo T-LoRa C6, XIAO MG24, Heltec Wireless
> Tracker V2. If you have more, the update keeps your favourites, then MeshCore contacts before Meshtastic ones, then
> the most recent, and drops the rest. Mark what you want to keep as a favourite, or export it, before updating.
> Boards that stored 510 still do.

- **A full offline message queue drops the oldest message** (channel messages first), no longer the one that arrives.
- **Low-battery eco on a repeater also stops repeating Meshtastic** (`set lowbatt on`, `set eco on`). The mode is apart
  from ZephtaCore's low-battery auto-shutdown, and both are off by default on repeaters.
- **Meshtastic contacts are dropped before MeshCore ones** in a full table, now also on companions without joystick
  screens.
- The 16-slot listen-before-talk floor and the ESP32 USB console fix are part of ZephCore now.

Known limit: the SenseCAP T1000-E still misses Meshtastic messages from nodes very close to it. MeshCore is not
affected.
