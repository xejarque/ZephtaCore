# ztc ADR 0054 — The repeater BBS answers Meshtastic direct messages, and its name ends in ZBBS

Status: accepted (2026-12-27). Amends ADR 0023 (a direct text to a repeater) and ADR 0033 (the derived name). Tried
over the air on a Heltec V4.3 with a ZephtaCore companion, not with an official app.

## Context

The BBS of ADR 0033 answered MeshCore clients only. The same repeater speaks Meshtastic and holds the public key of
the nodes it hears (ADR 0023), and the BBS already has a text mode that needs no client of its own.

The derived advert name ended in `BBS`. The clients of this BBS look for `ZBBS`, and a companion cuts a Meshtastic
contact name at 31 bytes after adding ` (MT)`.

## Decision

- The derived name ends in ` ZBBS`, ` ZBBS [RO]` or ` ZBBS [Priv]`, on the MeshCore advert and, while the BBS is on,
  in the Meshtastic NodeInfo. The Meshtastic one is at most 26 bytes, so the suffix survives a companion's ` (MT)`.
- While the BBS is on, a PKI direct text to the repeater is a request to the BBS, in both its text mode and `@B1:`.
  There is no second Meshtastic identity and no new setting: `mc.bbs.enable` and `mt.enable` decide.
- While the BBS is on, the NodeInfo carries `is_unmessagable` false. Without it an app goes by the role and takes no
  message for a `router`, `router_late` or `repeater` (Meshtastic-Android `Node.isEffectivelyUnmessageable`).
- `start ota` pauses the BBS but changes neither the name nor `is_unmessagable`, and sends no NodeInfo (2026-12-29):
  `stop ota` or the restart brings the BBS back, and a NodeInfo without it would stand until the gate opens again,
  30 min or more. If the BBS does not come back, the NodeInfo says so then.
- The BBS user is the node's X25519 public key. A new one is named `mt-<last 4 hex of the node number>`. It never has
  the repeater's admin rights.
- The receive path only copies the text into one slot and acknowledges it; the BBS runs from the main loop. The BBS on
  top of the receive path had already overflowed the main stack (#181).
- With the slot taken or the reply budget spent the text is not acknowledged, so the sender's next copy is offered
  again.
- A reply is a direct message with the hop limit of the request's ACK; it asks for an ACK and is sent again without
  one (ADR 0055).
- Replies, notifications and bot moves leave through one queue (`BbsMtOutbox`), a frame at a time from the main loop:
  the radio draws the turn of every queued Meshtastic frame again after each one heard or sent (ADR 0019), so a queue
  delay would not space them.
- A user whose key has opened a direct message since boot gets notifications and bot moves on that node only. For
  any other key they go on MeshCore as before, and also to the node that has it in `mtkeys`: anyone can publish
  another user's key in a NodeInfo, so `mtkeys` alone never takes a MeshCore message away. No file format changes.

## Consequences

- A node whose key the repeater does not have yet is refused its first direct message (PKI unknown) and then sends its
  NodeInfo: the user sends the command again.
- A frame the send queue refuses is offered twice more.
- While a reply is going out one more request waits; others are not acknowledged until then. Up to four
  notifications wait; more are dropped.
- A direct text captured and replayed after 64 other frames, or after a reboot, is processed again, as a write command
  too. Meshtastic has no timestamp to refuse it with.
- After a reboot, and until a Meshtastic user writes again, a node that publishes the user's key can take the place of
  the user's notifications (which it cannot read). A MeshCore flood is spent on the ones that go both ways.
- The 16 latest Meshtastic writers are remembered; a key that has left `mtkeys` (more than 120 nodes) gets nothing.
- An emoji reaction to a reply arrives as text and is answered as an unknown command.
- Clients that only look for a `BBS` suffix no longer match the new name; `ZBBS` also keeps the contact as
  `BbsContact` retains it.
