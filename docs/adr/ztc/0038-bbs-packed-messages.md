# ztc ADR 0038 — Store BBS messages by byte length

Follow the companion offline queue's length prefix principle (ztc ADR 0030).
Keep the radio protocol, keys and in-memory records unchanged. Local board
and mail files use record tags 0xb001 and 0xb002. After the fixed metadata
come two one-byte lengths and the two terminated strings. A local post costs
52 bytes plus the name and text lengths in bytes. Mail costs 84 plus both
lengths. Shared boards use version 2 and a 54-byte overhead including the
local sequence and moderation flags. Their scratch array is packed forwards
and decoded backwards so no second array is needed.

This is a pre-release change without migration. Reject unknown formats and
malformed lengths. Do not format a volume on parse errors. Pin, delete and
mail read flags occupy the first two metadata bytes of local records. The
index stores byte offsets and is rebuilt after mutations. On replacement
copy the tail from the end of the old record, regardless of the new length.

Retain the atomic file budget of ztc ADR 0037. The size of an incoming post
determines whether it fits. The maximum-length count is a reference. Lite
now indexes up to 160 local posts per board and accepts 32 mails globally.
On a full board one post replaces as many old ones as its size needs:
deleted records first, then the oldest without a pin, up to four, which is
what the longest post needs if all of them are the shortest. All leave in the
same atomic replacement, so a power cut keeps either the old board or the new
one. It is rejected only when the posts without a pin do not free enough
space, and then nothing is deleted. The first version replaced a single post,
so a long one was rejected for as long as the oldest was short. Full boards
with pins preserve them. Shared replication keeps its independent 32-entry window.

Only one board is scanned at a time. Overlay the 6400-byte shared scratch
array and local post index in one backend workspace. Invalidate the local
index before selecting shared entries, including on an unsuccessful scan. The
list of a mailbox uses the same workspace (2026-12-26): 256 keys are 2 KiB, and
on the main stack they overflowed it (#177).
With external BSS, use internal buffers for flash transfers. The full index
takes 16384 bytes and Lite takes 1280. Each profile pays for the larger of
its index and the shared scratch array. A shared file with 32 posts, each
with 8 name bytes and 40 text bytes, uses 3264 payload bytes instead of 6400.
