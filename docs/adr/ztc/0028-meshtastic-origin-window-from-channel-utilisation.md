# ADR 0028 — The window of our own Meshtastic frames follows Meshtastic's channel utilisation

Status: accepted (2026-12-01). Closes the first item ADR 0019 left out.

## Context

Meshtastic waits `random(0, 2^cw)` slots before a frame it generates, with
`cw = map(channelUtilizationPercent(), 0, 100, 3, 8)` (`RadioInterface::getTxDelayMsec`, firmware v2.8 and
`develop`). That is 8 slots on a quiet channel and up to 256 on a full one. ACKs, NAKs and module answers wait in
that window too (#30). Our window stayed at 2^3.

The sender of a frame we answer sizes its wait for our ACK from its own utilisation
(`getRetransmissionMsec`: two airtimes, `2^cw + 2 x 8 + 2^5` slots and 4.5 s). A Meshtastic node counts only the
frames it decodes, so it never sees MeshCore traffic. Our radio hears both protocols.

## Decision

- The origin window takes `cw` from the busy share of the last minute of **Meshtastic frames alone**, heard and sent
  (`Dispatcher::getForeignAirTime`, `MtRelayPort::_mt_util`), as an official node measures it.
- MeshCore airtime is not counted there. With a channel full of MeshCore, our answers would otherwise wait up to
  256 slots (about 7 s on LongFast) while the sender, seeing a quiet channel, gives up after about 7.7 s and sends
  its frame again. Against MeshCore frames our frames are protected by LBT and by drawing again after every frame
  heard (ADR 0019), not by a wider window: MeshCore nodes do not draw from our slots.
- The NodeInfo gate (no NodeInfo above 40 %) keeps counting every frame the radio hears: it is about the channel,
  not about a peer's timer.
- The repeat windows keep following the SNR.

## Consequences

- On a quiet Meshtastic channel nothing changes. On a busy one our frames spread over up to 256 slots, as an
  official node's do, and a sender's timer and our answer agree.
- The window is sized when the frame is queued and again at each draw after a frame, with the airtime of the frame
  that just ended already counted.
- Not measured on the air.
