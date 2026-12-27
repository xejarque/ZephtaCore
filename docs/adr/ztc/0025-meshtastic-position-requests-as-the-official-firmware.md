# ADR 0025 — Meshtastic position requests as the official firmware handles them

Status: accepted (2026-11-30). ADR 0052 replaces the position sent after each NodeInfo.

## Context

The Meshtastic app's "Request position" sends a node a `POSITION_APP` frame with `want_response`, carrying the
phone's position or none. A Zephtacore node never answered one, so the app showed nothing. The companion never sent
its position at all, and the repeater sent it only after each NodeInfo.

Meshtastic's `PositionModule` (firmware `develop`, 2026-11-07) answers a request to it or to everyone through
`MeshModule::callModules`. `PositionModule::allocReply` sends nothing within 3 minutes of its last answer
(`ignoreRequest`, so no NAK). Without a position to send it returns no packet, and `callModules` then answers
`NO_RESPONSE` with the hop limit of `getHopLimitForResponse`. The answer goes to the asker through `setReplyTo`: on
the channel the request came on, with its id as `request_id`, its `want_ack` and that hop limit. A position is never
sent as PKI (`wouldEncryptWithPKC`).

## Decision

- A Position to us or to everyone, on a channel, with `want_response`, reaches `Sink::onPositionRequest` as an
  `mt::PositionAsk`, after the position it carries reaches `onPosition`.
- `MtRelayPort::answerPosition` answers it in both roles: nothing within 3 minutes of its last answer
  (`mt::PositionReplyGate`), a `NO_RESPONSE` NAK on the request's channel when the role has no position, else our
  position (`Bridge::buildPositionReply`) as `setReplyTo` addresses it.
- The position is the one MeshCore adverts carry (`MtRelayPort::advertPosition`): none while the advert location
  policy is `none` or the coordinates are 0, 0, and on the repeater the live one with `share`. The companion now sends it after each NodeInfo too, as the repeater
  does (`CompanionMesh::MtSource`).

## Consequences

- "Request position" on a Zephtacore node shows its position, or fails at once when it shares none, as on an
  official node.
- A node that shares its location in its MeshCore adverts now shares it on Meshtastic too, companion included.
- Left out: the precision of each channel (`position_precision`, 15 bits at most on a channel with a public key). The
  position goes out as MeshCore adverts already publish it, at full precision. A `NO_RESPONSE` NAK for any other
  request nobody answers.
- Cost, `rak4631`, against ADR 0024: repeater flash +356 B, companion flash +548 B, RAM unchanged.
