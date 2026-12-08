# ADR 0033 — A full contact table drops Meshtastic nodes first

Status: accepted (2026-12-08).

## Context

With the bridge, every Meshtastic NodeInfo with a name and a key makes a contact, more in a day than the table holds.
With upstream's rule and "overwrite oldest" off (the default) a full table refuses new contacts, so a MeshCore node
heard later never becomes one; with it on, MeshCore contacts leave for passing Meshtastic nodes.

## Decision

- A full table makes room by dropping the Meshtastic contact, not a favourite, heard longest ago, whatever the
  overwrite option says and whatever the newcomer is.
- With no such contact, upstream's rule applies unchanged.
- A Meshtastic contact is a chat contact with a node number and the `(MT)` mark (`BaseChatMesh::isForeignContact`).
- A direct text from it, or to it, counts as heard. Loading the stored contacts never drops one. The app is told of each removal.

## Left out

A rule that also dropped MeshCore contacts not heard for 3 days: `lastmod` does not move on a response or a bare ACK,
and the clock is not known to be valid from every time source.

## Consequences

A Meshtastic contact the user wants to keep should be a favourite. On a table full of Meshtastic nodes each new
contact removes one, and each removal is a contact save (flash wear) where a refused node wrote nothing. A removed
contact may still have messages waiting for the app. A full table can drop a contact while a cleared anonymous slot
is free.
