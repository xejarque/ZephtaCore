# ztc ADR 0052 — Meshtastic position on its own interval, every 24 h

Status: accepted (2026-12-24). Amends ADR 0025. Not tried on hardware.

## Context

Both roles sent their position after each periodic NodeInfo: every 12 h, 30 s after every boot, and 30 s after any
`mt.` setting changed. It had no interval of its own and skipped the NodeInfo's limits. A network monitor that follows
the meshtastic.es recommendation, one position a day from a fixed node, reported two ZephtaCore nodes at 3 and 4 a day.

Meshtastic's `PositionModule` (firmware `develop` `11e3b2801`, 2026-11-07) has its own interval,
`position_broadcast_secs`: 12 h by default on a router and 1 h on other roles, with a floor of 6 h 6 min for a node
that does not move. It sends only while the channel was busy less than 25 % of the last minute, and tries again at its
next run when it has no position or the channel is busy. It keeps the time of the last one across reboots.

## Decision

- `mt.position.interval` (`prefs.json` `mt{pos_s}`), 0 or 600 to 604800 s, **86400 by default** in both roles: the
  recommendation above, less often than an official node.
- `mt::PositionTimer` arms at boot and when this interval changes or Meshtastic is switched on, not when another
  `mt.` setting changes.
- The 25 % limit of `PositionModule`. A round that sends nothing comes again after 10 minutes, so a node without a
  GPS fix at boot does not wait a day.
- The NodeInfo keeps its 12 h.
- An installed node takes the new default. One with the NodeInfo off (`ni_s` 0) and no `pos_s` stored sent no
  position before, and stays that way.

## Consequences

- A fixed node sends one position a day, plus one per boot and one per answer to a "request position".
- A node that moves is also seen moving once a day, unless its interval is lowered: Meshtastic's smart broadcast is not
  reproduced.
- Left out: the time of the last position across reboots, which needs a flash write per position.
