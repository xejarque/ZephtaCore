# ADR 0032 — Companion contacts in chunk files

Status: accepted (2026-12-08).

## Context

`ZephyrDataStore::saveContacts` rewrote the whole `contacts3` file (152-byte Arduino records) on every save. On the
internal `/lfs` it overwrote the file in place; LittleFS is copy-on-write, so the old blocks stay allocated until the
sync and a save needs the file's size free a second time. On a 128 KB `/lfs` (32 blocks of 4 KB, nRF52840
`nrf52_partitions_sdv6/7.dtsi`) that fails above about 320 contacts: later changes are lost at the next reboot
(measured on a T1000-E: a rename kept at 300 contacts, lost at 350; upstream behaves the same,
liquidraver/ZephCore#131). The companion also kept Meshtastic public keys in an `mtkeys` file: 5 more blocks at 510
keys, twice that while rewritten.

## Decision

- Contacts live in `<contacts3>.0`, `<contacts3>.1`, ... (`adapters/datastore/ContactChunks.h`, pure code, host tested
  `ZTC-CCHUNK-*`), next to where `contacts3` was (`/ext` or `/lfs`), 26 records each: 3952 B, one 4 KB block. Records
  are those of `contacts3`; the load stops at the first chunk missing or not full.
- A save walks the contacts once per chunk, compares each record with the chunk on flash, and rewrites only a chunk
  that differs, in place (truncate and sync). Chunks past the last one used are removed, the last first, so the
  chunks left never have a gap. A save needs one block free.
- A Meshtastic contact keeps its node's X25519 key in the first 32 bytes of `out_path`, which it does not use: it has
  no MeshCore path (`helpers/meshtastic/MtContactKey.h`, `ZTC-MTCKEY-*`). An edit from the app keeps those bytes. The
  keys of nodes that are not contacts yet are held in RAM (8, `mt::KeyCache`). The companion has no `mtkeys` file;
  repeaters keep theirs.
- No migration: `contacts3` and the companion's `mtkeys` are removed at boot without being read. Contacts are added
  again from adverts and NodeInfo.
- A board that gains `/ext` copies the internal chunks to it, the last first, so `/ext` chunk 0 means all were copied,
  then removes the internal ones.
- The nRF52840 companions with only the 128 KB `/lfs` whose Zephtacore build stays at or under 90 % static RAM at
  510 contacts go to 510: T1000-E, RAK4631, RAK3401 1 W, RAK WisMesh Tag, ProMicro SX1262, ProMicro LR2021, ThinkNode M3, ThinkNode M6, Ikoka Nano 30 dBm and Muziworks R1 Neo. Heltec T114, T1, T096 and GAT562 30S (90.4 to 91.2 %), XIAO MG24
  (92.1 %) and Heltec Wireless Tracker V2 (dram0 98.9 %) stay at 350: their limit is RAM, not storage.

## Consequences

- Upgrading loses every companion's contacts, on all boards, those from Arduino MeshCore or ZephCore included.
  Identity, `prefs.json` and channels are kept.
- Going back to a firmware from before this change loses them too (it does not read the chunks). The chunks keep
  their space (up to 20 blocks) until a firmware with this change removes them or the volume is formatted.
- A Meshtastic contact restored from an app backup has no key until its node's next NodeInfo, which also gives it back
  its node number.
- A key of a node that is not a contact (no name yet, table full, auto-add off) is lost at a reboot.
- A power cut or a failed write in the middle of a save that rewrites several chunks (a contact removed from the
  middle shifts every later chunk) can leave the later chunks from before the save: a removed contact may come back,
  and one that is in two chunks is loaded once, from the first. This holds because contacts only move up the list: a
  contact moved down could be in no chunk.
- A move of the chunks to `/ext` that fails keeps the contacts on `/lfs` for that boot and is tried again.
- This ADR replaces ADR 0012's storage of node keys for the companion: `out_path` is exported to the app (a public
  key), and the app's edits and path resets keep it.
- Space on a 128 KB `/lfs` with 510 contacts: 27 of 32 blocks with metadata, channels, `adv_blobs`, `prefs.json` and a
  legacy `new_prefs` (host run of the pinned LittleFS: 4000 random saves without a failure).
- Hardware (T1000-E and ThinkNode M1, 2026-12-09): 510 contacts stored and a change kept across a reboot; Meshtastic
  direct messages with ACK both ways, also after an app edit, a path reset and a reboot (the LR1110 of the T1000-E
  lost some frames at close range).
- A chunk that cannot be read stops the load there, and contacts are not saved until a reboot reads it; one that stays
  unreadable (flash damage) stops contact saves until a factory reset.
