/*
 * SPDX-License-Identifier: MIT
 * What the repeater BBS sends to Meshtastic nodes: which node each user wrote from, one message
 * going out a frame at a time, and the notifications waiting for it.
 */

#pragma once

#include <stdint.h>
#include <string.h>

#include "BbsBurst.h"
#include "BbsTypes.h"

namespace bbs {

class MtOutbox {
public:
	static constexpr int WRITERS = 16;
	static constexpr int WAITING = 4;
	static constexpr uint8_t TRIES = 3;
	static constexpr uint32_t RETRY_MS = 2000;
	/* No gap between frames is longer: a due time further ahead is a stale one. */
	static constexpr uint32_t MAX_GAP_MS = 60000;

	struct Frame {
		uint32_t node;
		uint8_t hop_limit;
		bool notice; /* a notification or bot move, not an answer */
		uint8_t key[PUBKEY_LEN];
		char text[MAX_REPLY_BYTES + 1];
	};

	void clear()
	{
		memset(_writers, 0, sizeof(_writers));
		_next_writer = 0;
		_count = 0;
		_sending = false;
	}

	/* A direct message from node opened with key, so that key is there. */
	void wrote(const uint8_t key[PUBKEY_LEN], uint32_t node, uint8_t hop_limit)
	{
		int slot = find(key);
		if (slot < 0) {
			slot = _next_writer;
			_next_writer = (_next_writer + 1) % WRITERS;
			memcpy(_writers[slot].key, key, PUBKEY_LEN);
		}
		_writers[slot].node = node;
		_writers[slot].hop_limit = hop_limit;
	}

	bool writer(const uint8_t key[PUBKEY_LEN], uint32_t& node, uint8_t& hop_limit) const
	{
		const int slot = find(key);
		if (slot < 0) {
			return false;
		}
		node = _writers[slot].node;
		hop_limit = _writers[slot].hop_limit;
		return true;
	}

	/* A notification or bot move for a Meshtastic user; false when there is no room. A known
	 * writer takes the place of one that has not written since boot. */
	bool queue(const uint8_t key[PUBKEY_LEN], const char* text)
	{
		if (_count >= WAITING && !(find(key) >= 0 && dropStranger())) {
			return false;
		}
		Waiting& w = _waiting[_count++];
		memcpy(w.key, key, PUBKEY_LEN);
		snprintf(w.text, sizeof(w.text), "%s", text);
		return true;
	}

	bool queued() const { return _count > 0; }
	bool busy() const { return _sending; }

	/* While not busy: the oldest one waiting, its text into text(). */
	bool takeQueued(uint8_t key[PUBKEY_LEN])
	{
		if (_sending || _count == 0) {
			return false;
		}
		memcpy(key, _waiting[0].key, PUBKEY_LEN);
		memcpy(_frame.text, _waiting[0].text, sizeof(_frame.text));
		_burst.clear();
		_count--;
		memmove(&_waiting[0], &_waiting[1], (size_t)_count * sizeof(_waiting[0]));
		return true;
	}

	/* The message going out: write text() and burst() while not busy, then start(). */
	char* text() { return _frame.text; }
	static constexpr size_t textCap() { return MAX_REPLY_BYTES + 1; }
	ReplyBurst& burst() { return _burst; }

	/* Due at due_ms, or later if the frame before still has the air. */
	void start(uint32_t node, const uint8_t key[PUBKEY_LEN], uint8_t hop_limit, uint32_t due_ms,
		   bool notice = false)
	{
		_frame.notice = notice;
		_frame.node = node;
		_frame.hop_limit = hop_limit;
		memcpy(_frame.key, key, PUBKEY_LEN);
		_due = (_free_at - due_ms) < MAX_GAP_MS ? _free_at : due_ms;
		_tries = 0;
		_sending = _frame.text[0] != '\0';
	}

	uint32_t dueAt() const { return _due; }

	/* The frame to send now, or nullptr. */
	const Frame* due(uint32_t now_ms) const
	{
		return _sending && (int32_t)(now_ms - _due) >= 0 ? &_frame : nullptr;
	}

	/* The frame due() gave went out; the next one waits gap_ms. */
	void sent(uint32_t now_ms, uint32_t gap_ms)
	{
		_free_at = now_ms + gap_ms;
		_due = _free_at;
		_tries = 0;
		_sending = _burst.next(_frame.text, sizeof(_frame.text));
	}

	/* It was refused: offered again, then the whole message is dropped. */
	void refused(uint32_t now_ms)
	{
		_due = now_ms + RETRY_MS;
		if (++_tries >= TRIES) {
			_sending = false;
		}
	}

private:
	struct Writer {
		uint32_t node;
		uint8_t hop_limit;
		uint8_t key[PUBKEY_LEN];
	};
	struct Waiting {
		uint8_t key[PUBKEY_LEN];
		char text[MAX_REPLY_BYTES + 1];
	};

	bool dropStranger()
	{
		for (int i = 0; i < _count; i++) {
			if (find(_waiting[i].key) < 0) {
				_count--;
				memmove(&_waiting[i], &_waiting[i + 1], (size_t)(_count - i) * sizeof(_waiting[0]));
				return true;
			}
		}
		return false;
	}

	/* Node 0 is nobody: an empty slot. */
	int find(const uint8_t key[PUBKEY_LEN]) const
	{
		for (int i = 0; i < WRITERS; i++) {
			if (_writers[i].node != 0 && memcmp(_writers[i].key, key, PUBKEY_LEN) == 0) {
				return i;
			}
		}
		return -1;
	}

	Writer _writers[WRITERS] = {};
	int _next_writer = 0;
	Waiting _waiting[WAITING] = {};
	int _count = 0;
	Frame _frame = {};
	ReplyBurst _burst;
	uint32_t _due = 0;
	uint32_t _free_at = 0;
	uint8_t _tries = 0;
	bool _sending = false;
};

}  // namespace bbs
