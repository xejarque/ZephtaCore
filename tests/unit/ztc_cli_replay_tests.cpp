// CliReplay (helpers/CliReplay.h): a CLI command recorded on the air does not run twice on a companion.
#include "test.h"
#include <helpers/CliReplay.h>

#include <cstdint>

namespace {
constexpr uint32_t BOOT = 1700000000;
const uint8_t BOB[6] = {0xB0, 1, 2, 3, 4, 5};
const uint8_t ANN[6] = {0xA0, 1, 2, 3, 4, 5};
}  // namespace

TEST(cli_replay_once, "ZTC-CLIREPLAY-001", "A command runs once: the same timestamp and older ones are refused, newer ones and other senders are not") {
	CliReplay r;
	r.begin(BOOT);
	CHECK(r.accept(BOB, BOOT + 5));
	CHECK(!r.accept(BOB, BOOT + 5));
	CHECK(!r.accept(BOB, BOOT + 4));
	CHECK(r.accept(ANN, BOOT + 5));
	CHECK(r.accept(BOB, BOOT + 6));                                    // getCurrentTimeUnique() of two commands in one second
	CHECK(!r.accept(BOB, BOOT + 5));
}

TEST(cli_replay_boot, "ZTC-CLIREPLAY-002", "A command from before the boot is refused; a sender whose clock is up to 9 s slow is not") {
	CliReplay r;
	r.begin(BOOT);
	CHECK(!r.accept(BOB, BOOT - 3600));                                // the "reboot" that caused this boot
	CHECK(!r.accept(BOB, BOOT - 10));
	CHECK(r.accept(BOB, BOOT - 9));
	CliReplay unset;
	unset.begin(3);                                                    // no clock: no floor, and no wrap below zero
	CHECK(unset.accept(BOB, 1));
}

TEST(cli_replay_behind, "ZTC-CLIREPLAY-004", "A sender stuck behind the boot floor can be told; a repeat or an old command of one already taken is not answered") {
	CliReplay r;
	r.begin(BOOT);
	CHECK(!r.accept(BOB, BOOT - 3600));
	CHECK(r.tellBehind(BOB, BOOT - 3600));
	CHECK(!r.tellBehind(BOB, BOOT + 1));
	CHECK(r.accept(BOB, BOOT + 5));
	CHECK(!r.tellBehind(BOB, BOOT + 5));
	CHECK(!r.tellBehind(BOB, BOOT - 3600));
	CHECK(r.tellBehind(ANN, BOOT - 10));
}

TEST(cli_replay_behind_evicted, "ZTC-CLIREPLAY-005", "A sender that lost its place, or one behind the mark it left, is not told its command is older than the boot") {
	CliReplay r;
	r.begin(BOOT);
	uint8_t key[6] = {0, 9, 9, 9, 9, 9};
	for (int i = 0; i <= CliReplay::SLOTS; i++) {
		key[0] = uint8_t(i);
		CHECK(r.accept(key, BOOT + 100 + uint32_t(i)));
	}
	key[0] = 0;
	CHECK(!r.accept(key, BOOT + 100));                                 // the retry of a command that ran
	CHECK(!r.tellBehind(key, BOOT + 100));
	CHECK(!r.accept(BOB, BOOT + 50));
	CHECK(!r.tellBehind(BOB, BOOT + 50));
	CHECK(r.tellBehind(BOB, BOOT - 10));
}

TEST(cli_replay_told_once, "ZTC-CLIREPLAY-006", "A recorded command from before the boot is answered once, also after its sender lost its place; the sender's next one is answered") {
	CliReplay r;
	r.begin(BOOT);
	CHECK(r.tellBehind(BOB, BOOT - 3600));
	CHECK(!r.tellBehind(BOB, BOOT - 3600));
	CHECK(!r.tellBehind(BOB, BOOT - 3700));
	CHECK(r.tellBehind(BOB, BOOT - 3590));
	CHECK(r.tellBehind(ANN, BOOT - 3600));                             // another sender has its own turn
	uint8_t key[6] = {0, 9, 9, 9, 9, 9};
	for (int i = 0; i < CliReplay::SLOTS; i++) {
		key[0] = uint8_t(i);
		CHECK(r.tellBehind(key, BOOT - 100 + uint32_t(i)));
	}
	CHECK(!r.tellBehind(BOB, BOOT - 3590));
	CHECK(!r.tellBehind(ANN, BOOT - 3600));
	CHECK(r.accept(BOB, BOOT + 5));                                    // none of it holds back a command that runs
}

TEST(cli_replay_full, "ZTC-CLIREPLAY-003", "A sender that lost its place in a full table cannot be replayed") {
	CliReplay r;
	r.begin(BOOT);
	uint8_t key[6] = {0, 9, 9, 9, 9, 9};
	for (int i = 0; i <= CliReplay::SLOTS; i++) {                      // one more than fits: the first is forgotten
		key[0] = uint8_t(i);
		CHECK(r.accept(key, BOOT + 100 + uint32_t(i)));
	}
	for (int i = 0; i <= CliReplay::SLOTS; i++) {
		key[0] = uint8_t(i);
		CHECK(!r.accept(key, BOOT + 100 + uint32_t(i)));
	}
	key[0] = 0;
	CHECK(r.accept(key, BOOT + 200));                                  // and its next command runs
}
