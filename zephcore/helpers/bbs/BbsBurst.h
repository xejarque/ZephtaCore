/*
 * SPDX-License-Identifier: MIT
 * A @B1: reply too long for one message, sent as "@B1:PART:<seq>:<i>/<n>:<chunk>" frames.
 * The chunks, joined in order, are what follows "@B1:OK:<seq>:" in a single reply.
 */

#pragma once

#include <stddef.h>
#include <stdio.h>
#include <string.h>

#include "ZCommand.h"
#include "BbsTypes.h"

namespace bbs {

/* Messages a list asked whole may take. */
static constexpr unsigned PAGE_PARTS = 4;

class ReplyBurst {
public:
	/* Holds what PAGE_PARTS messages carry, and every bulletin title. */
	static constexpr size_t BODY_CAP = 672;

	/* What a part carries after its header, with a one-digit index and count. */
	static size_t chunkRoom(const char* seq)
	{
		return MAX_REPLY_BYTES - strlen("@B1:PART:") - strlen((seq && seq[0]) ? seq : "0") - strlen(":9/9:");
	}

	/* Where the NUL-terminated text to send is written, before start(). */
	char* body() { return _body; }

	/* Cuts body() into parts and returns how many there are. A null seq makes plain messages, for TEXT mode. */
	unsigned start(const char* seq)
	{
		_plain = !seq;
		snprintf(_seq, sizeof(_seq), "%s", (seq && seq[0]) ? seq : "0");
		_parts = 0;
		for (size_t at = 0; _body[at]; at += chunkLen(at)) {
			_parts++;
		}
		_sent = 0;
		_at = 0;
		return _parts;
	}

	/* Writes the next part; false when all of them have been taken. */
	bool next(char* out, size_t cap)
	{
		if (_sent >= _parts) {
			return false;
		}
		const size_t n = chunkLen(_at);
		if (_plain) {
			snprintf(out, cap, "%.*s", (int)n, _body + _at);
		} else {
			snprintf(out, cap, "@B1:PART:%s:%u/%u:%.*s", _seq, _sent + 1, _parts, (int)n, _body + _at);
		}
		_at += n;
		_sent++;
		return true;
	}

	void clear()
	{
		_parts = 0;
		_sent = 0;
	}

private:
	/* Never inside a UTF-8 sequence, unless the text is not UTF-8 at all. */
	size_t chunkLen(size_t at) const
	{
		const size_t room = _plain ? MAX_REPLY_BYTES : chunkRoom(_seq);
		const size_t n = zcmd::utf8Cut(_body + at, room);
		return n ? n : room;
	}

	char _body[BODY_CAP] = "";
	char _seq[12] = "0";
	size_t _at = 0;
	unsigned _parts = 0;
	unsigned _sent = 0;
	bool _plain = false;
};

}  // namespace bbs
