// The virtual room and the server roles' login and CLI paths, compiled from app/*.cpp over a fake mesh.
#include "test.h"
#include "dispatcher_fixture.h"
#include <Serial.h>
#include <helpers/ClientACL.h>
#include <helpers/FwdFilter.h>
#include <helpers/NodePrefs.h>
#include <helpers/RateLimiter.h>
#include <helpers/ReplyEchoGuard.h>
#include <helpers/RoutingPolicy.h>
#include <helpers/TxtDataHelpers.h>
#include <helpers/UTF8Helpers.h>
#include <helpers/VirtualRoom.h>
#include <helpers/ZCommand.h>
#include <helpers/cli_reply.h>
#include <mesh/Maintenance.h>
#include <mesh/Mesh.h>
#include <mesh/Utils.h>
#include <zephyr/logging/log.h>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

ConsoleSerial Serial;
size_t ConsoleSerial::write(const uint8_t *, size_t size) { return size; }

namespace mesh {
/* The host build has no SHA-256 or AES: any hash that depends on every byte will do. */
struct RoleUtils : Utils {
	static void sha256(uint8_t *hash, size_t hash_len, const uint8_t *a, int a_len, const uint8_t *b, int b_len)
	{
		uint32_t h = 2166136261u;
		for (int i = 0; i < a_len + b_len; i++) {
			h = (h ^ (i < a_len ? a[i] : b[i - a_len])) * 16777619u;
		}
		CHECK(hash_len == sizeof(h));
		memcpy(hash, &h, hash_len);
	}
	static void toHex(char *dest, const uint8_t *src, size_t len)
	{
		for (size_t i = 0; i < len; i++) {
			snprintf(dest + 2 * i, 3, "%02X", src[i]);
		}
	}
	static bool constantTimeEqual(const void *a, const void *b, size_t len) { return memcmp(a, b, len) == 0; }
};
}  // namespace mesh

namespace {

constexpr size_t CLI_REMOTE_REPLY_SIZE = cli_reply::REMOTE_REPLY_SIZE;
constexpr int MAX_UNSYNCED_POSTS = 32;
constexpr size_t MAX_POST_TEXT_LEN = 160 - 9;
constexpr uint32_t RTC_START = 1700000000;

struct Rng : mesh::RNG {
	uint8_t seq = 1;
	void random(uint8_t *dest, size_t len) override
	{
		for (size_t i = 0; i < len; i++) {
			dest[i] = seq++;
		}
	}
};

struct Rtc : mesh::RTCClock {
	uint32_t now = RTC_START;
	uint32_t getCurrentTime() override { return now; }
	void setCurrentTime(uint32_t t) override { now = t; }
};

struct Tables : mesh::MeshTables {
	bool wasSeen(const mesh::Packet *) override { return false; }
	void markSeen(const mesh::Packet *) override {}
	void clear(const mesh::Packet *) override {}
};

/* Keeps in RAM what the real one keeps in its file. */
struct FileAcl : ClientACL {
	std::vector<ClientInfo> stored;
	void save(FILESYSTEM *, bool (*filter)(ClientInfo *) = nullptr)
	{
		stored.clear();
		for (int i = 0; i < getNumClients(); i++) {
			ClientInfo *c = getClientByIdx(i);
			if (c->permissions != 0 && !c->shared_login && (!filter || filter(c))) {
				stored.push_back(*c);
			}
		}
	}
	void load(FILESYSTEM *, const mesh::LocalIdentity &)
	{
		static_cast<ClientACL &>(*this) = ClientACL();
		for (const ClientInfo &c : stored) {
			putClient(c.id, c.permissions);
		}
	}
	bool storedHas(const mesh::Identity &id) const
	{
		for (const ClientInfo &c : stored) {
			if (id.matches(c.id)) {
				return true;
			}
		}
		return false;
	}
};

struct Store {
	mesh::LocalIdentity room_id;
	FILESYSTEM *getFS() { return nullptr; }
	void noteAdminCommand() {}
	bool has_room_id = true;
	bool loadRoomIdentity(mesh::LocalIdentity &id) { id = room_id; return has_room_id; }
};

struct Cli {
	size_t replyCap(uint32_t) const { return CLI_REMOTE_REPLY_SIZE; }
	void setReplyHeaderUsed(uint8_t) {}
	void handleCommand(uint32_t, const char *, char *reply) { strcpy(reply, "common"); }
};

struct Filter {
	FwdFilter::Cmd command(const char *, char *, size_t, uint16_t, bool, bool) { return FwdFilter::CMD_NOT_OURS; }
};

struct BbsEngine {
	void revokeRoomAuth() {}
};

struct Sent {
	uint8_t type;
	mesh::Identity dest;
	std::string data;
};

/* Records the plaintext in place of encrypting it. */
struct RoleMesh : mesh::Mesh {
	std::vector<Sent> sent;
	NodePrefs _prefs = {};
	Store store;
	Store *_store = &store;
	Cli _cli;
	uint8_t reply_data[MAX_PACKET_PAYLOAD];
	uint32_t _replay_floor = 0;
	FileAcl acl;
	uint32_t dirty_contacts_expiry = 0;
	bool region_load_active = false;
	int matching_peer_indexes[MAX_CLIENTS] = {};
	ReplyEchoGuard _reply_echo;
	int default_scope = 0;

	RoleMesh(mesh::Radio &r, mesh::MillisecondClock &ms, mesh::RNG &rng, mesh::RTCClock &rtc,
		 mesh::PacketManager &mgr, mesh::MeshTables &t)
		: mesh::Mesh(r, ms, rng, rtc, mgr, t) {}

	mesh::Packet *createDatagram(uint8_t type, const mesh::Identity &dest, const uint8_t *, const uint8_t *data,
				     size_t len)
	{
		sent.push_back({type, dest, std::string((const char *)data, len)});
		mesh::Packet *pkt = obtainNewPacket();
		CHECK(pkt != nullptr);
		pkt->header = type << PH_TYPE_SHIFT;
		pkt->payload[0] = dest.pub_key[0];
		pkt->payload_len = 1;
		return pkt;
	}
	mesh::Packet *createDatagramFrom(const mesh::LocalIdentity &, uint8_t type, const mesh::Identity &dest,
					 const uint8_t *secret, const uint8_t *data, size_t len)
	{
		return createDatagram(type, dest, secret, data, len);
	}
	mesh::Packet *createPathReturn(const mesh::Identity &dest, const uint8_t *secret, const uint8_t *, uint8_t,
				       uint8_t type, const uint8_t *data, size_t len)
	{
		return createDatagram(type, dest, secret, data, len);
	}
	mesh::Packet *createPathReturnFrom(const mesh::LocalIdentity &, const mesh::Identity &dest,
					   const uint8_t *secret, const uint8_t *, uint8_t, uint8_t type,
					   const uint8_t *data, size_t len)
	{
		return createDatagram(type, dest, secret, data, len);
	}
	void handleRegionLoadLine(uint32_t, char *, char *) {}
	void sendFloodScoped(int, mesh::Packet *pkt, uint32_t delay, uint8_t hash_size) { sendFlood(pkt, delay, hash_size); }
	void sendFloodReply(mesh::Packet *pkt, uint32_t delay, uint8_t hash_size) { sendFlood(pkt, delay, hash_size); }
};

struct RoomPostInfo {
	mesh::Identity author;
	uint32_t post_timestamp = 0;
	char text[MAX_POST_TEXT_LEN + 1] = {};
};

struct RepeaterMesh : RoleMesh {
	using RoleMesh::RoleMesh;

	BbsEngine _bbs_engine;
	Filter _filter;
	uint16_t filterNow() { return 0; }
	void saveFilter() {}
	void sendNodeDiscoverReq() {}
	void noteClientSide(ClientInfo *) {}
	int handleRequest(ClientInfo *, uint32_t, uint8_t *, size_t, size_t) { return 0; }
	void onPeerDataRecv(mesh::Packet *packet, uint8_t type, int sender_idx, const uint8_t *secret, uint8_t *data,
			    size_t len) override;
	void handleCommand(uint32_t sender_timestamp, char *command, char *reply);

	mesh::LocalIdentity _room_id;
	bool _room_id_loaded = false;
	FileAcl _room_acl;
	RoomPostInfo _room_posts[MAX_UNSYNCED_POSTS];
	int _room_next_post_idx = 0;
	int _room_next_client_idx = 0;
	uint32_t _room_next_push = 0;
	uint32_t _room_dirty_acl_expiry = 0;
	uint32_t _room_next_local_advert = 0;
	uint32_t _room_next_flood_advert = 0;
	uint16_t _room_num_posted = 0;
	uint16_t _room_num_post_pushes = 0;
	RateLimiter _room_login_fail_limiter{4, 180};
	int room_adverts = 0;

	bool savePrefs() { return true; }
	bool roomEnsureIdentity() { return true; }
	void roomSendSelfAdvert(int, bool) { room_adverts++; }

	void roomLoadAcl();
	void roomSaveAcl();
	bool roomOpenAcl();
	bool roomRemoveClient(const uint8_t *pubkey, int key_len);
	void roomDropMembers();
	void roomOnAccessChanged();
	void roomAddPost(const mesh::Identity &author, const char *postData);
	void roomPushPostToClient(ClientInfo *client, RoomPostInfo &post);
	bool roomProcessAck(const uint8_t *data);
	void onSecondaryAnonDataRecv(mesh::Packet *packet, const uint8_t *secret, const mesh::Identity &sender,
				     uint8_t *data, size_t len) override;
	void roomLoop();
	uint32_t roomMsUntilNextMaintenance();
	bool roomHandleCommand(uint32_t sender_timestamp, const char *command, char *reply);
};

struct RoomServerMesh : RoleMesh {
	using RoleMesh::RoleMesh;

	RateLimiter login_fail_limiter{4, 180};
	uint32_t next_push = 0;

	void onAnonDataRecv(mesh::Packet *packet, const uint8_t *secret, const mesh::Identity &sender, uint8_t *data,
			    size_t len) override;
	void addPost(ClientInfo *, const char *) {}
	void addSystemPost(const char *) {}
	uint8_t getUnsyncedCount(ClientInfo *) { return 0; }
	int handleRequest(ClientInfo *, uint32_t, uint8_t *, size_t, size_t) { return 0; }
	static bool saveFilter(ClientInfo *client) { return client->isAdmin(); }
	void onPeerDataRecv(mesh::Packet *packet, uint8_t type, int sender_idx, const uint8_t *secret, uint8_t *data,
			    size_t len) override;
	void handleCommand(uint32_t sender_timestamp, char *command, char *reply);
};

struct Board {
	uint32_t getGpio() { return 0; }
	void setGpio(uint32_t) {}
};

struct SensorMesh : RoleMesh {
	using RoleMesh::RoleMesh;

	Board _board;
	uint8_t handleRequest(ClientInfo *, uint32_t, uint8_t, uint8_t *, size_t, size_t) { return 0; }
	bool handleIncomingMsg(ClientInfo &, uint32_t, uint8_t *, uint8_t, size_t) { return false; }
	void sendAckTo(const ClientInfo &, uint32_t, uint8_t) {}
	bool handleCustomCommand(uint32_t, char *, char *) { return false; }
	void handleRegionLoadLine(ClientInfo *, uint32_t, char *, char *) {}
	void onPeerDataRecv(mesh::Packet *packet, uint8_t type, int sender_idx, const uint8_t *secret, uint8_t *data,
			    size_t len) override;
	void handleCommand(ClientInfo *from, uint32_t sender_timestamp, char *command, char *reply);
};

struct PasswordCli {
	struct Callbacks {
		const char *getRole() { return "repeater"; }
	} callbacks, *_callbacks = &callbacks;
	NodePrefs *_prefs;
	bool savePrefs() { return true; }
	void run(const char *command, char *reply);
};

#define CLI_REPLY_SIZE CLI_REMOTE_REPLY_SIZE
#include "ztc_role_password.inc"
#undef CLI_REPLY_SIZE

#define Utils RoleUtils
#include "ztc_role_sensor.inc"
#include "ztc_role_room_server.inc"
#include "ztc_role_repeater.inc"
#include "ztc_role_room.inc"
#undef Utils

mesh::LocalIdentity key(uint8_t n)
{
	uint8_t seed[SEED_SIZE] = {n};
	mesh::LocalIdentity id;
	id.fromSeed(seed);
	return id;
}

template <typename Node> struct Fixture {
	test_support::Clock clock;
	test_support::Radio radio;
	StaticPoolPacketManager pool;
	Rng rng;
	Rtc rtc;
	Tables tables;
	Node mesh{radio, clock, rng, rtc, pool, tables};

	Fixture() { mesh.self_id = key(1); }
	~Fixture() { drop(); }

	int queued() { return pool.getOutboundTotal(); }
	void drop()
	{
		while (pool.getOutboundTotal() > 0) {
			pool.free(pool.removeOutboundByIdx(0));
		}
	}
	void advance(uint32_t ms)
	{
		clock.now += ms;
		rtc.now += ms / 1000;
	}
};

std::string hexKey(uint8_t n, size_t bytes = PUB_KEY_SIZE)
{
	char hex[PUB_KEY_SIZE * 2 + 1];
	mesh::RoleUtils::toHex(hex, key(n).pub_key, bytes);
	return hex;
}

/* Role in the login reply, -1 without a reply. */
template <typename Node> int loginReply(Fixture<Node> &f, void (Node::*recv)(mesh::Packet *, const uint8_t *,
				const mesh::Identity &, uint8_t *, size_t),
				uint8_t n, const char *password, uint32_t timestamp, uint32_t sync_since)
{
	uint8_t data[64] = {};
	uint8_t secret[PUB_KEY_SIZE] = {n};
	memcpy(data, &timestamp, 4);
	memcpy(&data[4], &sync_since, 4);
	memcpy(&data[8], password, strlen(password));
	mesh::Packet *pkt = f.mesh.obtainNewPacket();
	CHECK(pkt != nullptr);
	pkt->header = (PAYLOAD_TYPE_ANON_REQ << PH_TYPE_SHIFT) | ROUTE_TYPE_FLOOD;
	pkt->path_len = 0;
	f.mesh.sent.clear();
	(f.mesh.*recv)(pkt, secret, key(n), data, 8 + 16);
	f.pool.free(pkt);
	f.drop();
	if (f.mesh.sent.empty()) {
		return -1;
	}
	CHECK(f.mesh.sent[0].dest.matches(key(n)));
	return f.mesh.sent[0].data[7] & PERM_ACL_ROLE_MASK;
}

struct RoomServer : Fixture<RoomServerMesh> {
	uint32_t stamp = RTC_START;

	RoomServer()
	{
		strcpy(mesh._prefs.password, "admin-pw");
		strcpy(mesh._prefs.guest_password, "member-pw");
	}
	int login(uint8_t n, const char *password)
	{
		return loginReply(*this, &RoomServerMesh::onAnonDataRecv, n, password, ++stamp, 0);
	}
};

struct Room : Fixture<RepeaterMesh> {
	uint32_t stamp = RTC_START;

	Room()
	{
		mesh.store.room_id = mesh._room_id = key(2);
		mesh._room_id_loaded = true;
		mesh._prefs.vroom.enabled = 1;
		strcpy(mesh._prefs.password, "admin-pw");
		strcpy(mesh._prefs.vroom.password, "member-pw");
	}
	int login(uint8_t n, const char *password, uint32_t sync_since = 0)
	{
		return loginReply<RepeaterMesh>(*this, &RepeaterMesh::onSecondaryAnonDataRecv, n, password, ++stamp, sync_since);
	}
	std::string cli(const std::string &line)
	{
		std::vector<char> command(line.begin(), line.end());
		command.push_back('\0');
		char reply[CLI_REMOTE_REPLY_SIZE] = "";
		mesh.handleCommand(0, command.data(), reply);
		return reply;
	}
	ClientInfo *member(uint8_t n, uint8_t perms)
	{
		ClientInfo *c = mesh._room_acl.putClient(key(n), perms);
		CHECK(c != nullptr);
		c->last_activity = rtc.now;
		return c;
	}
};

}  // namespace

TEST(ztc_room_timers, "ZTC-ROOM-001", "Room deadlines hold after 49.7 days of uptime and across the clock wrap") {
	for (uint32_t start : {5000u, 0xFFFFFF00u}) {
		Room f;
		f.clock.now = start;
		ClientInfo *c = f.member(10, PERM_ACL_READ_WRITE);
		f.mesh.roomAddPost(key(11), "one");
		f.mesh.roomAddPost(key(11), "two");
		f.mesh._room_next_flood_advert = f.mesh.futureMillis(30000);
		f.mesh._room_dirty_acl_expiry = f.mesh.futureMillis(30000);
		f.mesh.roomLoop();
		CHECK(f.queued() == 0);   // PUSH_NOTIFY_DELAY_MILLIS

		f.advance(3000);
		CHECK(f.mesh.roomMsUntilNextMaintenance() == 0);
		f.mesh.roomLoop();
		CHECK(f.queued() == 1 && c->extra.room.pending_ack != 0);
		CHECK(f.mesh.roomMsUntilNextMaintenance() == 12000);   // the flood push's ACK timeout

		f.advance(2000);
		f.mesh.roomLoop();
		CHECK(c->extra.room.pending_ack != 0 && c->extra.room.push_failures == 0);
		CHECK(f.queued() == 1);
		CHECK(f.mesh.room_adverts == 0 && f.mesh._room_dirty_acl_expiry != 0);

		const uint32_t ack = c->extra.room.pending_ack;
		CHECK(f.mesh.roomProcessAck((const uint8_t *)&ack));
		f.advance(200);
		f.mesh.roomLoop();
		CHECK(f.queued() == 2 && c->extra.room.push_failures == 0);
		f.advance(12001);
		f.mesh.roomLoop();
		CHECK(c->extra.room.push_failures == 1);

		f.advance(20000);
		f.mesh.roomLoop();
		CHECK(f.mesh.room_adverts == 1 && f.mesh._room_next_flood_advert == 0);
		CHECK(f.mesh._room_dirty_acl_expiry == 0);
	}
}

TEST(ztc_room_setperm_revokes, "ZTC-ROOM-002", "setperm with role 0 also removes the key from the virtual room and saves it") {
	Room f;
	const mesh::LocalIdentity self = key(1);
	// An admin of both, one of the room only, one of the repeater only.
	for (uint8_t n : {10, 12}) {
		CHECK(f.mesh.acl.applyPermissions(self, key(n).pub_key, PUB_KEY_SIZE, PERM_ACL_ADMIN));
	}
	for (uint8_t n : {10, 11, 13}) {
		f.member(n, PERM_ACL_ADMIN);
	}
	f.mesh.roomSaveAcl();
	f.mesh._room_next_client_idx = 2;

	CHECK(f.cli("setperm 00 " + hexKey(10)) == "OK");
	CHECK(f.mesh.acl.getClient(key(10).pub_key, PUB_KEY_SIZE) == nullptr);
	CHECK(f.mesh._room_acl.getClient(key(10).pub_key, PUB_KEY_SIZE) == nullptr);
	CHECK(!f.mesh._room_acl.storedHas(key(10)) && f.mesh._room_acl.storedHas(key(11)));
	CHECK(f.mesh._room_next_client_idx < f.mesh._room_acl.getNumClients());

	CHECK(f.cli("setperm " + hexKey(11, 4) + " 0") == "OK");   // room only, by prefix
	CHECK(!f.mesh._room_acl.storedHas(key(11)) && f.mesh._room_acl.storedHas(key(13)));
	CHECK(f.cli("setperm 00 " + hexKey(12)) == "OK");          // repeater only
	CHECK(f.cli("setperm 00 " + hexKey(12)) == "Err - invalid params");
	CHECK(f.cli("setperm 00 ") == "Err - invalid params");     // an empty prefix matches nobody
	CHECK(f.mesh._room_acl.getNumClients() == 1);
	CHECK(f.cli("setperm 02 " + hexKey(13)) == "OK");          // another role stays with the repeater
	CHECK(f.mesh._room_acl.getClient(key(13).pub_key, PUB_KEY_SIZE)->isAdmin());
}

TEST(ztc_room_setperm_room_off, "ZTC-ROOM-003", "setperm with role 0 reaches a room that has been off since boot") {
	Room f;
	f.member(10, PERM_ACL_ADMIN);
	f.member(11, PERM_ACL_ADMIN);
	f.mesh.roomSaveAcl();
	static_cast<ClientACL &>(f.mesh._room_acl) = ClientACL();
	f.mesh._room_id_loaded = false;
	f.mesh._prefs.vroom.enabled = 0;

	CHECK(f.cli("setperm 00 " + hexKey(10)) == "OK");
	CHECK(!f.mesh._room_acl.storedHas(key(10)) && f.mesh._room_acl.storedHas(key(11)));

	// No identity: the room was never used.
	Room g;
	g.mesh._room_id_loaded = false;
	g.mesh.store.has_room_id = false;
	CHECK(g.cli("setperm 00 " + hexKey(10)) == "Err - invalid params");
}

TEST(ztc_room_setperm_prefix, "ZTC-ROOM-004", "A prefix names one client: the repeater's match decides which key leaves the room") {
	// Two keys that share their first byte.
	uint8_t a = 10, b = 11;
	while (key(b).pub_key[0] != key(a).pub_key[0]) {
		if (++b == 0) {
			b = (uint8_t)(++a + 1);
		}
	}
	Room f;
	f.mesh.acl.putClient(key(a), PERM_ACL_ADMIN);
	f.member(b, PERM_ACL_ADMIN);
	f.member(a, PERM_ACL_ADMIN);
	CHECK(f.cli("setperm 00 " + hexKey(a, 1)) == "OK");
	CHECK(f.mesh._room_acl.getClient(key(a).pub_key, PUB_KEY_SIZE) == nullptr);
	CHECK(f.mesh._room_acl.getClient(key(b).pub_key, PUB_KEY_SIZE) != nullptr);
}

TEST(ztc_room_login_limit, "ZTC-ROOM-005", "Guessing passwords in an open or read-only virtual room spends the limit, then only the mode's access is given") {
	for (uint8_t access : {vroom::ACCESS_OPEN, vroom::ACCESS_READ_ONLY}) {
		const int by_mode = access == vroom::ACCESS_OPEN ? PERM_ACL_READ_WRITE : PERM_ACL_GUEST;
		Room f;
		f.mesh._prefs.vroom.access = access;
		CHECK(f.login(20, "admin-pw") == PERM_ACL_ADMIN);
		CHECK(f.login(21, "member-pw") == PERM_ACL_READ_WRITE);
		for (int i = 0; i < 10; i++) {
			CHECK(f.login((uint8_t)(30 + i), "") == by_mode);   // a blank password is not a guess
		}
		for (int i = 0; i < 4; i++) {
			CHECK(f.login(50, "wrong") == by_mode);
		}
		CHECK(f.login(50, "admin-pw") == by_mode);
		CHECK(f.login(51, "member-pw") == by_mode);
		CHECK(f.login(52, "") == by_mode);
		CHECK(f.login(20, "admin-pw") == PERM_ACL_ADMIN);   // known clients keep their role
		CHECK(f.login(20, "") == PERM_ACL_ADMIN);
		CHECK(f.login(21, "member-pw") == PERM_ACL_READ_WRITE);

		f.advance(180000);
		CHECK(f.login(50, "admin-pw") == PERM_ACL_ADMIN);
	}
	Room p;
	p.mesh._prefs.vroom.access = vroom::ACCESS_PRIVATE;
	for (int i = 0; i < 4; i++) {
		CHECK(p.login(50, "wrong") == -1);
	}
	CHECK(p.login(50, "admin-pw") == -1);
}

TEST(ztc_room_server_login_limit, "ZTC-ROOM-006", "Guessing passwords in a room server with allow.read.only spends the limit, then only guest access is given") {
	RoomServer f;
	f.mesh._prefs.allow_read_only = 1;
	CHECK(f.login(20, "admin-pw") == PERM_ACL_ADMIN);
	for (int i = 0; i < 10; i++) {
		CHECK(f.login((uint8_t)(30 + i), "") == PERM_ACL_GUEST);
	}
	CHECK(f.login(21, "member-pw") == PERM_ACL_READ_WRITE);
	for (int i = 0; i < 4; i++) {
		CHECK(f.login(50, "wrong") == PERM_ACL_GUEST);
	}
	CHECK(f.login(50, "admin-pw") == PERM_ACL_GUEST);
	CHECK(f.login(51, "member-pw") == PERM_ACL_GUEST);
	CHECK(f.login(20, "admin-pw") == PERM_ACL_ADMIN);
	f.advance(180000);
	CHECK(f.login(50, "admin-pw") == PERM_ACL_ADMIN);

	RoomServer closed;
	for (int i = 0; i < 4; i++) {
		CHECK(closed.login(50, "wrong") == -1);
	}
	CHECK(closed.login(50, "admin-pw") == -1);
}

TEST(ztc_room_blank_relogin_marks, "ZTC-ROOM-007", "A repeated blank re-login does not move sync_since back; it still resets the request mark") {
	Room f;
	ClientInfo *c = f.member(10, PERM_ACL_READ_WRITE);
	c->last_timestamp = RTC_START;
	const auto relogin = [&](const char *password, uint32_t timestamp, uint32_t sync_since) {
		return loginReply<RepeaterMesh>(f, &RepeaterMesh::onSecondaryAnonDataRecv, 10, password, timestamp, sync_since);
	};
	CHECK(relogin("", RTC_START + 10, 500) == PERM_ACL_READ_WRITE);
	CHECK(c->last_req_timestamp == RTC_START + 10 && c->extra.room.sync_since == 500);

	c->last_req_timestamp = RTC_START + 60;   // a forged request mark, and pushes since then
	c->extra.room.sync_since = 900;
	CHECK(relogin("", RTC_START + 10, 500) == PERM_ACL_READ_WRITE);
	CHECK(c->last_req_timestamp == RTC_START + 10 && c->extra.room.sync_since == 900);

	CHECK(relogin("", RTC_START + 70, 1000) == PERM_ACL_READ_WRITE);
	CHECK(c->last_req_timestamp == RTC_START + 70 && c->extra.room.sync_since == 1000);
	CHECK(relogin("", RTC_START + 80, 0) == PERM_ACL_READ_WRITE);
	CHECK(c->extra.room.sync_since == 1000 && c->last_timestamp == RTC_START);

	// A password login still sets both.
	CHECK(relogin("member-pw", RTC_START + 20, 500) == PERM_ACL_READ_WRITE);
	CHECK(c->last_req_timestamp == RTC_START + 20 && c->extra.room.sync_since == 500);
}

/* Client `from` (its slot) sends `setperm 00 <remove>` over the mesh; returns the first bytes of who was answered. */
template <typename Node> std::vector<uint8_t> remoteRemove(int from, uint8_t remove)
{
	Fixture<Node> f;
	for (uint8_t n : {10, 11, 12}) {
		CHECK(f.mesh.acl.applyPermissions(f.mesh.self_id, key(n).pub_key, PUB_KEY_SIZE, PERM_ACL_ADMIN));
	}
	f.mesh.matching_peer_indexes[0] = from;

	const std::string command = "setperm 00 " + hexKey(remove);
	uint8_t data[MAX_PACKET_PAYLOAD] = {};
	const uint32_t timestamp = RTC_START + 5;
	memcpy(data, &timestamp, 4);
	data[4] = TXT_TYPE_CLI_DATA << 2;
	memcpy(&data[5], command.data(), command.size());
	const uint8_t secret[PUB_KEY_SIZE] = {};
	mesh::Packet *pkt = f.mesh.obtainNewPacket();
	CHECK(pkt != nullptr);
	pkt->header = (PAYLOAD_TYPE_TXT_MSG << PH_TYPE_SHIFT) | ROUTE_TYPE_FLOOD;
	pkt->path_len = 0;
	f.mesh.onPeerDataRecv(pkt, PAYLOAD_TYPE_TXT_MSG, 0, secret, data, 5 + command.size());
	f.pool.free(pkt);
	CHECK(f.mesh.acl.getNumClients() == 2);

	std::vector<uint8_t> answered;
	for (const Sent &s : f.mesh.sent) {
		CHECK(s.data.substr(5) == "OK");
		answered.push_back(s.dest.pub_key[0]);
	}
	return answered;
}

TEST(ztc_remote_setperm_reply, "ZTC-ROOM-008", "The reply to a remote setperm that removes a client goes to its sender, and to nobody when it removed itself") {
	const std::vector<uint8_t> sender = {key(11).pub_key[0]}, nobody;
	CHECK(remoteRemove<RoomServerMesh>(1, 10) == sender);
	CHECK(remoteRemove<RoomServerMesh>(1, 12) == sender);
	CHECK(remoteRemove<RoomServerMesh>(1, 11) == nobody);
	CHECK(remoteRemove<RepeaterMesh>(1, 10) == sender);
	CHECK(remoteRemove<RepeaterMesh>(1, 11) == nobody);
	CHECK(remoteRemove<SensorMesh>(1, 10) == sender);
	CHECK(remoteRemove<SensorMesh>(1, 11) == nobody);
}

TEST(ztc_room_password_distinct, "ZTC-ROOM-009", "The admin password and the virtual room's password cannot be the same") {
	Room f;
	NodePrefs &prefs = f.mesh._prefs;
	char reply[CLI_REMOTE_REPLY_SIZE] = "";
	const auto room = [&](const char *command) {
		char routed[CLI_REMOTE_REPLY_SIZE];
		CHECK(zcmd::route(command, true, true, false, routed, sizeof(routed)) == zcmd::Route::Ready);
		CHECK(f.mesh.roomHandleCommand(0, routed, reply));
		return std::string(reply);
	};
	CHECK(room("mc.room.password admin-pw") == "Error: must differ from the admin password");
	CHECK(std::string(prefs.vroom.password) == "member-pw");
	CHECK(room("mc.room.password other-pw") == "OK - room password set");

	PasswordCli cli;
	cli._prefs = &prefs;
	cli.run("password other-pw", reply);
	CHECK(std::string(reply) == "Error, must differ from room password");
	CHECK(std::string(prefs.password) == "admin-pw");
	cli.run("password new-pw", reply);
	CHECK(std::string(prefs.password) == "new-pw");

	CHECK(room("mc.room.password clear") == "OK - room password cleared");
	cli.run("password other-pw", reply);
	CHECK(std::string(prefs.password) == "other-pw");
}
