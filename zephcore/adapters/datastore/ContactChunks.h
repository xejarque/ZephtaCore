/*
 * SPDX-License-Identifier: MIT
 * Companion contacts in chunk files "<base>.0", "<base>.1", ... of up to CONTACT_CHUNK_RECS
 * records of the Arduino contacts3 format, in load order. A save rewrites only the chunks whose
 * bytes changed, so a save needs one chunk of free space, not a second copy of every contact.
 * The legacy single file <base> is moved into chunks on load from its tail, a chunk at a time,
 * so the move too needs one chunk of free space.
 *
 * Fs: exists(path), remove(path), open_read(path), read(buf, len) (bytes read, 0 at end, < 0 on
 * error), close_read(), open_write(path) (no truncation), write(buf, len), close_write(commit,
 * len) (commit: truncate to len and sync; false on any failure). One file is open for reading
 * and one for writing.
 */

#pragma once

#include <stdint.h>
#include <stdio.h>
#include <string.h>

static constexpr size_t CONTACT_REC_SZ = 152;
static constexpr uint32_t CONTACT_CHUNK_RECS = 26;  /* 3952 B: one 4 KB LittleFS block */
static constexpr size_t CONTACT_CHUNK_PATH_MAX = 32;

inline void contact_chunk_path(char path[CONTACT_CHUNK_PATH_MAX], const char *base, uint32_t chunk)
{
	snprintf(path, CONTACT_CHUNK_PATH_MAX, "%s.%u", base, (unsigned)chunk);
}

/* Passes the whole records of path, up to max, to on() until it refuses one. The number passed;
 * *stopped is set when on() refused one, *failed when path exists and could not be read. */
template <class Fs, class On>
uint32_t contact_file_load(Fs &fs, const char *path, uint32_t max, On on, bool *stopped, bool *failed)
{
	uint8_t rec[CONTACT_REC_SZ];
	uint32_t n = 0;

	*stopped = false;
	if (!fs.exists(path)) {
		return 0;
	}
	if (!fs.open_read(path)) {
		*failed = true;
		return 0;
	}
	while (n < max) {
		const long got = fs.read(rec, CONTACT_REC_SZ);

		if (got != (long)CONTACT_REC_SZ) {
			*failed = *failed || got < 0;
			break;
		}
		if (!on(rec)) {
			*stopped = true;
			break;
		}
		n++;
	}
	fs.close_read();
	return n;
}

/* Chunks in order from first, up to the first one missing or not full. */
template <class Fs, class On>
uint32_t contact_chunks_load(Fs &fs, const char *base, On on, bool *failed, uint32_t first = 0)
{
	char path[CONTACT_CHUNK_PATH_MAX];
	uint32_t total = 0;
	bool stopped = false;

	for (uint32_t chunk = first; !stopped; chunk++) {
		contact_chunk_path(path, base, chunk);
		const uint32_t n = contact_file_load(fs, path, CONTACT_CHUNK_RECS, on, &stopped, failed);

		total += n;
		if (n < CONTACT_CHUNK_RECS) {
			break;
		}
	}
	return total;
}

/* Removes the chunks from first on, the last first, so the chunks left never have a gap. */
template <class Fs> bool contact_chunks_remove_from(Fs &fs, const char *base, uint32_t first)
{
	char path[CONTACT_CHUNK_PATH_MAX];
	uint32_t end = first;

	for (;; end++) {
		contact_chunk_path(path, base, end);
		if (!fs.exists(path)) {
			break;
		}
	}
	while (end-- > first) {
		contact_chunk_path(path, base, end);
		if (!fs.remove(path)) {
			return false;
		}
	}
	return true;
}

/* Writes the records next(&cursor, rec) gives from cursor 0 until it returns false, then removes
 * the chunks past the last one used. next() must give the same records for the same cursor. */
template <class Fs, class Next>
bool contact_chunks_save(Fs &fs, const char *base, Next next, uint32_t *saved, uint32_t *rewritten)
{
	char path[CONTACT_CHUNK_PATH_MAX];
	uint8_t rec[CONTACT_REC_SZ];
	uint8_t have[CONTACT_REC_SZ];
	uint32_t cursor = 0;
	uint32_t chunk = 0;

	*saved = 0;
	*rewritten = 0;
	for (;; chunk++) {
		const uint32_t start = cursor;
		uint32_t n = 0;

		contact_chunk_path(path, base, chunk);
		const bool opened = fs.exists(path) && fs.open_read(path);
		bool same = opened;

		while (n < CONTACT_CHUNK_RECS && next(&cursor, rec)) {
			same = same && fs.read(have, CONTACT_REC_SZ) == (long)CONTACT_REC_SZ &&
			       memcmp(have, rec, CONTACT_REC_SZ) == 0;
			n++;
		}
		same = same && fs.read(have, 1) <= 0;
		if (opened) {
			fs.close_read();
		}
		if (n == 0) {
			break;
		}
		if (!same) {
			bool ok = fs.open_write(path);

			cursor = start;
			for (uint32_t i = 0; ok && i < n; i++) {
				ok = next(&cursor, rec) && fs.write(rec, CONTACT_REC_SZ);
			}
			if (!fs.close_write(ok, n * CONTACT_REC_SZ) || !ok) {
				return false;
			}
			(*rewritten)++;
		}
		*saved += n;
		if (n < CONTACT_CHUNK_RECS) {
			chunk++;
			break;
		}
	}
	return contact_chunks_remove_from(fs, base, chunk);
}

/* Moves the legacy file's first recs records into chunks, the last chunk first: each chunk is
 * written, then the legacy file is cut to the records before it. With resumed, the chunks past
 * the legacy records are a cut move's; otherwise every chunk is stale and removed first. */
template <class Fs> bool contact_chunks_migrate(Fs &fs, const char *base, uint32_t recs, bool resumed)
{
	char path[CONTACT_CHUNK_PATH_MAX];
	uint8_t rec[CONTACT_REC_SZ];

	if (!resumed && !contact_chunks_remove_from(fs, base, 0)) {
		return false;
	}
	while (recs > 0) {
		const uint32_t chunk = (recs - 1) / CONTACT_CHUNK_RECS;
		const uint32_t from = chunk * CONTACT_CHUNK_RECS;

		if (!fs.open_read(base)) {
			return false;
		}
		contact_chunk_path(path, base, chunk);
		bool ok = fs.open_write(path);

		for (uint32_t i = 0; ok && i < recs; i++) {
			ok = fs.read(rec, CONTACT_REC_SZ) == (long)CONTACT_REC_SZ &&
			     (i < from || fs.write(rec, CONTACT_REC_SZ));
		}
		fs.close_read();
		if (!fs.close_write(ok, (recs - from) * CONTACT_REC_SZ) || !ok) {
			return false;
		}
		if (!fs.open_write(base) || !fs.close_write(true, from * CONTACT_REC_SZ)) {
			return false;
		}
		recs = from;
	}
	return fs.remove(base);
}

/* Loads the legacy file, and the chunks a cut move left past it, then moves it into chunks;
 * without a legacy file, loads the chunks. The load order is the legacy file's. *failed: a file
 * could not be read, nothing was moved, and the caller must not save over what it did not get. */
template <class Fs, class On>
uint32_t contact_store_load(Fs &fs, const char *base, On on, bool *migrated, bool *failed)
{
	*migrated = false;
	*failed = false;
	if (!fs.exists(base)) {
		return contact_chunks_load(fs, base, on, failed);
	}

	char path[CONTACT_CHUNK_PATH_MAX];
	bool stopped = false;
	bool never;
	uint32_t n = 0;
	const uint32_t recs = contact_file_load(fs, base, UINT32_MAX, [&](const uint8_t *rec) {
		stopped = stopped || !on(rec);
		n += stopped ? 0 : 1;
		return true;
	}, &never, failed);

	contact_chunk_path(path, base, recs / CONTACT_CHUNK_RECS);
	const bool resumed = recs % CONTACT_CHUNK_RECS == 0 && fs.exists(path);

	if (resumed && !stopped && !*failed) {
		n += contact_chunks_load(fs, base, on, failed, recs / CONTACT_CHUNK_RECS);
	}
	*migrated = !*failed && contact_chunks_migrate(fs, base, recs, resumed);
	return n;
}

/* contact_chunks_save(). A legacy file still to be moved is moved first, and the save is refused
 * if that fails: chunks written then would be read as the tail of a cut move. */
template <class Fs, class Next>
bool contact_store_save(Fs &fs, const char *base, Next next, uint32_t *saved, uint32_t *rewritten)
{
	*saved = 0;
	*rewritten = 0;
	if (fs.exists(base)) {
		bool migrated;
		bool failed;

		contact_store_load(fs, base, [](const uint8_t *) { return true; }, &migrated, &failed);
		if (!migrated) {
			return false;
		}
	}
	return contact_chunks_save(fs, base, next, saved, rewritten);
}
