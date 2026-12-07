# ADR 0032 — Companion contacts in chunk files

Status: accepted (2026-12-04).

## Context

`ZephyrDataStore::saveContacts` rewrote the whole `contacts3` file (152-byte Arduino records) on every save. On the
internal `/lfs` it overwrote the file in place; LittleFS is copy-on-write, so the old blocks stay allocated until the
sync and a save needs the file's size free a second time. With external flash it wrote a temp file and renamed it, the
same twice. On a 128 KB `/lfs` (32 blocks of 4 KB, nRF52840 `nrf52_partitions_sdv6/7.dtsi`) 510 contacts are a
77,520 B file, 19 blocks, and a save needs 38: those boards stayed at 350.

## Decision

- Contacts live in `<contacts3>.0`, `<contacts3>.1`, ... (`adapters/datastore/ContactChunks.h`, pure code, host tested
  `ZTC-CCHUNK-*`), next to where `contacts3` was (`/ext` or `/lfs`), 26 records each: 3952 B, one 4 KB block. Records
  and order are those of `contacts3`; the load stops at the first chunk missing or not full.
- A save walks the contacts once per chunk, compares each record with the chunk on flash, and rewrites only a chunk
  that differs, in place (truncate and sync). Chunks past the last one used are removed, the last first, so the
  chunks left never have a gap. A save needs one block free.
- The legacy `contacts3` is moved on load from its tail: the last chunk is written, then `contacts3` is cut to the
  records before it, so the move also needs one block free, not a second copy. A cut move is finished on the next
  load: `contacts3` holds the head (a whole number of chunks) and the chunks the tail. While `contacts3` exists no
  chunk is saved. A move that is not a resumed one first removes every chunk, stale ones of a firmware from before a
  downgrade included.
- A board that gains `/ext` copies the internal chunks to it, the last first, so `/ext` chunk 0 means all were copied,
  then removes the internal ones.
- Identity, `prefs.json`, channels and `mtkeys` are not touched.
- The nRF52840 companions with only the 128 KB `/lfs` whose Zephtacore build stays at or under 90 % static RAM at
  510 contacts go to 510: T1000-E, RAK4631, RAK3401 1 W, RAK WisMesh Tag, ProMicro SX1262, ProMicro LR2021, ThinkNode M3, ThinkNode M6, Ikoka Nano 30 dBm and Muziworks R1 Neo. Heltec T114, T1, T096 and GAT562 30S (90.4 to 91.2 %), XIAO MG24
  (92.1 %) and Heltec Wireless Tracker V2 (dram0 98.9 %) stay at 350: their limit is RAM, not storage.

## Consequences

- Going back to a firmware from before this change loses the contacts (it does not read the chunks; they are learned
  again from adverts). The node identity, `prefs.json` and channels are kept. The chunks stay on flash and keep their
  space (up to 20 blocks) until a firmware with this change removes them or the volume is formatted; an older
  firmware then has that much less `/lfs`.
- A power cut in the middle of a save that rewrites several chunks (a contact removed from the middle shifts every
  later chunk) can leave the later chunks from before the save: a contact may load twice or come back. The old file
  was replaced as a whole.
- A stale chunk set after a downgrade, together with a `contacts3` of exactly a multiple of 26 records, is taken for
  a cut move: stale contacts are added after the real ones. They are not lost ones.
- Space on a 128 KB `/lfs` with 510 contacts, in 4 KB blocks: metadata pairs 2 (4 if the root directory splits),
  contacts 20, channels (40 x 68 B) 1, `adv_blobs` (20 x 180 B) 1, `mtkeys` 2, `prefs.json` 1, legacy
  `new_prefs` 1; identity and markers are inline in metadata; the offline queue is RAM only. 28 to 30 of 32 at rest;
  the largest single write adds 2 (`mtkeys` rewrite), a contact save 1.
- The `mtkeys` figure holds because a companion without `/ext` and with a `/lfs` of 128 KB or less keeps at most 224 Meshtastic keys (it kept up to the
  contact limit, 5 blocks at 510). With 224 keys all belonging to contacts, a further node's key is not stored.
- A contact file that cannot be read is neither moved nor removed, and contacts are not saved until a reboot reads it.
  A move that fails is tried again by the next save. A file that stays unreadable (flash damage) stops contact saves
  until a factory reset.
- Not handled: a board that gets `/ext` for the first time while a move on `/lfs` is half done copies the head only.
- Hardware (T1000-E, 2026-12-08): 510 contacts stored and kept across a reboot; 350 written by a build without this
  change moved with none lost. The read-error and failed-move paths are covered by host tests only.
