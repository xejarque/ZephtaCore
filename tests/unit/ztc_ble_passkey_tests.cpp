#include "test.h"
#include "BlePasskey.h"

namespace {

struct FixedRng : mesh::RNG {
	uint32_t value;
	int draws = 0;
	explicit FixedRng(uint32_t v) : value(v) {}
	void random(uint8_t *dest, size_t sz) override
	{
		draws++;
		memcpy(dest, &value, sz < sizeof(value) ? sz : sizeof(value));
	}
};

}  // namespace

TEST(ble_passkey_saved, "ZTC-BLEPIN-001", "A saved six-digit PIN is used with and without a screen, and draws nothing") {
	FixedRng rng(5);
	CHECK(blePasskeyFor(100000, 123456, true, rng) == 100000);
	CHECK(blePasskeyFor(999999, 123456, false, rng) == 999999);
	CHECK(rng.draws == 0);
}

TEST(ble_passkey_screen, "ZTC-BLEPIN-002", "Without a saved PIN, a node with a screen draws one of six digits") {
	FixedRng low(0), high(899999), wraps(900000);
	CHECK(blePasskeyFor(0, 123456, true, low) == 100000);
	CHECK(blePasskeyFor(0, 123456, true, high) == 999999);
	CHECK(blePasskeyFor(0, 123456, true, wraps) == 100000);
	CHECK(blePasskeyFor(99999, 123456, true, high) == 999999);
}

TEST(ble_passkey_build, "ZTC-BLEPIN-003", "Without a saved PIN, a node with no screen or a build with its own passkey keeps the build's") {
	FixedRng rng(5);
	CHECK(blePasskeyFor(0, 123456, false, rng) == 123456);
	CHECK(blePasskeyFor(0, 654321, true, rng) == 654321);
	CHECK(rng.draws == 0);
}
