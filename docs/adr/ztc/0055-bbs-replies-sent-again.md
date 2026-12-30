# ztc ADR 0055 — The repeater BBS sends again what was not acknowledged

Status: accepted (2026-12-27). Amends ADR 0054.

## Context

LoRa loses frames. A request to the BBS was already sent again by its sender until acknowledged, on both networks, but
the reply went out once. A lost reply was lost for good: a MeshCore app that sent the same request again got only the
ACK, since the BBS does not run a repeated timestamp twice.

## Decision

- Every reply, reply part, notification and bot move is kept until its ACK, and sent three times in all
  (`BbsReplyRetry`, sixteen slots since ADR 0056; the oldest one makes room).
- MeshCore: the same timestamp with the next attempt number. The ACK is waited for 12 s after a flood and 4 s plus
  2 s per hop over a route, as the room server waits. The last try of an answer floods, in case the route is dead. A
  notification is never flooded.
- Meshtastic: `want_ack`, and the same packet id on every try, so a node that has it drops the copy. 8 s plus four
  airtimes. After a `PKI_UNKNOWN_PUBKEY` NAK from the node the next try takes a new id (2026-12-29, as ADR 0012 does
  for the companion): the node remembers the frame it could not open, drops a copy and still ACKs it.
- A new request from a user drops the answers still waiting for that user, not the notifications. A repeated one does
  not.
- Nothing waits behind a text that has not been acknowledged: each slot has its own timer.

## Consequences

- When only the ACK is lost, a MeshCore app may show a text twice.
- A node that never acknowledges costs three frames for each text.
- A text given up after three tries is not mentioned anywhere: the user asks again.
- About 1.9 KB of RAM with the BBS built in.
