# ADR 0027 — A Meshtastic traceroute of our own

Status: accepted (2026-12-01). Amends ADR 0024 (its "we never start a traceroute ourselves").

## Context

A Zephtacore node answered and marked other nodes' traceroutes (ADR 0024) but could not start one. The MeshCore
app's "trace path" takes a path of MeshCore repeaters and cannot name a Meshtastic node.

Meshtastic's `TraceRouteModule::startTraceRoute` (firmware `develop`, 2026-11-07) sends the node a
`TRACEROUTE_APP` frame with `want_response`, `want_ack` and an empty `RouteDiscovery`. It refuses another
traceroute within 30 s of the last (`cooldownMs`). The answer comes through `setReplyTo`, so it asks for an ACK too.
`ReliableRouter::sniffReceived` ACKs a reply only when it was heard from its sender or sent through us (`next_hop`
set), at hop limit 0; a reply that came over hops counts as ACKed by being heard. On the way in, `appendMyIDandSNR`
adds our SNR to `snr_back`.

## Decision

- `mt.trace <node>` (ADR 0026 syntax) sends our traceroute (`Bridge::buildTraceStart`), from the console of either
  role, the companion's v-contact chat, and as a remote admin command on the repeater. It goes on the repeater's
  primary channel or on the companion's first Meshtastic channel.
- The node is 8 hex digits, the last 4 of exactly one node heard in the last 2 hours (`mt::OnlineNodes`, both roles),
  or, on the companion, a Meshtastic contact mentioned as the app writes it, `@[name]`.
- `mt::TraceRun` (`helpers/meshtastic/MtTrace.h`, pure code): one at a time; the next starts 30 s after the last and
  replaces it, answered or not. Only the answer from the traced node to the last traceroute's id is kept.
- A traceroute answer to us reaches `Sink::onTraceAnswer` as an `mt::TraceAnswer`, with our SNR added on the way back.
  `MtRelayPort::traceAnswered` sends the ACK it is owed on the channel the answer came on, and keeps it.
- Meshtastic off refuses it, as `mt.nodeinfo` does. An ACK is owed only to an answer heard from its sender
  (`hop_start` set and unspent) or sent through us.
- The route, out and back on lines of their own with the SNR of each hop, goes to the console as it arrives (the repeater's; the
  companion's USB text session, never inside an app's frames) and to the companion's v-contact chat. `mt.trace` alone
  shows it, or "no answer" once 30 s have passed without one. A route too long for one chat message is split
  over several; one too long for a reply ends in "...".

## Consequences

- A Zephtacore node can trace a route to a Meshtastic node, through Meshtastic and Zephtacore repeaters.
- Only the last traceroute is kept, in RAM. A remote admin of a repeater reads the route with `mt.trace`.
- Nodes are named by number: the repeater keeps no names.
- Cost on rak4631: +2368 B flash and +128 B RAM on the repeater, +2720 B flash and +128 B RAM on the companion.
- Left out: an ACK for other replies to us that ask for one, the screen and the official app, and the routing table
  updates (`updateNextHops`).
