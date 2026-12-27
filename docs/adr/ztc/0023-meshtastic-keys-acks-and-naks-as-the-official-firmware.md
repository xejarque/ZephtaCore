# ADR 0023 — Meshtastic keys, ACKs and NAKs as the official firmware handles them

Status: accepted (2026-11-30). Amends ADR 0012 (keys and PKI on the repeater, what a frame that does not open gets)
and ADR 0022 (its last "left as they were").

## Context

Every official Meshtastic node has an X25519 key pair and publishes its public key in its NodeInfo, a `ROUTER`
included, and its NodeDB keeps the public key of every node it hears, whatever the role. A Zephtacore repeater had no
key: its NodeInfo carried none, a PKI message to it could not open, and the official app showed it without a key.

For a frame to us that asks for an ACK and does not open, Meshtastic's `ReliableRouter::sniffReceived` (firmware
`develop`, 2026-11-07) answers a NAK on the primary channel with the hop limit of
`RoutingModule::getHopLimitForResponse`: `PKI_UNKNOWN_PUBKEY` for a PKI frame from a node whose key it does not
hold, `NO_CHANNEL` for anything else. The sender then sends its NodeInfo, so the next message opens, and stops
retrying. Zephtacore sent no NAK: the companion asked the sender for its NodeInfo instead, at most once per node per
hour (`mt::NodeInfoLimit`), and the repeater did nothing.

A text direct message with `want_ack` is acknowledged with that same hop limit; a copy of it heard again straight
from its sender (`NextHopRouter`) and an ACK that itself asks for an ACK, at hop limit 0. The companion used
`mt::responseHopLimit` for the first two.

## Decision

- The repeater takes the key pair of the companion (ADR 0012, `MtRelayPort::initPki`) and publishes it in its
  NodeInfo.
- The repeater keeps the key of each node from its NodeInfo in `/lfs/repeater/mtkeys`, the companion's file format
  (`adapters/datastore/MtKeyFile`, shared by both stores). At 120 keys, the size of the NodeDB on nRF52
  (`MAX_NUM_NODES`), the 15 keys learned longest ago of nodes not heard in the last 2 hours (`mt::OnlineNodes`) make
  room (`mt::KeyEviction`): Meshtastic drops the node heard longest ago, one at a time, and this keeps the file from
  being rewritten for every new node. A NodeInfo from a node whose key is known counts only with that key, in both
  roles (`mt::nodeInfoTaken`, as `NodeDB::updateUser`), so each one reads the file. It opens PKI
  messages to it, acknowledges a text one that asks for an ACK (the text goes nowhere, as on a router with no phone),
  answers an ACK that asks for an ACK, and answers a `PKI_UNKNOWN_PUBKEY` NAK with its NodeInfo (ADR 0022).
- In both roles, `mt::Bridge::handleFrame` takes a frame to our node number that nothing opens as Meshtastic
  (`RX_OPAQUE`), remembers it, and for its first copy with `want_ack` reports an `mt::Nak` (`Sink::onNakDue`):
  `PKI_UNKNOWN_PUBKEY` when it is channel 0 and we hold no key for the sender, `NO_CHANNEL` otherwise.
  `MtRelayPort::sendNak` sends it on the companion's first Meshtastic channel or the repeater's primary
  (`Bridge::buildNak`), with `mt::responseHopLimitFor`.
- A PKI frame remembered without opening (`Seen::sealed`) is still delivered when a later copy opens, and that copy
  gets no second NAK.
- The ACK of a PKI text takes `mt::responseHopLimitFor` (`onDirectText`'s `ack_hops`); a copy heard again gets its
  ACK at hop limit 0.
- Removed: `Sink::onUnknownKey`, `Sink::onPkiFailed`, `mt::NodeInfoLimit`, `mt::NodeRateLimit` and the companion's
  hourly NodeInfo to a node whose message did not open.
- `MtRelayPort::sendNodeInfoSoon` sends nothing without a key of our own, as `ReliableRouter` checks
  `owner.public_key`.

## Consequences

- The official app shows a repeater with its key, and a PKI message to a repeater is acknowledged.
- A node whose message we cannot open learns it at once and sends its NodeInfo, as with an official node, instead of
  retrying to the end.
- Each frame to us with `want_ack` that does not open is answered once, without a limit, as on an official node;
  MeshCore's duty-cycle budget still applies.
- Left out: an ACK for any other unicast with `want_ack` (only text is acknowledged), an ACK that itself asks for an
  ACK (it needs retransmission, which we do not do), ACKs on a channel instead of PKI, XEdDSA and the ACK proof, a
  NodeInfo request to nodes first heard.
- Cost, `rak4631`, against ADR 0022: repeater flash +2120 B, RAM +192 B (the key cache and the stored nodes);
  companion flash +172 B, RAM −128 B (`mt::NodeInfoLimit` gone).
