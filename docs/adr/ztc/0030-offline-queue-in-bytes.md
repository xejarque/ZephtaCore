# ADR 0030 — The companion's offline queue is sized in bytes

Status: accepted (2026-12-01); amended 2026-12-29 (sync 1.19.2).

## Context

The companion keeps the frames the app has not fetched in RAM. The queue was 256 slots of 173 B (44 KB), the size
of the largest frame, whatever each frame held. A message frame is about 16 B of header plus its text, so a typical
message (40 to 60 characters) used less than half of its slot.

The 1.18.2-ztc.3 build did not link on two ESP32 companions without spare DRAM (`heltec_wireless_tracker`,
`ttgo_tbeam`) once the Meshtastic tables of that release were added.

## Decision

- `helpers/OfflineQueue.h` keeps the frames packed in a byte budget, each one length byte plus its bytes (at most
  `MAX_FRAME_SIZE`, 176; the slots cut frames at 172 and lost up to 4 bytes of a long message). A confirmed frame
  only moves the start; the frames are moved down when a new one needs the room at the end, or when one in the
  middle is dropped.
- `CONFIG_ZEPHCORE_OFFLINE_QUEUE_BYTES` replaces `CONFIG_ZEPHCORE_OFFLINE_QUEUE_SIZE`. The default is 22656 B,
  128 full frames: about half the RAM, never fewer than 128 frames, about 300 typical messages.
- Boards that set a size keep their RAM, converted at 173 B a frame, except the T-Beam, which goes from 128 slots
  (22 KB) to 16 KB: 92 full frames, about 230 typical messages.
- When full, the oldest channel frames leave until the new one fits, as many as needed; with not enough of them the
  new frame is dropped and nothing queued is lost. A dropped head cancels the app's pending confirm, as before.
- The 1 KB of heap taken from the WiFi Zephtacore companions to fit them is given back.

## Consequences

- About 22 KB of RAM back on every companion with the default, and more messages held in normal use.
- A run of maximum-length frames is held 128 deep instead of 256 (95 on the T-Beam).
- Not tried on hardware.

## Amendment (1.19.2)

ZephCore 1.19.2 keeps its queue in bytes too (`helpers/OfflineQueue.h`). The fork takes that class and keeps only two
things: the byte budget (`CONFIG_ZEPHCORE_OFFLINE_QUEUE_BYTES`, turned into full frames of 177 B) and frames of up to
`MAX_FRAME_SIZE` (176) where upstream cuts at 172. A full queue now behaves as upstream: the oldest channel message
goes, else the oldest message of all; the new one is always stored. `lora_e5_mini` goes from 346 to 354 B so that two
full frames still fit.
