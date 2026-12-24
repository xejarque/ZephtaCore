#include "test.h"
#include "MtContactKey.h"
#include "MtKeyCache.h"

namespace {

struct Key {
	uint8_t b[mt::kContactKeySz];
	explicit Key(uint8_t fill) { memset(b, fill, sizeof(b)); }
};

}  // namespace

TEST(mtckey_empty, "ZTC-MTCKEY-001", "A zeroed path field holds no Meshtastic key") {
	uint8_t path[64] = {};
	uint8_t out[mt::kContactKeySz];
	CHECK(!mt::contactKeyGet(path, out));
}

TEST(mtckey_put, "ZTC-MTCKEY-002", "A contact keeps its node's first key in the first 32 path bytes; another one is a conflict") {
	uint8_t path[64] = {};
	uint8_t out[mt::kContactKeySz];
	const Key first(7), other(9);
	CHECK(mt::contactKeyPut(path, first.b) == mt::ContactKey::Stored);
	CHECK(mt::contactKeyPut(path, first.b) == mt::ContactKey::Same);
	CHECK(mt::contactKeyPut(path, other.b) == mt::ContactKey::Conflict);
	CHECK(mt::contactKeyGet(path, out) && memcmp(out, first.b, sizeof(out)) == 0);
	for (size_t i = mt::kContactKeySz; i < sizeof(path); i++) CHECK(path[i] == 0);
}

TEST(mtckey_last_byte, "ZTC-MTCKEY-003", "A key whose only set byte is the last one is still a key") {
	uint8_t path[64] = {};
	uint8_t out[mt::kContactKeySz];
	path[mt::kContactKeySz - 1] = 1;
	CHECK(mt::contactKeyGet(path, out));
}

TEST(mtckey_loose_remove, "ZTC-MTCKEY-004", "A loose key removed is gone and the others stay") {
	mt::KeyCache<4> keys;
	uint8_t out[32];
	const Key a(1), b(2);
	keys.put(10, a.b);
	keys.put(11, b.b);
	keys.remove(10);
	keys.remove(99);
	CHECK(!keys.get(10, out));
	CHECK(keys.get(11, out) && out[0] == 2);
}

TEST(mtckey_nodeinfo_taken, "ZTC-MTCKEY-005", "A NodeInfo from a node whose key is known is taken only with that same key") {
	const Key first(7), other(9), none(0);
	CHECK(mt::nodeInfoTaken(nullptr, true, first.b));
	CHECK(mt::nodeInfoTaken(nullptr, false, none.b));
	CHECK(mt::nodeInfoTaken(first.b, true, first.b));
	CHECK(!mt::nodeInfoTaken(first.b, true, other.b));
	CHECK(!mt::nodeInfoTaken(first.b, false, none.b));
}
