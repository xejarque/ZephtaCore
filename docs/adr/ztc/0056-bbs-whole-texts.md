# ztc ADR 0056 — The repeater BBS sends every text whole and fills its messages

Status: accepted (2026-12-30). Amends ADR 0033.

## Context

A reply was one message of at most 150 B, so lists cut what they held: the wall showed 35 of the 100 B it stored,
the room 43, a poll question 43 and the MOTD 43. Some items were left out altogether: the fourth option of a long
poll, bulletins and matches past the first few. MeshCore carries 160 B (`MAX_TEXT_LEN`), and two items per request
made reading a list cost one request after another.

## Decision

- A reply fills a MeshCore message: 160 B. A part carries all of it but its header.
- Posts, mail and wall keep 154 B, one limit: what fits in a message after the shortest command, `/wall `. Room
  posts keep MeshCore's 151.
- A request ending in `full` is answered whole, in `PART` messages when one is not enough.
- The wall, a board, the mail list and the room are then asked by first item and answer `<first>/<total>`, with
  whole items until four messages are full (`PAGE_PARTS`), one at least.
- Other lists keep page numbers, with more items per page.
- Without `full` the replies are as before, but a poll cuts its options instead of leaving some out.
- TEXT mode still lists previews; reading a post, a mail or a bulletin, and the poll, sends it whole, in plain
  messages when one is not enough.
- `HELLO` says `v=2`, so a client can tell this node from an older one. The apps of this release do not check it:
  nodes and apps are updated together.

No BBS was in public use, so nothing stored or synced by an earlier build is kept compatible.

## Consequences

- A request may cost four messages of airtime and four tokens of the reply bucket.
- A board post no longer fits a BBS of an earlier build: it refuses it when shared boards are synced.
- Sixteen replies are kept to be sent again, not eight: one answer may take four.
- Records are longer: a full volume holds fewer of them, and `POST_VICTIMS` is five.
