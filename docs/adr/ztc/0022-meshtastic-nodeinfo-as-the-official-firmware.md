# ADR 0022 — Meshtastic NodeInfo as the official firmware sends it

Status: accepted (2026-11-30). Amends ADR 0012 for the NodeInfo we answer and send unasked. ADR 0023 replaces the
NodeInfo request for a PKI message that does not open with a NAK.

## Context

The Meshtastic app's "request user info" sends the node a NodeInfo with `want_response`. A Zephtacore repeater never
answered it: `RepeaterMesh::MtSink` did not implement `onNodeInfoRequest`. The companion answered only a unicast
request, under a limit of its own (once per node per hour, one every 5 s overall, ADR 0012), and its periodic
NodeInfo went out whatever else had gone out.

Meshtastic's `NodeInfoModule` (firmware `develop`, 2026-11-07) answers a request to it or to everyone. Its limits:

- A node that asked within 12 hours (`USERPREFS_NODEINFO_REPLY_SUPPRESS_SECS`) is not answered. Every request with
  `want_response` it hears, whoever it is for, restarts the 12 hours.
- No NodeInfo goes out, answer or periodic, within 30 minutes of the last one. The timeout grows above 40 nodes
  online (heard in the last 2 hours) by `2^sf / (bw * 100)` for each node above 40
  (`Default::getConfiguredOrDefaultMsScaled`), except for `ROUTER` and `ROUTER_LATE`.
- Nothing goes out while the channel was busy 40 % of the last minute (`AirTime::isTxAllowedChannelUtil`).
- A `PKI_UNKNOWN_PUBKEY` NAK is answered with our NodeInfo on a 60 s timeout instead (`ReliableRouter`).
- The answer goes to the asker on the request's channel, with its id as `request_id`, its `want_ack`, and the hop
  limit of `RoutingModule::getHopLimitForResponse`.

## Decision

- Both roles answer and send their NodeInfo with those rules, in `MtRelayPort`, from pure helpers in
  `helpers/meshtastic/MtNodeInfo.h`: `mt::ChannelUtil` (six 10 s buckets), `mt::OnlineNodes`, `mt::nodeInfoTimeoutMs`
  and `mt::NodeInfoGate`.
- The bridge reports every NodeInfo with `want_response` (`mt::NodeInfoAsk`), with whether it is for us or for
  everyone, and builds the answer (`Bridge::buildNodeInfoReply`). `mt::responseHopLimitFor` takes the hop limit of
  `getHopLimitForResponse`, including a request that came further than our hop limit and one sent with no hops.
- Channel utilisation is the Dispatcher's TX plus RX airtime, noted at each `logRx`, `logTx` and foreign frame heard.
- Tables are fixed: 16 askers (the one that asked longest ago forgotten first) and 64 nodes online.
- A request that came as PKI is answered on the companion's first Meshtastic channel or the repeater's primary.
- Left as they were: marking a favourite asks once with `want_response`, unlimited, as the app's own request would;
  a PKI message from a node with no key, or one that does not open, still asks for its NodeInfo under the hourly
  limit of ADR 0012.

- A manual broadcast through `mt.nodeinfo` uses the 60 s NodeInfo timeout and the same channel-utilisation gate. A queued broadcast counts toward the next automatic timeout.

## Consequences

- An app's "request user info" gets an answer from a repeater, and from a companion when it was broadcast.
- A node that asks again within 12 hours gets nothing, as from an official node; a request repeated in that time
  keeps it silent.
- The periodic NodeInfo is skipped when an answer went out in the last 30 minutes, and on a busy channel. Since
  2026-12-25 the one that follows boot or a change of settings is not: it waits for the timeout, or 10 minutes on a
  busy channel, so a new name or channel does not take 12 h to be known.
- Meshtastic's hourly air-time gate (`isTxAllowedAirUtil`) is not reproduced: MeshCore's duty-cycle budget applies.
- A foreign frame's own airtime is counted at the next frame heard or sent, not when it ends. Above 64 nodes online
  the count stays at 64.
- Cost, `rak4631`: repeater flash +1360 B, RAM +704 B; companion flash +1312 B, RAM +704 B.
