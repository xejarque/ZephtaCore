/*
 * SPDX-License-Identifier: MIT
 * Companion contacts in chunk files "<base>.0", "<base>.1", ... of up to CONTACT_CHUNK_RECS
 * records of the Arduino contacts3 format, in load order. A save rewrites only the chunks whose
 * bytes changed, so a save needs one chunk of free space, not a second copy of every contact.
 * The legacy single file <base> is not read.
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

/* Chunks in order, up to the first one missing or not full. *failed: a file could not be read, and
 * the caller must not save over what it did not get. */
template <class Fs, class On>
uint32_t contact_chunks_load(Fs &fs, const char *base, On on, bool *failed)
{
	char path[CONTACT_CHUNK_PATH_MAX];
	uint32_t total = 0;
	bool stopped = false;

	for (uint32_t chunk = 0; !stopped; chunk++) {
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
