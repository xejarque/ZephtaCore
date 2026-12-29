/*
 * SPDX-License-Identifier: MIT
 * ZephtaCore: replay guard for the CLI commands a companion takes over the air, as the servers'
 * ClientInfo::last_timestamp: each sender's newest accepted timestamp, from a floor set at boot.
 * RAM only, main thread only. Pure code, host tested.
 */

#pragma once

#include <stdint.h>
#include <string.h>

class CliReplay {
public:
	static const int SLOTS = 8;
	static const int KEY_LEN = 6;
	static const uint32_t BOOT_SLACK_S = 10;  /* REPLAY_BOOT_SLACK of the servers */

	/* At boot: nothing stamped before now, less the slack, is taken. */
	void begin(uint32_t now) { _taken.floor = _boot = now > BOOT_SLACK_S ? now - BOOT_SLACK_S : 0; }

	/* True once for each newer timestamp of a sender. */
	bool accept(const uint8_t *key, uint32_t timestamp) { return _taken.raise(key, timestamp); }

	/* A refused command to answer: its sender was not taken since boot and it is not newer than the
	 * boot floor, so that clock may be behind ours, which it cannot tell from silence. True once
	 * for each newer timestamp of a sender: a recorded command heard again gets no answer. */
	bool tellBehind(const uint8_t *key, uint32_t timestamp)
	{
		return timestamp <= _boot && !_taken.find(key) && _told.raise(key, timestamp);
	}

private:
	struct Slot {
		uint8_t key[KEY_LEN];
		uint32_t mark;  /* 0 = free */
	};

	/* The newest timestamp of each sender. */
	struct Marks {
		Slot slots[SLOTS] = {};
		uint32_t floor = 0;  /* for a sender without a slot */

		Slot *find(const uint8_t *key)
		{
			for (Slot &s : slots) {
				if (s.mark != 0 && memcmp(s.key, key, KEY_LEN) == 0) {
					return &s;
				}
			}
			return nullptr;
		}

		bool raise(const uint8_t *key, uint32_t timestamp)
		{
			Slot *slot = find(key);

			if (timestamp <= (slot ? slot->mark : floor)) {
				return false;
			}
			if (!slot) {
				slot = &slots[0];
				for (Slot &s : slots) {
					if (s.mark < slot->mark) {
						slot = &s;  /* a free slot, else the oldest mark */
					}
				}
				if (slot->mark > floor) {
					floor = slot->mark;  /* the sender forgotten here is not replayed either */
				}
				memcpy(slot->key, key, KEY_LEN);
			}
			slot->mark = timestamp;
			return true;
		}
	};

	Marks _taken;  /* commands run */
	Marks _told;   /* commands answered as older than the boot */
	uint32_t _boot = 0;
};
