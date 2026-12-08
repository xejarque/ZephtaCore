# ADR 0024 — Meshtastic traceroute as the official firmware handles it

Status: accepted (2026-11-30).

## Context

The Meshtastic app's "Traceroute" sends a node a `TRACEROUTE_APP` frame with `want_response` and a `RouteDiscovery`
payload. A Zephtacore node never answered one, so a traceroute to it timed out, and it repeated other nodes'
traceroutes as they came, so it showed in their routes only as an unknown hop.

Meshtastic's `TraceRouteModule` (firmware `develop`, 2026-11-07) is promiscuous: on every traceroute it decodes,
before `RoutingModule` repeats it, it fills with `NODENUM_BROADCAST` and an unknown SNR (`INT8_MIN`) the hops taken
that no node added, then adds its SNR (dB × 4, clamped to −127..127) and its node number: to `route` for a request,
to `route_back` for an answer (`request_id` set). A frame to it gets the SNR alone. It answers a request to it, or
one to everyone heard with no hop spent, with that `RouteDiscovery`, through `setReplyTo`. Each list holds 8 entries.

## Decision

- `mt::RouteDiscovery` with `decodeRouteDiscovery`, which accepts the lists packed or not and refuses what nanopb
  refuses (past 8 entries, an SNR out of int8), and `encodeRouteDiscovery`, packed as nanopb writes it.
- `mt::traceAppend` does what `insertUnknownHops` and `appendMyIDandSNR` do; `mt::hopsTaken` is `getHopsAway`.
- `mt::Bridge` adds our hop to the repeat of a traceroute it opens (`traceRelay`), re-encrypting the Data under the
  channel key and the frame's nonce. A traceroute it cannot open, or whose result would not fit a frame, is repeated
  as it came.
- A traceroute to us, or to everyone with no hop spent, asking for an answer reaches `Sink::onTraceRequest` as an
  `mt::TraceAsk`; `MtRelayPort::answerTrace` answers on the channel it came on, with `request_id`, `want_ack` and
  the hop limit of `setReplyTo`, in both roles.

## Consequences

- A traceroute to a Zephtacore node is answered, and a route through a Zephtacore repeater names it with its SNR.
- No limit on the answers, as in Meshtastic; MeshCore's duty-cycle budget applies.
- Our SNR is the radio's, × 4 and truncated where Meshtastic rounds: at most 0.25 dB apart.
- We never start a traceroute ourselves.
- Cost, `rak4631`, against ADR 0023: repeater flash +1252 B, companion flash +1268 B, no RAM. `traceRelay` takes
  672 B of stack while it runs.
