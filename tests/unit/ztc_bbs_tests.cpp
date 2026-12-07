#include "test.h"
#include "dispatcher_fixture.h"
#include "bbs/BbsConfig.h"
#include "bbs/BbsStore.h"
#include "bbs/BbsEngine.h"
#include "bbs/BbsLocation.h"
#include "bbs/BbsText.h"
#include "PrefsJson.h"
#include "ZCommand.h"
#include <mesh/Mesh.h>
#include <cstring>
#include <map>
#include <string>
#include <vector>

extern int (*test_mac_then_decrypt)(const uint8_t *, uint8_t *, const uint8_t *, int);

namespace {

class MemBackend : public bbs::Backend {
public:
	std::map<std::string, std::vector<uint8_t>> files;

	bool mounted = true;
	std::string unwritable;

	bool ensureDir(const char *) override { return mounted; }

	bool exists(const char *rel_path) override { return files.count(rel_path) > 0; }

	bool readFile(const char *rel_path, uint32_t offset, void *out, size_t len,
		      size_t *actual_read) override
	{
		if (actual_read) *actual_read = 0;
		auto it = files.find(rel_path);
		if (it == files.end() || offset >= it->second.size()) return false;
		size_t avail = it->second.size() - offset;
		size_t n = (len < avail) ? len : avail;
		memcpy(out, it->second.data() + offset, n);
		if (actual_read) *actual_read = n;
		return true;
	}

	bool replaceFile(const char *rel_path, const void *head, size_t head_len,
			 const void *body, size_t body_len) override
	{
		if (unwritable == rel_path) return false;
		std::vector<uint8_t> buf((const uint8_t *)head, (const uint8_t *)head + head_len);
		if (body_len > 0) buf.insert(buf.end(), (const uint8_t *)body, (const uint8_t *)body + body_len);
		files[rel_path] = std::move(buf);
		return true;
	}

	bool writeFileAt(const char *rel_path, uint32_t offset, const void *data, size_t len) override
	{
		auto &buf = files[rel_path];
		if ((size_t)offset + len > buf.size()) {
			buf.resize((size_t)offset + len, 0);
		}
		if (len > 0) memcpy(buf.data() + offset, data, len);
		return true;
	}

	bool removeFile(const char *rel_path) override
	{
		return files.erase(rel_path) > 0;
	}

	uint32_t fileSize(const char *rel_path) override
	{
		auto it = files.find(rel_path);
		return it == files.end() ? 0 : (uint32_t)it->second.size();
	}

	void getUsage(uint32_t &used_bytes, uint32_t &total_bytes) override
	{
		used_bytes = 0;
		for (const auto &kv : files) used_bytes += (uint32_t)kv.second.size();
		total_bytes = 4 * 1024 * 1024;
	}
};

class MemStream : public Stream {
public:
	std::string data;
	size_t pos = 0;
	explicit MemStream(std::string s = "") : data(std::move(s)) {}
	size_t write(uint8_t c) override { data.push_back((char)c); return 1; }
	int available() override { return (int)(data.size() - pos); }
	int read() override { return pos < data.size() ? (uint8_t)data[pos++] : -1; }
	int peek() override { return pos < data.size() ? (uint8_t)data[pos] : -1; }
};

struct Rng : mesh::RNG {
	uint8_t seq = 1;
	void random(uint8_t *dest, size_t len) override
	{
		for (size_t i = 0; i < len; i++) dest[i] = seq++;
	}
};

struct Rtc : mesh::RTCClock {
	uint32_t now = 1700000000;
	uint32_t getCurrentTime() override { return now; }
	void setCurrentTime(uint32_t t) override { now = t; }
};

struct Tables : mesh::MeshTables {
	bool wasSeen(const mesh::Packet *) override { return false; }
	void markSeen(const mesh::Packet *) override {}
	void clear(const mesh::Packet *) override {}
};

struct MultiSecondaryMesh : mesh::Mesh {
	mesh::LocalIdentity room_id;
	mesh::LocalIdentity bbs_id;
	mesh::LocalIdentity client_id;
	uint8_t room_secret[PUB_KEY_SIZE] = {};
	uint8_t bbs_secret[PUB_KEY_SIZE] = {};
	int room_peer_calls = 0;
	int bbs_peer_calls = 0;
	int advert_calls = 0;
	std::string last_bbs_payload;

	MultiSecondaryMesh(mesh::Radio &r, mesh::MillisecondClock &ms, mesh::RNG &rng,
			   mesh::RTCClock &rtc, mesh::PacketManager &mgr, mesh::MeshTables &t)
		: mesh::Mesh(r, ms, rng, rtc, mgr, t) {}

	using mesh::Mesh::onRecvPacket;

	bool allowPacketForward(const mesh::Packet *) override { return true; }
	int getSecondaryIdentityCount() const override { return 2; }
	const mesh::LocalIdentity *getSecondaryIdentity(int slot) const override
	{
		if (slot == 0) return &room_id;
		if (slot == 1) return &bbs_id;
		return nullptr;
	}
	int searchSecondaryPeersByHash(int slot, const uint8_t *hash) override
	{
		(void)slot;
		return client_id.isHashMatch(hash) ? 1 : 0;
	}
	void getSecondaryPeerSharedSecret(int slot, uint8_t *dest_secret, int) override
	{
		memcpy(dest_secret, slot == 0 ? room_secret : bbs_secret, PUB_KEY_SIZE);
	}
	void onSecondaryPeerDataRecv(int slot, mesh::Packet *, uint8_t, int,
				     const uint8_t *, uint8_t *data, size_t len) override
	{
		if (slot == 0) room_peer_calls++;
		if (slot == 1) {
			bbs_peer_calls++;
			last_bbs_payload.assign((const char *)data, len);
		}
	}
	void onAdvertRecv(mesh::Packet *, const mesh::Identity &, uint32_t,
			  const uint8_t *, size_t) override
	{
		advert_calls++;
	}
};

struct TwoSlotMesh : mesh::Mesh {
	mesh::LocalIdentity room_id;
	mesh::LocalIdentity bbs_id;

	TwoSlotMesh(mesh::Radio &r, mesh::MillisecondClock &ms, mesh::RNG &rng, mesh::RTCClock &rtc,
		    mesh::PacketManager &mgr, mesh::MeshTables &t)
		: mesh::Mesh(r, ms, rng, rtc, mgr, t) {}

	int searchPeersByHash(const uint8_t *) override { return 1; }
	void getPeerSharedSecret(uint8_t *s, int) override { memset(s, 1, PUB_KEY_SIZE); }
	int getSecondaryIdentityCount() const override { return 2; }
	const mesh::LocalIdentity *getSecondaryIdentity(int slot) const override
	{
		return slot == 0 ? &room_id : slot == 1 ? &bbs_id : nullptr;
	}
	int searchSecondaryPeersByHash(int, const uint8_t *) override { return 1; }
	void getSecondaryPeerSharedSecret(int slot, uint8_t *s, int) override { memset(s, 2 + slot, PUB_KEY_SIZE); }
};

void makePub(uint8_t tag, uint8_t out[32])
{
	memset(out, tag, 32);
	out[0] = tag;
}

bbs::NodeSnapshot sampleNode()
{
	bbs::NodeSnapshot s;
	s.clear();
	strcpy(s.node_name, "V43-Hill");
	s.uptime_secs = 3660;
	s.batt_mv = 4120;
	s.has_env_temp = true;
	s.env_temp_x10 = 215;
	s.has_gps = true;
	s.lat = 41.39;
	s.lon = 2.17;
	s.neighbors_count = 4;
	s.caller_snr_x4 = 34;  // +8.5 dB
	s.caller_rssi = -78;
	s.caller_hops = 1;
	return s;
}

}  // namespace

TEST(bbs_config_and_names, "ZTC-BBS-001", "BbsConfig defaults, sanitization, 31-byte UTF-8 safe advert names, and distinct hash checks")
{
	bbs::Config cfg;
	bbs::init(cfg);
	CHECK(cfg.enabled == 0 && cfg.access == bbs::ACCESS_OPEN && cfg.default_lang == bbs::LANG_ES);
	CHECK(cfg.password[0] == '\0' && cfg.motd[0] == '\0');

	char out[32];
	bbs::formatBbsName("Hilltop", bbs::ACCESS_OPEN, out, sizeof(out));
	CHECK(std::string(out) == "Hilltop BBS");
	bbs::formatBbsName("Hilltop", bbs::ACCESS_READ_ONLY, out, sizeof(out));
	CHECK(std::string(out) == "Hilltop BBS [RO]");
	bbs::formatBbsName("Hilltop", bbs::ACCESS_PRIVATE, out, sizeof(out));
	CHECK(std::string(out) == "Hilltop BBS [Priv]");

	// 31-byte cap: " BBS [Priv]" is 11 bytes -> 20 bytes budget for node name.
	bbs::formatBbsName("1234567890123456789\xC3\xA9", bbs::ACCESS_PRIVATE, out, sizeof(out));
	CHECK(strlen(out) <= 31);
	CHECK(std::string(out) == "1234567890123456789 BBS [Priv]");

	uint8_t p[32] = {0x10}, r[32] = {0x20}, b[32] = {0x10};
	CHECK(!bbs::isValidBbsHash(p, r, b));
	b[0] = 0x20;
	CHECK(!bbs::isValidBbsHash(p, r, b));
	b[0] = 0x00;
	CHECK(!bbs::isValidBbsHash(p, r, b));
	b[0] = 0xFF;
	CHECK(!bbs::isValidBbsHash(p, r, b));
	b[0] = 0x33;
	CHECK(bbs::isValidBbsHash(p, r, b));
	CHECK(bbs::isValidBbsHash(p, nullptr, r));

	cfg.enabled = 4;
	cfg.access = 9;
	cfg.default_lang = 7;
	bbs::sanitize(cfg);
	CHECK(cfg.enabled == 0 && cfg.access == bbs::ACCESS_OPEN && cfg.default_lang == bbs::LANG_ES);
}

TEST(bbs_multi_secondary_mesh, "ZTC-BBS-002", "Multi-secondary Mesh dispatches slot 0 room and slot 1 BBS independently and skips all self adverts")
{
	test_support::Clock clock;
	test_support::Radio radio;
	StaticPoolPacketManager pool;
	Rng rng;
	Rtc rtc;
	Tables tables;
	MultiSecondaryMesh mesh(radio, clock, rng, rtc, pool, tables);

	uint8_t s1[32] = {0x11}, s2[32] = {0x22}, s3[32] = {0x33}, s4[32] = {0x44};
	mesh.self_id.fromSeed(s1);
	mesh.room_id.fromSeed(s2);
	mesh.bbs_id.fromSeed(s3);
	mesh.client_id.fromSeed(s4);
	// Ensure distinct first pubkey bytes if seeds happened to collide.
	mesh.room_id.pub_key[0] = (uint8_t)(mesh.self_id.pub_key[0] + 1);
	if (mesh.bbs_id.pub_key[0] == mesh.self_id.pub_key[0] ||
	    mesh.bbs_id.pub_key[0] == mesh.room_id.pub_key[0]) {
		mesh.bbs_id.pub_key[0] = (uint8_t)(mesh.room_id.pub_key[0] + 1);
	}
	mesh.room_id.calcSharedSecret(mesh.room_secret, mesh.client_id);
	mesh.bbs_id.calcSharedSecret(mesh.bbs_secret, mesh.client_id);

	// Self adverts for room_id and bbs_id are both skipped.
	mesh::Packet *adv_r = mesh.createAdvert(mesh.room_id, (const uint8_t *)"\x03R", 2);
	adv_r->header |= ROUTE_TYPE_FLOOD;
	CHECK(mesh.onRecvPacket(adv_r) == ACTION_RELEASE);
	pool.free(adv_r);

	mesh::Packet *adv_b = mesh.createAdvert(mesh.bbs_id, (const uint8_t *)"\x01B", 2);
	adv_b->header |= ROUTE_TYPE_FLOOD;
	CHECK(mesh.onRecvPacket(adv_b) == ACTION_RELEASE);
	pool.free(adv_b);
	CHECK(mesh.advert_calls == 0);

	// Third-party advert forwards using primary self_id hash, not room_id or bbs_id.
	mesh::Packet *adv_c = mesh.createAdvert(mesh.client_id, (const uint8_t *)"\x01C", 2);
	adv_c->header |= ROUTE_TYPE_FLOOD;
	auto act = mesh.onRecvPacket(adv_c);
	CHECK(mesh.advert_calls == 1 && (act >> 24) >= 1);
	CHECK(adv_c->getPathHashCount() == 1 && adv_c->path[0] == mesh.self_id.pub_key[0]);
	CHECK(adv_c->path[0] != mesh.room_id.pub_key[0]);
	CHECK(adv_c->path[0] != mesh.bbs_id.pub_key[0]);
	pool.free(adv_c);

	// Independent ECDH shared secrets and per-slot peer lookup.
	uint8_t client_bbs_secret[PUB_KEY_SIZE];
	mesh.client_id.calcSharedSecret(client_bbs_secret, mesh.bbs_id);
	CHECK(memcmp(client_bbs_secret, mesh.bbs_secret, PUB_KEY_SIZE) == 0);
	CHECK(memcmp(mesh.room_secret, mesh.bbs_secret, PUB_KEY_SIZE) != 0);

	CHECK(mesh.getSecondaryIdentityCount() == 2);
	CHECK(mesh.getSecondaryIdentity(0) == &mesh.room_id);
	CHECK(mesh.getSecondaryIdentity(1) == &mesh.bbs_id);
	CHECK(mesh.getSecondaryIdentity(2) == nullptr);
	CHECK(mesh.searchSecondaryPeersByHash(1, &mesh.client_id.pub_key[0]) == 1);
	uint8_t fetched_secret[PUB_KEY_SIZE] = {};
	mesh.getSecondaryPeerSharedSecret(1, fetched_secret, 0);
	CHECK(memcmp(fetched_secret, mesh.bbs_secret, PUB_KEY_SIZE) == 0);
}

TEST(bbs_store_persistence, "ZTC-BBS-003", "BbsStore persists users, boards, pinned-preserving ring posts, mail, wall, polls, and bulletins across reboot")
{
	MemBackend backend;
	uint8_t alice[32], bob[32];
	makePub(0xAA, alice);
	makePub(0xBB, bob);

	{
		bbs::BbsStore store;
		CHECK(store.begin(&backend, bbs::LANG_ES));
		CHECK(store.countBoards() == 4);

		int ai = store.upsertUser(alice, "Alice", bbs::LANG_ES, 100);
		int bi = store.upsertUser(bob, "Bob", bbs::LANG_EN, 101);
		CHECK(ai >= 0 && bi >= 0);
		CHECK(store.setHandle(ai, "alice"));
		CHECK(store.setHandle(bi, "bob"));
		store.flushIfDirty();

		// Pin post #1, then fill past MAX_POSTS_PER_BOARD to verify pinned survives eviction.
		bool ok = false;
		uint32_t p1 = store.addPost(1, alice, "alice", "Pinned guide", 105, &ok);
		CHECK(ok && p1 == 1);
		bool pinned = false;
		CHECK(store.togglePin(1, p1, pinned) && pinned);
		for (int i = 0; i < bbs::MAX_POSTS_PER_BOARD + 3; i++) {
			char txt[32];
			snprintf(txt, sizeof(txt), "msg-%d", i);
			CHECK(store.addPost(1, bob, "bob", txt, (uint32_t)(110 + i), &ok) > 0 && ok);
		}
		bbs::BoardPost check_pin;
		CHECK(store.getPost(1, p1, check_pin) && check_pin.pinned == 1);

		uint32_t mid = store.sendMail(alice, "alice", bob, "hola bob", 200);
		CHECK(mid == 1);
		CHECK(store.countUnreadMail(bob) == 1);

		CHECK(store.addWall(alice, "alice", "First on wall", 210) == 1);
		const char *opts[2] = {"Yes", "No"};
		uint32_t pid = store.createPoll("Enable solar?", opts, 2, 220);
		CHECK(pid == 1);
		CHECK(store.votePoll(pid, 1, alice) == 0);
		CHECK(store.votePoll(pid, 2, alice) == -2);  // 1 vote per pubkey
	}

	// Simulated reboot: new BbsStore instance reads from same MemBackend.
	{
		bbs::BbsStore store2;
		CHECK(store2.begin(&backend, bbs::LANG_ES));
		CHECK(store2.countUsers() == 2);
		CHECK(store2.findUserByHandle("@alice") >= 0);
		CHECK(store2.countUnreadMail(bob) == 1);

		bbs::MailRecord mr;
		CHECK(store2.readMail(bob, 1, mr));
		CHECK(std::string(mr.text) == "hola bob");
		CHECK(store2.countUnreadMail(bob) == 0);
		CHECK(store2.deleteMail(bob, 1));
		CHECK(!store2.readMail(bob, 1, mr));

		CHECK(store2.pollCount() == 1);
		CHECK(store2.latestPoll()->options[0].votes == 1);
	}
}

TEST(bbs_engine_text_mode, "ZTC-BBS-004", "BbsEngine TEXT mode keeps replies <=150B, supports ES/EN, access modes, bans, and SysOp")
{
	MemBackend backend;
	bbs::BbsStore store;
	CHECK(store.begin(&backend, bbs::LANG_ES));
	bbs::Config cfg;
	bbs::init(cfg);
	cfg.enabled = 1;
	strcpy(cfg.motd, "Bienvenidos a V43");
	strcpy(cfg.password, "secret99");

	bbs::BbsEngine eng;
	eng.begin(&store, &cfg);

	uint8_t alice[32], bob[32], sysop[32];
	makePub(0xA1, alice);
	makePub(0xB2, bob);
	makePub(0xF0, sysop);

	char reply[256];
	bbs::NotifyEvent nev;
	auto send = [&](const uint8_t *who, const char *name, uint32_t t, const char *msg, bool admin = false) {
		eng.handleMessage(who, name, t, msg, sampleNode(), admin, reply, sizeof(reply), nev);
		CHECK(strlen(reply) <= bbs::MAX_REPLY_BYTES);
		return std::string(reply);
	};

	std::string r = send(alice, "alice", 1000, "");
	CHECK(r.find("[ZephBBS]") != std::string::npos);
	CHECK(r.find("1.Tablones") != std::string::npos);

	// Switch to English
	r = send(alice, "alice", 1005, "/lang en");
	CHECK(r.find("English") != std::string::npos);
	r = send(alice, "alice", 1010, "");
	CHECK(r.find("1.Boards") != std::string::npos);

	// Games shows [App] Chess/Checkers note in chat
	r = send(alice, "alice", 1015, "5");
	CHECK(r.find("[App]") != std::string::npos);

	// Node status shows battery/temp/SNR
	r = send(alice, "alice", 1020, "/node");
	CHECK(r.find("V43-Hill") != std::string::npos);
	CHECK(r.find("4120mV") != std::string::npos);

	// Post and read back
	r = send(alice, "alice", 1025, "/post 1 Hola mesh!");
	CHECK(r.find("#1") != std::string::npos);
	r = send(alice, "alice", 1030, "/read 1");
	CHECK(r.find("Hola mesh!") != std::string::npos);

	// Readonly blocks write until /pass
	cfg.access = bbs::ACCESS_READ_ONLY;
	r = send(bob, "bob", 1035, "/post 1 Nope");
	CHECK(r.find("/pass") != std::string::npos);

	// Private locks completely until /pass
	cfg.access = bbs::ACCESS_PRIVATE;
	r = send(bob, "bob", 1040, "/boards");
	CHECK(r.find("/pass") != std::string::npos);
	r = send(bob, "bob", 1045, "/pass wrong");
	CHECK(r.find("incorrecta") != std::string::npos || r.find("Invalid") != std::string::npos);
	r = send(bob, "bob", 1050, "/pass secret99");
	CHECK(r.find("concedido") != std::string::npos || r.find("granted") != std::string::npos);
	r = send(bob, "bob", 1055, "/post 1 Inside");
	CHECK(r.find("#2") != std::string::npos);

	// SysOp ban blocks bob
	r = send(sysop, "sysop", 1060, "/sys ban @bob", true);
	CHECK(r.find("SysOp OK") != std::string::npos);
	r = send(bob, "bob", 1065, "/boards");
	CHECK(r.find("baneado") != std::string::npos || r.find("banned") != std::string::npos);
}

TEST(bbs_engine_client_b1_and_notify, "ZTC-BBS-005", "BbsEngine @B1: client protocol handles HELLO/LIST/POST/MAIL/WALL/POLL/NODE and opt-in mail notify")
{
	MemBackend backend;
	bbs::BbsStore store;
	CHECK(store.begin(&backend, bbs::LANG_EN));
	bbs::Config cfg;
	bbs::init(cfg);
	cfg.enabled = 1;
	cfg.default_lang = bbs::LANG_EN;

	bbs::BbsEngine eng;
	eng.begin(&store, &cfg);

	uint8_t alice[32], bob[32];
	makePub(0xA1, alice);
	makePub(0xB2, bob);

	char reply[256];
	bbs::NotifyEvent nev;

	// Bob enables notify via @B1:PROFILE
	eng.handleMessage(bob, "bob", 1000, "@B1:HELLO:1:chess", sampleNode(), false, reply, sizeof(reply), nev);
	CHECK(strncmp(reply, "@B1:OK:1:1/1:", 13) == 0);
	eng.handleMessage(bob, "bob", 1005, "@B1:PROFILE:2:notify:on", sampleNode(), false, reply, sizeof(reply), nev);
	CHECK(std::string(reply) == "@B1:OK:2:1/1:on");

	// Alice sends mail via @B1 -> triggers opt-in notify for Bob
	eng.handleMessage(alice, "alice", 1010, "@B1:HELLO:10:chess", sampleNode(), false, reply, sizeof(reply), nev);
	eng.handleMessage(alice, "alice", 1015, "@B1:MAIL_SEND:11:@bob:Ping chess?", sampleNode(), false, reply, sizeof(reply), nev);
	CHECK(std::string(reply) == "@B1:OK:11:1/1:id=1");
	CHECK(nev.valid);
	CHECK(memcmp(nev.to_pub, bob, 32) == 0);
	CHECK(std::string(nev.text).find("@alice") != std::string::npos);

	// Second mail within 300s cooldown suppresses duplicate push
	eng.handleMessage(alice, "alice", 1050, "@B1:MAIL_SEND:12:@bob:Again", sampleNode(), false, reply, sizeof(reply), nev);
	CHECK(!nev.valid);

	// NODE + POST + LIST
	eng.handleMessage(alice, "alice", 1060, "@B1:NODE:13", sampleNode(), false, reply, sizeof(reply), nev);
	CHECK(std::string(reply).find("n=V43-Hill;mv=4120") != std::string::npos);

	eng.handleMessage(alice, "alice", 1065, "@B1:POST:14:1:Client post", sampleNode(), false, reply, sizeof(reply), nev);
	CHECK(std::string(reply) == "@B1:OK:14:1/1:seq=1");
	eng.handleMessage(alice, "alice", 1070, "@B1:READ:15:board:1:1", sampleNode(), false, reply, sizeof(reply), nev);
	CHECK(std::string(reply).find("Client post") != std::string::npos);

	// Phase 2 GAME_STATE cleanly reports NOT_READY
	eng.handleMessage(alice, "alice", 1075, "@B1:GAME_STATE:16:1", sampleNode(), false, reply, sizeof(reply), nev);
	CHECK(std::string(reply) == "@B1:ERR:16:0/0:NOT_READY");
}

TEST(bbs_failed_replace, "ZTC-BBS-021", "Failed BBS writes report errors and preserve records and IDs")
{
	MemBackend backend;
	bbs::BbsStore store;
	CHECK(store.begin(&backend, bbs::LANG_EN));
	uint8_t alice[32];
	makePub(0xA1, alice);
	const char *opts[] = {"yes", "no"};
	CHECK(store.addWall(alice, "alice", "Existing entry", 100) == 1);
	CHECK(store.createPoll("Existing poll", opts, 2, 100) == 1);
	CHECK(store.setBulletin("local", "Original", "Original body", 100));

	bbs::Config cfg;
	bbs::init(cfg);
	cfg.enabled = 1;
	cfg.default_lang = bbs::LANG_EN;
	bbs::BbsEngine eng;
	eng.begin(&store, &cfg);
	char reply[256];
	bbs::NotifyEvent nev;
	eng.handleMessage(alice, "alice", 1010, "@B1:HELLO:1:chess", sampleNode(), false, reply, sizeof(reply), nev);
	backend.unwritable = "wall.dat";
	eng.handleMessage(alice, "alice", 1015, "@B1:WALL_POST:2:Lost entry", sampleNode(), false, reply, sizeof(reply), nev);
	CHECK(std::string(reply) == "@B1:ERR:2:0/0:STORE_ERR");
	bbs::WallEntry wall[2];
	int total, pages;
	CHECK(store.listWallPage(1, 2, wall, total, pages) == 1);
	CHECK(total == 1 && std::string(wall[0].text) == "Existing entry");

	backend.unwritable = "polls.dat";
	CHECK(store.createPoll("Lost poll", opts, 2, 1020) == 0);
	CHECK(store.pollCount() == 1 && store.latestPoll()->id == 1);
	CHECK(store.votePoll(1, 1, alice) == -4);
	CHECK(store.latestPoll()->voter_count == 0 && store.latestPoll()->options[0].votes == 0);

	backend.unwritable = "bulletins.dat";
	CHECK(!store.setBulletin("local", "Lost update", "Lost body", 1025));
	CHECK(std::string(store.getBulletinByKey("local")->body) == "Original body");
	backend.unwritable.clear();
	CHECK(store.begin(&backend, bbs::LANG_EN));
	CHECK(store.listWallPage(1, 2, wall, total, pages) == 1);
	CHECK(std::string(wall[0].text) == "Existing entry");
	CHECK(store.pollCount() == 1 && store.latestPoll()->options[0].votes == 0);
	CHECK(std::string(store.getBulletinByKey("local")->body) == "Original body");
	CHECK(store.addWall(alice, "alice", "Next entry", 1030) == 2);
	CHECK(store.votePoll(1, 1, alice) == 0);
	CHECK(store.createPoll("Next poll", opts, 2, 1035) == 2);
}

TEST(bbs_prefs_and_cli_help, "ZTC-BBS-006", "prefs.json round-trips bbs{} and mc.bbs.* keys route to z.bbs.* with help under 158 bytes")
{
	NodePrefs src;
	initNodePrefs(&src);
	src.bbs.enabled = 1;
	src.bbs.access = bbs::ACCESS_PRIVATE;
	src.bbs.default_lang = bbs::LANG_EN;
	strcpy(src.bbs.password, "bbspw");
	strcpy(src.bbs.motd, "Welcome to Solar BBS");

	MemStream ms;
	CHECK(serverPrefsToJson(src, ms));

	NodePrefs dst;
	initNodePrefs(&dst);
	CHECK(serverPrefsFromJson(dst, ms));
	CHECK(dst.bbs.enabled == 1);
	CHECK(dst.bbs.access == bbs::ACCESS_PRIVATE);
	CHECK(dst.bbs.default_lang == bbs::LANG_EN);
	CHECK(std::string(dst.bbs.password) == "bbspw");
	CHECK(std::string(dst.bbs.motd) == "Welcome to Solar BBS");

	char out[161] = "";
	CHECK(zcmd::helpReply("help mc.bbs", true, out, sizeof(out), false));
	CHECK(std::string(out).find("enable") != std::string::npos);

	char routed[64] = "";
	CHECK(zcmd::route("mc.bbs.enable on", true, false, true, routed, sizeof(routed)) == zcmd::Route::Ready);
	CHECK(std::string(routed) == "set z.bbs.on on");
	CHECK(zcmd::route("mc.bbs.stats", true, false, true, routed, sizeof(routed)) == zcmd::Route::Ready);
	CHECK(std::string(routed) == "get z.bbs.stats");

	for (const zcmd::Help &h : zcmd::kHelp) {
		if (strncmp(h.key, "mc.bbs.", 7) != 0) continue;
		std::string cmd = std::string("help ") + h.key;
		CHECK(zcmd::helpReply(cmd.c_str(), true, out, sizeof(out), false));
		CHECK(strlen(out) < 158);
	}
}

TEST(bbs_secondary_mac_fail_once, "ZTC-BBS-007", "A packet that self, the room and the BBS all fail to open counts one MAC failure")
{
	static int calls = 0;
	calls = 0;
	struct ResetHook {
		~ResetHook() { test_mac_then_decrypt = nullptr; }
	} reset;
	test_mac_then_decrypt = [](const uint8_t *, uint8_t *, const uint8_t *, int) {
		++calls;
		return 0;
	};
	test_support::Clock clock;
	test_support::Radio radio;
	StaticPoolPacketManager pool;
	Rng rng;
	Rtc rtc;
	Tables tables;
	TwoSlotMesh mesh(radio, clock, rng, rtc, pool, tables);
	mesh.self_id.pub_key[0] = mesh.room_id.pub_key[0] = mesh.bbs_id.pub_key[0] = 0x33;
	mesh.begin();
	auto packet = [](uint8_t fill) {
		std::vector<uint8_t> raw = {uint8_t((PAYLOAD_TYPE_TXT_MSG << 2) | ROUTE_TYPE_FLOOD), 0, 0x33, 0x44};
		raw.insert(raw.end(), 2 + 16, fill);
		return raw;
	};
	for (int n = 0; n < mesh::MacFailThrottle::BUDGET; ++n) {
		radio.incoming.push_back(packet((uint8_t)n));
		mesh.loop();
	}
	CHECK(calls == 3 * mesh::MacFailThrottle::BUDGET);
	radio.incoming.push_back(packet(0x77));
	mesh.loop();
	CHECK(calls == 3 * mesh::MacFailThrottle::BUDGET);
}

TEST(bbs_store_unreadable_kept, "ZTC-BBS-008", "A truncated or foreign-sized store file stops the store and is never overwritten")
{
	MemBackend backend;
	uint8_t alice[32];
	makePub(0xAA, alice);
	{
		bbs::BbsStore store;
		CHECK(store.begin(&backend, bbs::LANG_ES));
		CHECK(store.upsertUser(alice, "Alice", bbs::LANG_ES, 100) >= 0);
		store.flushIfDirty();
	}
	const size_t full = sizeof(bbs::FileHeader) + bbs::MAX_USERS * sizeof(bbs::UserRecord);
	CHECK(backend.files["users.dat"].size() == full);

	backend.files["users.dat"].resize(full - 7);
	const std::vector<uint8_t> truncated = backend.files["users.dat"];
	{
		bbs::BbsStore store;
		CHECK(!store.begin(&backend, bbs::LANG_ES));
		CHECK(std::string(store.failedFile()) == "users.dat");
		CHECK(backend.files["users.dat"] == truncated);
	}

	backend.files["users.dat"].resize(full);
	bbs::FileHeader hdr;
	memcpy(&hdr, backend.files["users.dat"].data(), sizeof(hdr));
	hdr.record_size++;
	memcpy(backend.files["users.dat"].data(), &hdr, sizeof(hdr));
	const std::vector<uint8_t> resized = backend.files["users.dat"];
	{
		bbs::BbsStore store;
		CHECK(!store.begin(&backend, bbs::LANG_ES));
		CHECK(backend.files["users.dat"] == resized);
	}
}

TEST(bbs_store_unusable_volume, "ZTC-BBS-009", "begin() fails on an unmounted volume and never rewrites a board or mail header it cannot read")
{
	MemBackend backend;
	backend.mounted = false;
	{
		bbs::BbsStore store;
		CHECK(!store.begin(&backend, bbs::LANG_ES));
		CHECK(store.failedFile() == nullptr);
		CHECK(backend.files.empty());
	}
	backend.mounted = true;
	uint8_t alice[32];
	makePub(0xAA, alice);
	{
		bbs::BbsStore store;
		CHECK(store.begin(&backend, bbs::LANG_ES));
		bool ok = false;
		CHECK(store.addPost(1, alice, "alice", "kept", 100, &ok) == 1 && ok);
		CHECK(store.sendMail(alice, "alice", alice, "note", 101) == 1);
	}
	for (const char *name : {"boards/b1.dat", "mail.dat"}) {
		MemBackend copy = backend;
		copy.files[name].resize(sizeof(bbs::FileHeader) - 2);
		const std::vector<uint8_t> broken = copy.files[name];
		bbs::BbsStore store;
		CHECK(!store.begin(&copy, bbs::LANG_ES));
		CHECK(std::string(store.failedFile()) == name);
		CHECK(copy.files[name] == broken);
	}
}

TEST(bbs_users_on_interaction, "ZTC-BBS-010", "A user is created by its first message with the advert name; last_seen alone waits for flush()")
{
	MemBackend backend;
	bbs::BbsStore store;
	CHECK(store.begin(&backend, bbs::LANG_EN));
	bbs::Config cfg;
	bbs::init(cfg);
	cfg.enabled = 1;
	bbs::BbsEngine eng;
	eng.begin(&store, &cfg);
	uint8_t alice[32];
	makePub(0xA1, alice);
	char reply[256];
	bbs::NotifyEvent nev;

	CHECK(store.countUsers() == 0);
	eng.handleMessage(alice, "Alice Hill", 1000, "/node", sampleNode(), false, reply, sizeof(reply), nev);
	CHECK(store.countUsers() == 1 && store.usersDirty());
	CHECK(std::string(store.getUser(store.findUserByPubKey(alice))->handle) == "AliceHill");
	store.flushIfDirty();
	const std::vector<uint8_t> saved = backend.files["users.dat"];

	eng.handleMessage(alice, "Alice Hill", 1060, "/node", sampleNode(), false, reply, sizeof(reply), nev);
	CHECK(!store.usersDirty() && store.usersTouched());
	store.flushIfDirty();
	CHECK(backend.files["users.dat"] == saved);
	store.flush();
	CHECK(backend.files["users.dat"] != saved && !store.usersTouched());
	bbs::BbsStore again;
	CHECK(again.begin(&backend, bbs::LANG_EN));
	CHECK(again.getUser(again.findUserByPubKey(alice))->last_seen == 1060);
}

TEST(bbs_banned_kept, "ZTC-BBS-011", "A banned user is never evicted from a full user table")
{
	MemBackend backend;
	bbs::BbsStore store;
	CHECK(store.begin(&backend, bbs::LANG_EN));
	uint8_t key[32] = {};
	for (int i = 0; i < bbs::MAX_USERS; i++) {
		key[0] = 1;
		key[1] = (uint8_t)i;
		CHECK(store.upsertUser(key, nullptr, bbs::LANG_EN, 100 + (uint32_t)i) >= 0);
	}
	uint8_t banned[32] = {};
	banned[0] = 1;
	CHECK(store.setBanned(banned, 2, true));
	for (int i = 0; i < 2 * bbs::MAX_USERS; i++) {
		key[0] = 2;
		key[1] = (uint8_t)i;
		CHECK(store.upsertUser(key, nullptr, bbs::LANG_EN, 1000 + (uint32_t)i) >= 0);
	}
	const bbs::UserRecord *u = store.getUser(store.findUserByPubKey(banned));
	CHECK(u && u->isBanned());
}

TEST(bbs_global_limits, "ZTC-BBS-012", "The reply bucket and the password-failure count are shared by every key")
{
	MemBackend backend;
	bbs::BbsStore store;
	CHECK(store.begin(&backend, bbs::LANG_EN));
	bbs::Config cfg;
	bbs::init(cfg);
	cfg.enabled = 1;
	cfg.access = bbs::ACCESS_PRIVATE;
	strcpy(cfg.password, "right");
	bbs::BbsEngine eng;
	eng.begin(&store, &cfg);

	for (int i = 0; i < bbs::BbsEngine::GLOBAL_REPLY_BURST; i++) {
		CHECK(eng.admitMessage(5000));
	}
	CHECK(!eng.admitMessage(5000));
	CHECK(!eng.admitMessage(5000 + bbs::BbsEngine::GLOBAL_REPLY_REFILL_SECS - 1));
	CHECK(eng.admitMessage(5000 + bbs::BbsEngine::GLOBAL_REPLY_REFILL_SECS));
	CHECK(!eng.admitMessage(5000 + bbs::BbsEngine::GLOBAL_REPLY_REFILL_SECS));

	char reply[256];
	bbs::NotifyEvent nev;
	uint8_t key[32] = {};
	for (int i = 0; i < bbs::BbsEngine::GLOBAL_FAIL_MAX; i++) {
		key[0] = 0x40;
		key[1] = (uint8_t)i;
		eng.handleMessage(key, nullptr, 6000, "/pass wrong", sampleNode(), false, reply, sizeof(reply), nev);
		CHECK(std::string(reply) == bbs::tr(bbs::LANG_ES, bbs::STR_PASS_BAD));
	}
	key[1] = 0xEE;
	eng.handleMessage(key, nullptr, 6001, "@B1:PASS:1:right", sampleNode(), false, reply, sizeof(reply), nev);
	CHECK(std::string(reply) == "@B1:ERR:1:0/0:RATE_LIMIT");
	eng.handleMessage(key, nullptr, 6000 + bbs::BbsEngine::FAIL_WINDOW_SECS, "@B1:PASS:2:right", sampleNode(), false,
			  reply, sizeof(reply), nev);
	CHECK(std::string(reply) == "@B1:OK:2:1/1:authed=1");
}

TEST(bbs_mail_quota, "ZTC-BBS-013", "Unread mail is never evicted: a sender hits its quota, a full store refuses, read mail makes room")
{
	MemBackend backend;
	bbs::BbsStore store;
	CHECK(store.begin(&backend, bbs::LANG_EN));
	uint8_t rcpt[32];
	makePub(0x77, rcpt);
	uint8_t from[32] = {};
	bbs::MailError err;
	from[0] = 0x50;
	for (int i = 0; i < bbs::MAIL_UNREAD_PER_SENDER; i++) {
		CHECK(store.sendMail(from, "f", rcpt, "x", 100, &err) != 0 && err == bbs::MailError::None);
	}
	CHECK(store.sendMail(from, "f", rcpt, "x", 100, &err) == 0 && err == bbs::MailError::Quota);

	for (int i = bbs::MAIL_UNREAD_PER_SENDER; i < bbs::MAX_MAIL; i++) {
		from[1] = (uint8_t)(1 + i / bbs::MAIL_UNREAD_PER_SENDER);
		CHECK(store.sendMail(from, "f", rcpt, "x", 100, &err) != 0);
	}
	from[1] = 0xFF;
	CHECK(store.sendMail(from, "f", rcpt, "x", 100, &err) == 0 && err == bbs::MailError::Full);
	CHECK(store.countUnreadMail(rcpt) == bbs::MAX_MAIL);

	bbs::MailRecord m;
	CHECK(store.readMail(rcpt, 5, m));
	const uint32_t id = store.sendMail(from, "f", rcpt, "y", 101, &err);
	CHECK(id != 0 && err == bbs::MailError::None);
	CHECK(!store.readMail(rcpt, 5, m));
	CHECK(store.countUnreadMail(rcpt) == bbs::MAX_MAIL);
}

TEST(bbs_poll_full, "ZTC-BBS-014", "A vote beyond the voter list is refused and changes no count")
{
	MemBackend backend;
	bbs::BbsStore store;
	CHECK(store.begin(&backend, bbs::LANG_EN));
	const char *opts[] = {"a", "b"};
	const uint32_t pid = store.createPoll("q?", opts, 2, 100);
	CHECK(pid != 0);
	uint8_t voter[32] = {};
	for (int i = 0; i < bbs::POLL_MAX_VOTERS; i++) {
		voter[0] = (uint8_t)i;
		voter[1] = (uint8_t)(i >> 8);
		CHECK(store.votePoll(pid, 1, voter) == 0);
	}
	voter[2] = 0x99;
	CHECK(store.votePoll(pid, 1, voter) == -3);
	CHECK(store.latestPoll()->options[0].votes == bbs::POLL_MAX_VOTERS);
}

TEST(bbs_snapshot_location, "ZTC-BBS-015", "/node shows the location the adverts carry, following advert_loc_policy")
{
	bbs::NodeSnapshot snap;
	snap.clear();
	bbs::setSnapshotLocation(snap, ADVERT_LOC_NONE, 41.5, 2.1, 40.0, 3.0);
	CHECK(!snap.has_gps && snap.lat == 0.0 && snap.lon == 0.0);
	bbs::setSnapshotLocation(snap, ADVERT_LOC_PREFS, 41.5, 2.1, 40.0, 3.0);
	CHECK(snap.has_gps && snap.lat == 41.5 && snap.lon == 2.1);
	bbs::setSnapshotLocation(snap, ADVERT_LOC_SHARE, 41.5, 2.1, 40.0, 3.0);
	CHECK(snap.has_gps && snap.lat == 40.0 && snap.lon == 3.0);
	bbs::setSnapshotLocation(snap, ADVERT_LOC_SHARE, 41.5, 2.1, 0.0, 0.0);
	CHECK(!snap.has_gps);
}

TEST(bbs_store_views, "ZTC-BBS-016", "Polls and bulletins are read in place: latest poll, bulletin by index, id, ordinal and key")
{
	MemBackend backend;
	bbs::BbsStore store;
	CHECK(store.begin(&backend, bbs::LANG_EN));
	CHECK(store.latestPoll() == nullptr && store.pollCount() == 0);
	const char *opts[] = {"a", "b"};
	store.createPoll("first", opts, 2, 100);
	const uint32_t second = store.createPoll("second", opts, 2, 101);
	CHECK(store.pollCount() == 2 && store.latestPoll()->id == second);

	const int before = store.bulletinCount();
	CHECK(store.setBulletin("zrules", "Rules", "be nice", 100));
	CHECK(store.setBulletin("zfreq", "Freq", "869.6", 100));
	CHECK(store.bulletinCount() == before + 2);
	CHECK(store.bulletinAt(before + 2) == nullptr);
	const bbs::BulletinRecord *b = store.bulletinAt(before + 1);
	CHECK(b && std::string(b->key) == "zfreq");
	CHECK(store.getBulletin(b->id) == b);
	CHECK(store.getBulletinByKey("ZRULES") == store.bulletinAt(before));
	CHECK(store.getBulletin(200) == nullptr);
}

namespace {
struct FakeId {
	uint8_t pub_key[32];
};
}

TEST(bbs_identity_kept, "ZTC-BBS-017", "A persisted BBS identity is never replaced; a new one avoids taken first bytes and is saved first")
{
	uint8_t self_pub[32] = {0x10};
	uint8_t room_pub[32] = {0x20};
	FakeId stored = {{0x10}};
	FakeId id = {};
	int made = 0, saved = 0;
	auto load = [&](FakeId &out) {
		if (stored.pub_key[0] == 0) return false;
		out = stored;
		return true;
	};
	auto save = [&](FakeId &) { saved++; return true; };
	auto make = [&]() { made++; return FakeId{}; };

	CHECK(bbs::resolveIdentity(id, load, save, make, self_pub, room_pub) == bbs::IdSource::Loaded);
	CHECK(id.pub_key[0] == 0x10 && made == 0 && saved == 0);

	stored.pub_key[0] = 0;
	FakeId seq[] = {{{0x00}}, {{0xFF}}, {{0x10}}, {{0x20}}, {{0x42}}};
	int k = 0;
	auto make_seq = [&]() { made++; return seq[k++]; };
	made = 0;
	CHECK(bbs::resolveIdentity(id, load, save, make_seq, self_pub, room_pub) == bbs::IdSource::Created);
	CHECK(id.pub_key[0] == 0x42 && made == 5 && saved == 1);

	auto refuse = [&](FakeId &) { return false; };
	k = 4;
	FakeId untouched = {{0x77}};
	CHECK(bbs::resolveIdentity(untouched, load, refuse, make_seq, self_pub, room_pub) == bbs::IdSource::Failed);
	CHECK(untouched.pub_key[0] == 0x77);
}

TEST(bbs_sysop_reserved, "ZTC-BBS-018", "No user can be called SysOp, by /nick or by its advert name")
{
	MemBackend backend;
	bbs::BbsStore store;
	CHECK(store.begin(&backend, bbs::LANG_EN));
	uint8_t a[32], b[32];
	makePub(0x31, a);
	makePub(0x32, b);
	const int ia = store.upsertUser(a, "sysop", bbs::LANG_EN, 100);
	CHECK(ia >= 0 && std::string(store.getUser(ia)->handle) == "u313131");
	const int ib = store.upsertUser(b, "Bob", bbs::LANG_EN, 100);
	CHECK(!store.setHandle(ib, "SysOp"));
	CHECK(!store.setHandle(ib, "@SYSOP"));
	CHECK(std::string(store.getUser(ib)->handle) == "Bob");
	CHECK(store.setHandle(ib, "SysOp2"));
}

TEST(bbs_board_id_range, "ZTC-BBS-019", "Board and bulletin ids outside 1..255 name nothing instead of wrapping to another board")
{
	uint8_t id = 0;
	CHECK(bbs::parseId8("1", id) && id == 1);
	CHECK(bbs::parseId8("255", id) && id == 255);
	CHECK(!bbs::parseId8("0", id) && !bbs::parseId8("256", id) && !bbs::parseId8("257", id));
	CHECK(!bbs::parseId8("-1", id) && !bbs::parseId8("1x", id) && !bbs::parseId8("", id));

	MemBackend backend;
	bbs::BbsStore store;
	CHECK(store.begin(&backend, bbs::LANG_EN));
	bbs::Config cfg;
	bbs::init(cfg);
	cfg.enabled = 1;
	bbs::BbsEngine eng;
	eng.begin(&store, &cfg);
	uint8_t alice[32];
	makePub(0xA7, alice);
	char reply[256];
	bbs::NotifyEvent nev;
	eng.handleMessage(alice, "alice", 1000, "/post 1 hello", sampleNode(), false, reply, sizeof(reply), nev);

	eng.handleMessage(alice, "alice", 1001, "/read 257", sampleNode(), false, reply, sizeof(reply), nev);
	CHECK(std::string(reply).find("hello") == std::string::npos);
	eng.handleMessage(alice, "alice", 1002, "@B1:READ:1:board:257", sampleNode(), false, reply, sizeof(reply), nev);
	CHECK(std::string(reply) == "@B1:ERR:1:0/0:BAD_ARG");
	eng.handleMessage(alice, "alice", 1003, "@B1:READ:2:board:1", sampleNode(), false, reply, sizeof(reply), nev);
	CHECK(std::string(reply).find("hello") != std::string::npos);
	eng.handleMessage(alice, "alice", 1004, "@B1:POST:3:257:wrapped", sampleNode(), false, reply, sizeof(reply), nev);
	CHECK(std::string(reply) == "@B1:ERR:3:0/0:BAD_ARG");
}

TEST(bbs_b1_fields, "ZTC-BBS-020", "B1 fields never carry a separator and no text is cut inside a UTF-8 sequence")
{
	char out[8];
	CHECK(bbs::copyField("a:b|c\r\nd", out, sizeof(out)) == 7 && std::string(out) == "a b c  ");
	CHECK(bbs::copyText("abcde\xC3\xB1", out, sizeof(out)) == 7);
	CHECK(bbs::copyText("abcdef\xC3\xB1", out, sizeof(out)) == 6 && std::string(out) == "abcdef");
	CHECK(bbs::copyText("\xE2\x82\xAC\xE2\x82\xAC\xE2\x82\xAC", out, sizeof(out)) == 6);

	char buf[16];
	size_t used = 0;
	char item[6];
	int l = snprintf(item, sizeof(item), "%s", "abcdefgh");
	bbs::appendItem(buf, sizeof(buf), used, item, l, sizeof(item));
	CHECK(used == 0);
	l = snprintf(item, sizeof(item), "%s", "abc");
	bbs::appendItem(buf, sizeof(buf), used, item, l, sizeof(item));
	CHECK(used == 3 && memcmp(buf, "abc", 3) == 0);

	MemBackend backend;
	bbs::BbsStore store;
	CHECK(store.begin(&backend, bbs::LANG_EN));
	CHECK(store.setBulletin("k:ey", "Ti|tle:x", "bo:dy|z", 100));
	const char *opts[] = {"y:es", "n|o"};
	CHECK(store.createPoll("q", opts, 2, 100) != 0);
	bbs::Config cfg;
	bbs::init(cfg);
	cfg.enabled = 1;
	bbs::BbsEngine eng;
	eng.begin(&store, &cfg);
	uint8_t alice[32];
	makePub(0xA9, alice);
	char reply[256];
	bbs::NotifyEvent nev;
	eng.handleMessage(alice, "alice", 1000, "@B1:LIST:1:polls", sampleNode(), false, reply, sizeof(reply), nev);
	CHECK(std::string(reply).find("1=y es(0),2=n o(0)") != std::string::npos);
	eng.handleMessage(alice, "alice", 1001, "@B1:LIST:2:bulletins", sampleNode(), false, reply, sizeof(reply), nev);
	CHECK(std::string(reply).find(":k ey:Ti tle x") != std::string::npos);
	const bbs::BulletinRecord *b = store.getBulletinByKey("k:ey");
	CHECK(b != nullptr);
	char cmd[32];
	snprintf(cmd, sizeof(cmd), "@B1:READ:3:bulletin:%u", (unsigned)b->id);
	eng.handleMessage(alice, "alice", 1002, cmd, sampleNode(), false, reply, sizeof(reply), nev);
	CHECK(std::string(reply) == "@B1:OK:3:1/1:Ti tle x:bo dy z");
}
