# ztc ADR 0056 — A second NUS client beside the phone

Status: accepted (2026-12-28). Amends the BBS modem's rule that only the app link writes the NUS.

## Context

A companion built with the BBS modem keeps two BLE links, but the second one could only speak the modem's own service,
which carries `@B1:` traffic and a repeater session. A user who wants the phone and another MeshCore client (for
example a server such as RemoteTerm) on the same node over Bluetooth alone had no way: the second link could not use
the NUS. Upstream MeshCore serves one BLE client.

## Decision

With `CONFIG_ZEPHCORE_COMPANION_BBS_BLE` the second link may also subscribe to the NUS and be a full companion client.
The GATT database does not change. A link takes its role with its first NUS command, not with the subscription: a bond
restores the subscription also on a link that is only there for the BBS service.

- **Which link is the app's.** The node saves the identity address of the first NUS client as the primary
  (`ble/primary` in the Zephyr settings, beside the bonds). Once saved, only that client takes the app link, whichever
  connects first; any other is the second client. Deleting its bond forgets it, as `set ble.primary clear` does.
  It is saved with a command, once the address is its identity: while pairing it may still be a private one. A peer
  whose private address never resolves is not saved.
- **Its own queue.** Messages that arrive while the second client is connected are also kept in a queue of its own
  (1536 bytes, in RAM), with its own message-waiting re-prompt. It never reads or advances the app's offline queue.
- **Its own replies.** Its replies reach it alone and no other client's reply is copied to it. Pushes still go to all.
  A v-contact CLI reply is a queued message, so it enters the asker's queue only (notices enter both).
  A reply it has no room for waits in `PrivateClientSerial`: only its own commands and pushes stop meanwhile.
- **The app's session is left alone.** Its `CMD_APP_START` resets only its own session, its `CMD_DEVICE_QUERY` does
  not change the frame format of queued messages, and it does not count as a connected app (display, buzzer,
  message-waiting re-prompts, session cleanup). There is one contact dump at a time: the app asking for its contacts
  ends the second client's with an error, sent after any reply held for it.
- **One sign buffer** (8 KB of heap). It serves the client that sent `CMD_SIGN_START` and is freed when that client's
  session ends. The app may take it over; the second client gets `ERR_BAD_STATE` while the app's side holds it.
- The primary is bond state, not a preference: it lives and goes with the bond, so it is not in `prefs.json`.

## Consequences

- One thing at a time on the second link. A second client and a BBS client together leave no link for the phone.
- The second client does not get the messages that arrived while it was away; they stay in the app's queue.
- A device that is not the primary is the second client even when it connects alone, so it no longer drains the
  offline queue. Clear the primary to hand the node to another device.
- After an update no primary is saved: the first NUS client to connect becomes it.
- Messages one client sends are not shown to the other.
- Login and status requests to repeaters keep one pending slot for all clients.
- A new phone paired while the old bond is still stored is the second client until `set ble.primary clear` and a
  reconnection.
- Every paired device has full companion access, as before.
- About 8.5 KB more RAM in a build with the BBS modem.
