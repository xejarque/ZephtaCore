# ZephtaCore 1.19.2-ztc.1

Everything in [ZephCore 1.19.2](RELEASE_NOTES_1.19.2-zephcore.md), plus what ZephtaCore adds.

> [!IMPORTANT]
> **Wio Tracker L1 Pro 1W:** earlier builds drove its power amplifier with 22 dBm. The module maker recommends at most
> 12 and warns that more than 15 can destroy it. Update this board, or run `set tx 12` until you do.

- **More contacts:** 510 now on Heltec T114, T096 and T1, GAT562 30S, XIAO MG24, Heltec Wireless Tracker V2 (all 350
  before) and XIAO ESP32-C3 (300 before). The XIAO ESP32-C6 and T-LoRa C6 keep 270.
- **Sensor: humidity is read at its real value** (it read a fifth, so a `hum above` alert never went off). If you divided
  a threshold by five to work around it, set the rule again.
- **A full offline message queue drops the oldest message** (channel messages first), no longer the one that arrives.
- **Observer and uplink:** `set mqtt.iata` takes effect without a reboot, a corrected MQTT setting reconnects at once
  instead of after up to 5 minutes, and a quote in the node name no longer breaks the WiFi OTA `/identity` reply.
- **Low-battery eco on a repeater also stops repeating Meshtastic** (`set lowbatt on`, `set eco on`). The mode is apart
  from ZephtaCore's low-battery auto-shutdown, and both are off by default on repeaters.
- **BBS shows texts whole.** The wall, room, poll, bulletins and message of the day were cut, and some poll options,
  bulletins and matches were left out. Posts, mail and wall now keep up to 154 bytes, replies use the whole 160 byte
  message, and a request brings as many messages as fit in four. This needs a BBS app of the same date or later, and
  a shared board needs every BBS that carries it on this release.
- **BBS:** a Meshtastic notice the node could not open is sent again properly; a bot move goes out in the region of
  whoever asked for it; `start ota` keeps the `ZBBS` name; unanswered challenges no longer hide your own matches; a
  power cut on the first start no longer leaves fewer boards; recorded sync packets cannot hold a node on false routes.
- **Meshtastic contacts are dropped before MeshCore ones** in a full table, also when more are stored than
  the build holds, and on companions without joystick screens.
- **Bluetooth PIN:** it now shows when a phone pairs during the boot splash, and on ESP32 it is drawn with the radio
  on, so that it is random.
- **BBS users:** MeshCore users no longer take places in the Meshtastic notification queue, and with the user table full
  a poll vote, a match, an uploaded file or a room post now keeps its user from being among the first evicted.
- **Remote CLI on a companion:** a command from before the node's boot is answered
  `Err - older than this node's boot, check both clocks`, once, instead of getting no reply.
- The 16-slot listen-before-talk floor and the ESP32 USB console fix are part of ZephCore now.
- **New board, experimental: ProMicro with the NiceRF LoRa2021 F33** (`promicro_nicerf_f33`, companion and repeater). Starts at
  `tx 12` (about 500 mW at the antenna port, estimated), maximum 18. Do not use the ProMicro LR2021 image on it. See
  [the board notes](../docs/zephtacore/README.md#promicro-with-nicerf-lora2021-f33).
- **BBS on more boards, experimental:** a second repeater download, `zephtacore-bbs`, for the RAK4631, T1000-E,
  ProMicro SX1262, XIAO ESP32-S3 and C3 (boards and private mail only, 8 users, no sync) and the Heltec V3 (full BBS).
  Not tested on hardware. The BBS starts off: `mc.bbs.reset confirm` once, then `mc.bbs.enable on`. Flashing the normal
  image, or updating, can lose what the BBS holds. The normal images do not change.
- **Updates:** BLE OTA refuses the image of another board, as WiFi OTA already did, and a WiFi upload that fails no
  longer restarts halfway. **KISS modem:** a negative TX power from the host is no longer taken as the maximum.

Known limit: the SenseCAP T1000-E still misses Meshtastic messages from nodes very close to it. MeshCore is not
affected.
