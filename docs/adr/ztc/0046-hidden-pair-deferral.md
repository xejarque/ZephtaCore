# ADR 0046 — Hidden-pair deferral of flood forwards (HPD)

Status: accepted (2026-12-19, maintainer decision on the hidden-repeater study), with three open questions below that the
study did not see. Fork only; timing, not bytes. Not tried on hardware. Builds on ztc ADR 0044 and 0045. Study:
[HIDDEN_REPEATERS_STUDY.md](../../zephtacore/HIDDEN_REPEATERS_STUDY.md).

## Context

Two repeaters R1 and R2 hear the same node X but not each other. Both forward X's flood inside the LBT window (192 ms at
SF7/62.5 kHz), shorter than the packet (508 ms), and neither CAD sees the other. A node that hears both and not X
loses it: always with equal signal, about 76 % of the time with fading and capture (study §3.1).

Upstream MeshCore (`examples/simple_repeater/MyMesh.cpp`, `companion-v1.17.1-2-g0679dbef`, lines 547-550) has nothing
for this case; its `0..5t` wait loses 63 % without capture. ZephCore 1.19.1 is like the fork before this change.

## Decision

As in the study, §4 (`zephcore/helpers/HiddenPeers.h`, fork file):

1. **Learn** from every MeshCore packet received, duplicates included (`RepeaterMesh::logRx()`). The last hop of a flood
   is heard directly; the hop before it is its neighbour and, if not heard directly, a hidden peer. A repeater advert says
   the same of its owner at 0 and at 1 hop. Adverts of other node types and shared contacts are ignored. Signatures are not
   checked: a path is not authenticated either.
2. **Keep** 32 direct peers and 32 (last hop, hidden peer) pairs in RAM for
   48 h (installed and upstream nodes flood an advert every 47 h). The identity is the first byte of the path hash.
   A full table drops the direct peer heard longest ago, and of the pairs an expired one, else the one with fewest
   sightings, the oldest of those (2026-12-29, see "More than 32 pairs").
   A pair is used only once it was heard in 3 different 15 min periods, less than 48 h apart (added 2026-12-25, see
   "Forged paths").
3. **Defer**: when forwarding a flood, if a hidden peer of the node it came from ranks above this one, add one airtime of
   the packet, the LBT window and two slots to the usual delay (`RepeaterMesh::getRetransmitDelay()`). The rank is
   NADD's hash over the one-byte identity and `Packet::calculatePacketHash()`, so both ends compute the same. A peer that
   already sent the packet does not count (open question 1).

The node yielded to may be the one the flood is for, which answers instead of forwarding. The BBS sync answer to a relayed
`Discover` therefore also waits out one deferral (`bbs::sync::routeDelayMs()`, ztc ADR 0047, `ZTC-HIDDEN-010`); without
that, the forward that yielded reached the relay together with the answer about half of the time.

Equal bytes, a flood heard from its origin, directs, retries after a busy channel and every role but the repeater are
unchanged. Nothing is cancelled and nothing is sent.

With exactly two hidden repeaters that know each other and draw from equal windows, one always waits and it starts at least
three slots after the other's copy ends (`ZTC-HIDDEN-001`, `-007`). If only one knows the other, half the losses stay.

## Open questions

Found while implementing. The rule above is the one approved; only the first is partly solved in the code.

**1. A peer that will not forward the packet still makes others yield.** Partly solved on 2026-12-28 (maintainer decision): a
peer whose byte is already in the packet's path, or that owns the repeater advert, does not count (`ZTC-HIDDEN-009`). Another
repeater with the same first byte is then not waited for either, as without HPD. Still open: a peer that does not repeat, or
that did not get the packet or refuses it. Before that change every such peer counted. X usually got the packet from a
repeater Z that R1 and R2 do not hear either, so it was the common case:

- When Z ranks above both, R1 and R2 both yield and collide as before, one airtime later.
- With no hidden pair at all, a plain chain Z → X → R1, R1 yields to Z half of the time, at every hop.

Monte Carlo over this header (200 000 draws per cell, W = 16, no capture), with k hidden peers of X that do
not send the packet:

| k | Pair R1/R2: loss at Bob | Pair, first copy SF7 / SF8 ms | Chain: hops that yield | Chain, mean extra per hop SF7 / SF8 ms |
|---|---|---|---|---|
| 0 | 0 % | 102 / 170 | 0 % | 0 / 0 |
| 1 | 33 % | 332 / 659 | 50 % | 362 / 763 |
| 2 | 50 % | 449 / 902 | 67 % | 483 / 1016 |
| 3 | 60 % | 516 / 1053 | 75 % | 543 / 1143 |
| 5 | 71 % | 596 / 1221 | 84 % | 604 / 1270 |

SF7 is 62.5 kHz CR 4/6 (508 ms), SF8 62.5 kHz CR 4/8 (1164 ms). Peers in the path and an
advert's owner no longer add to k.

**2. There is one deferral level.** Of three or more mutually hidden repeaters around X, all but the top one wait the same
time and overlap each other. A node that hears only two of the others loses the packet with the same probabilities as
in the table, k being the hidden peers it does not hear. Levels (wait as many airtimes as there are higher ranks) would fix it
at one more airtime per level.

**3. The knowledge can be blocked by the collision itself.** R1 learns of R2 when it decodes a packet that R2 sent and X
relayed. If Bob is a repeater, X and Bob are a hidden pair around R1 and R2: both relay R2's packet at once and R1 decodes
neither. With equal signal the ring never learns. Fading, capture or traffic through other nodes would break it; how long
that takes on a real mesh is not measured.

Smaller limits: a pair whose contention estimates give different windows can still overlap partly; so can one whose first
transmission finds the channel busy; an asymmetric link (R1 hears R2, not the other way) only separates when R2 yields or
starts first; a peer heard once by rare propagation counts as direct for 48 h.

## Forged paths

A path is not authenticated. While one sighting was enough, 32 frames with a forged path, sent in one go, filled the pair
table and made a repeater yield on nearly every forward for 48 h. With 3 sightings in different 15 min periods the sender
has to stay in range for more than 15 min and send each pair three times.

This makes the attack dearer; it does not prevent it. Whoever stays, or comes back within 48 h, still gets there. Forged
pairs sent once push out only pairs that are not in use yet, but 32 of them heard three times hold the table for 48 h
after they were last heard. A forged last hop makes a hidden peer look direct. Either turns the deferral off, which is the
behaviour without HPD.

The price is slower learning: half an hour or so where a hidden peer's traffic passes all the time, three of its adverts
(up to four days at 47 h) where nothing else does.

## More than 32 pairs

While a full table dropped the pair heard longest ago, more than 32 live pairs pushed each other out before their third
sighting, those already in use too, and the deferral hardly acted. Dropping the pair with fewest sightings keeps the ones
in use. Share of the copies heard whose pair is in use, simulated over 7 days with a model of the table, the first third
left out, at 120 / 600 copies an hour:

| Live pairs | All as frequent: oldest dropped | Fewest sightings dropped | Frequency 1/n: oldest dropped | Fewest sightings dropped |
|---|---|---|---|---|
| 32 | 100 / 100 % | 100 / 100 % | 100 / 100 % | 100 / 100 % |
| 40 | 42 / 11 % | 78 / 77 % | 82 / 76 % | 93 / 93 % |
| 64 | 8 / 0 % | 48 / 49 % | 62 / 52 % | 82 / 81 % |
| 96 | 2 / 0 % | 32 / 32 % | 50 / 41 % | 76 / 73 % |

The pairs over 32 are still not deferred for, and a new one may have to wait until one in use has not been heard for
48 h. A larger table costs 8 B of RAM per pair; how many a real repeater sees is not measured.

## MeshBench

These runs predate the three sightings and the peers left out on 2026-12-28 (open question 1). A run is limited
to about 500 s simulated, so no pair can be learnt in one now, and `test_hidden.py` shows the behaviour without HPD until a
longer run is possible.

`tests/meshbench/test_hidden.py`, RAK4631 images of this change on `dev` 752bfb6a plus NADD, lockstep, 2026-12-19, one run per
row (a lockstep run repeats the same draws). Alice (official 1.14.1, itself a repeater) → Hub → Relay / Relay2 → Bob, the two
relays hidden from each other, all links equal. Ten adverts of Alice per run:

| Preset, Bob | Before: Bob receives | After: Bob receives |
|---|---|---|
| Portugal 868 (SF7/62.5 CR 4/6), listens only | 0 of 10 | 7 of 10 |
| Portugal 868, repeats | - | 1 of 10 |
| EU/UK Narrow (SF8/62.5 CR 4/8), listens only | 0 of 10 | 7 of 10 |
| EU/UK Narrow, repeats | - | 1 of 10 |

In the rounds Bob received, one relay started 600-770 ms after the other at SF7 (520 ms on air) and 1290-1590 ms at SF8
(1164 ms). The three losses of each 7 of 10 are open question 1:
both relays knew Alice as a hidden peer of Hub, she ranked first and both yielded. With Bob repeating neither relay learned
of the other (open question 3). Both cases fail and stay in the suite as they are.

## Consequences

- The node that yields sends 724 ms later at SF7/62.5 kHz CR 4/6, 1524 ms at SF8/62.5 kHz CR 4/8 (116-byte flood, W = 16).
- Cost on the RAK4631 repeater: +768 B flash, +512 B RAM. No heap. One more SHA-256 of the payload per flood forward.
- Anyone who keeps forging paths can make a repeater yield: it delays a forward by one airtime, it never drops it.
- Seams: `RepeaterMesh.{h,cpp}` (`logRx()`, `getRetransmitDelay()`), listed in `docs/zephtacore/UPSTREAM_SYNC.md`.
  Host tests `ZTC-HIDDEN-001`..`-011` (`tests/unit/ztc_hidden_peers_tests.cpp`).
