# ADR 0045 — Neighbour-aware deterministic slot for flood forwards (NADD)

Status: accepted (2026-12-18, maintainer decision on the forward-slot study). Fork only; timing, not bytes.
Builds on ztc ADR 0044 (window floor 16). Related upstream issue: liquidraver/ZephCore#137.

## Context

Every MeshCore flood forward waits `Mesh::computeForwardDelay()`: one `getCADFailRetryDelay()` draw of
`slot * (1 + rnd % W)` counted from the end of the reception that carried the packet (`W = lbtWindowSlots()`,
16 at the floor since ztc ADR 0044). Every forwarder that heard that end counts from the same instant, so two
forwarders that draw the same slot start their CAD together, both read a clear channel and transmit together; a node
that hears only those two (the diamond of #137) loses the packet. Independent draws tie 1 in W whatever the source of
the random number, and spreading the wait by SNR or continuously does not do better for the same wait (study:
`docs/zephtacore/FORWARD_SLOT_TIE_STUDY.md`, branch `docs/forward-slot-tie-study`, PR #67). The only way under 1/W
at the same wait is that forwarders do not draw independently: each works out the draw of the neighbours it knows.

Upstream MeshCore (`examples/simple_repeater/MyMesh.cpp`, `companion-v1.17.1-2-g0679dbef`, lines 547-550) waits a
continuous `0..5t` (`t` = half an airtime) and defers while `isReceiving()`; upstream ZephCore (1.19.1) draws the
same 10-slot window as the fork did before ztc ADR 0044. Neither predicts its neighbours.

## Decision

A flood forward of a node that knows neighbours takes its slot from `mesh::forwardSlotIndex()`
(`zephcore/include/mesh/ForwardSlot.h`, fork file):

1. The view is this node plus up to `W - 1` neighbours (`Mesh::forwardSlotView()`); `W` is read from
   `lbtWindowSlots()`, the same function the floor and the contention estimate set, so NADD follows any later floor.
2. For each node of the view: `seed = mix(FNV-1a(public key ‖ packet hash))`, rank `= mix(seed ^ const)` (key bytes
   break equal ranks), slot sequence `mix(seed + k·φ) mod W`, `k = 0, 1, …`. The packet hash is
   `Packet::calculatePacketHash()`, which leaves the path out, so it is the same on every forwarder.
3. In descending rank, each node takes the first slot of its sequence that a higher-ranked node did not take (a
   64-bit map; `W <= 64`). Only the nodes above this one are placed. This node's delay is `slot_ms * (1 + slot)`,
   less the time already spent since the reception end, as before.

Two forwarders with the same view and the same W never draw the same slot (`ZTC-FWDSLOT-001`). Real views differ: a
third neighbour only one of them knows can move that one, and the other does not see it. The tie rate that leaves is
small (`-007`; 400 000 draws of the C++ code per cell, two forwarders that know each other):

| Neighbours only one of them knows, each | 0 | 1 | 2 | 4 | 8 | 14 (full view) | Only one knows the other | Today |
|---|---|---|---|---|---|---|---|---|
| Same slot, W=16 | 0 % | 0.14 % | 0.26 % | 0.49 % | 0.91 % | 1.45 % | 3.1 % | 6.25 % |

The rate depends on W, not on the preset. A pair that does not know each other ties 1 in W as today (`-003`, `-004`),
and so does a pair whose contention estimates give different windows. The rank changes with every packet: nobody
always goes first.

Unchanged: direct forwards (one forwarder), retries after a busy channel (`getCADFailRetryDelay()`, TRNG), our own
floods and the bot's flood replies (`computeForwardDelay()` without a packet), Meshtastic windows, and the
dual-radio forwarder's crossing delay (`ForwarderSide::forwardDelay()`: nobody on the other side heard the reception).

The view comes from the repeater's neighbour table (`RepeaterMesh::forwardSlotView()` →
`mesh::forwardSlotNeighbours()`): entries heard at least once, not this node, the best SNR kept when more than
`W - 1` are known (link SNR is close to reciprocal, so two neighbours pick nearly the same views). Room servers,
sensors and companions keep no neighbour table and keep today's draw; the hook is in `Mesh`, so any role that
gets a table gets the behaviour.

## Numbers

Monte Carlo (`forward_slot_mc.py` of the study, model of its §2: processing lag as measured in LLD 02 §20, a CAD does
not see a transmission that started after it, 116-byte flood, no capture; 40 000 trials, 10 000 for SF9-SF11 at
62.5 kHz). "Known" gives both forwarders the same view; the table above is what differing views add.
Two forwarders that hear each other, equal SNR, `W = 16`. Bob's loss / mean first transmit after the reception
end (ms):

| Preset | Today (W=16) | NADD, both known | NADD, half the pairs known | NADD, none known | Upstream MeshCore 0..5t |
|---|---|---|---|---|---|
| **SF7 / 62.5 kHz (Portugal)** | **6.6 % / 82** | **0.5 % / 81** | **3.5 % / 81** | **6.5 % / 82** | **3.0 % / 377** |
| SF8 / 62.5 kHz | 7.3 % / 137 | 1.0 % / 134 | 4.1 % / 135 | 7.3 % / 137 | 2.9 % / 668 |
| SF9 / 62.5 kHz | 9.6 % / 247 | 3.1 % / 242 | 6.5 % / 243 | 10.1 % / 247 | 3.1 % / 1094 |
| SF10 / 62.5 kHz | 7.9 % / 476 | 1.8 % / 463 | 4.8 % / 469 | 7.9 % / 474 | 2.7 % / 2424 |
| SF11 / 62.5 kHz | 5.9 % / 922 | 0.0 % / 897 | 2.9 % / 918 | 5.8 % / 925 | 2.8 % / 4364 |
| SF7 / 125 kHz | 6.6 % / 55 | 0.4 % / 54 | 3.4 % / 54 | - | - |
| SF9 / 125 kHz | 6.8 % / 137 | 1.0 % / 133 | 4.0 % / 134 | - | - |
| SF11 / 125 kHz | 7.9 % / 469 | 1.7 % / 462 | 4.8 % / 465 | - | - |
| SF10 / 250 kHz | 7.2 % / 137 | 1.0 % / 134 | 4.1 % / 135 | - | - |
| SF11 / 250 kHz | 9.8 % / 246 | 3.8 % / 241 | 6.7 % / 243 | - | - |

Three forwarders at SF7/62.5 kHz, `W = 16`: first slot shared 10.0 % → 0.9 %, loss at Bob 0.45 % → 0.0 %.

What is left with both known is adjacent slots: the margin between two slots is only the rounding of the slot to
whole ms (0.8 ms at SF7, 0.6 at SF8, 0.2 at SF9; study §4.3), so a neighbour one slot later can miss the first
transmit in its CAD. That margin is not measured on hardware and is left alone here.

## MeshBench

RAK4631 images, 2026-12-19. Not measured on the air.

- `diamond_known`, in lockstep with the engine clock, one run per preset, eight floods each: Portugal preset
  (SF7/62.5 kHz, engine preset set too) 8 of 8, SF8/62.5 kHz 8 of 8. Both relays forwarded every flood without
  overlapping and Bob received all of them. A lockstep run repeats the same draws, so a second run adds nothing.
- `diamond` and `route_recovery`, emulators running free: SF7 3 of 3 and 3 of 3; SF8 3 of 3 and 2 of 3. The failure
  was an overlap. A second image that prints its slot failed the same way in 1 of 3 `route_recovery` runs: the relays
  had drawn slots 10 and 5, 100 ms apart, and the engine keyed them 10 ms apart. A free-running emulator falls behind
  the engine by more than a slot, so an overlap there does not show that two nodes drew the same slot.

## Where the neighbours come from (open)

`RepeaterMesh::putNeighbour()` is fed only by a repeater advert heard at 0 hops and by a `discover` answer
(`RepeaterMesh::onAdvertRecv()`, `onControlDataRecv()`); upstream MeshCore does the same
(`examples/simple_repeater/MyMesh.cpp`, `companion-v1.17.1-2-g0679dbef`, lines 650-660 and 841). The table is RAM
only. A repeater sends a zero-hop advert 10 s after boot (`server_main_common.cpp`, `initial_advert_work`; upstream:
`ENABLE_ADVERT_ON_BOOT=1`), then one every 3 h and a flood advert every 24 h (repeater role defaults,
[ztc ADR 0048](0048-repeater-advert-intervals.md)). Nodes installed earlier keep their stored intervals (upstream
and older ZephtaCore: no periodic zero-hop advert, flood every 47 h). So:

- In steady state two repeaters that hear each other know each other once each has sent one advert.
- After a reboot every neighbour learns the rebooted node within seconds, but the rebooted node learns each
  neighbour only from that neighbour's next advert: up to 3 h with the new defaults, up to 47 h with the old ones,
  or its reboot. Until then only one of the pair knows the other: 3.1 % same-slot draws at W = 16 instead of 6.25 %.

No other packet a repeater sends carries its full public key, so no source without new traffic gives the rebooted node its neighbours'
keys. Keying the draw on the one-byte path hash every forward carries would learn neighbours from ordinary traffic,
but two neighbours with the same first key byte (1 in 256 per pair) would then tie on every packet, and it changes the
approved design; not done. Anything that adds traffic (a `discover` request at boot, answered by the neighbours as
today, or answering an unknown repeater's boot advert with one's own zero-hop advert) or changes a default is a
policy change and needs a maintainer decision (AGENTS.md rule 11). NADD works with whatever the table holds.

## Consequences

- No byte on the air changes; ZephCore, older ZephtaCore and Arduino MeshCore neighbours are not predicted and keep
  tying 1 in W with this node, as today.
- Anyone with a repeater's public key can compute in which slot it forwards a packet. It opens nothing that blind
  transmitting over it does not.
- Cost per flood forward: one more SHA-256 of the payload (the seen table computes the same digest on receipt) and up to
  `W - 1` FNV-1a hashes of 40 bytes plus a probe each; no heap, about 0.85 KB of stack.
- Seams: `Mesh.h`/`Mesh.cpp` (`computeForwardDelay(packet)`, `neighbourSlotDelay()`, `forwardSlotView()`),
  `RepeaterMesh.{h,cpp}` (passes the packet, implements the view), listed in `docs/zephtacore/UPSTREAM_SYNC.md`.
  Host tests `ZTC-FWDSLOT-001`..`-007` (`tests/unit/ztc_forward_slot_tests.cpp`). MeshBench case `diamond_known`.
- Hidden repeaters (two forwarders that do not hear each other, a node that hears both) are not helped: they do not
  know each other, and even if they did, a window shorter than one airtime makes their copies overlap whatever the
  slots (study §4.5). NADD only orders forwarders that can hear each other; ztc ADR 0046 covers hidden pairs.
- Upstream: propose to ZephCore with #137 once measured on the air; take upstream's answer at the next sync if it
  solves the same problem (ztc ADR 0031).
