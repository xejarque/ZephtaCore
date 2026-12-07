/*
 * SPDX-License-Identifier: MIT
 * BbsStore - persistent binary store implementation.
 */

#include "BbsStore.h"
#include <ctype.h>
#include <stdio.h>

namespace bbs {

namespace {

int ciCompare(const char* a, const char* b)
{
	while (*a && *b) {
		int ca = tolower((unsigned char)*a);
		int cb = tolower((unsigned char)*b);
		if (ca != cb) {
			return ca - cb;
		}
		a++;
		b++;
	}
	return tolower((unsigned char)*a) - tolower((unsigned char)*b);
}

int hexVal(char c)
{
	if (c >= '0' && c <= '9') return c - '0';
	if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
	if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
	return -1;
}

enum class Load { Ok, Absent, Bad };

FileHeader emptyHeader(size_t record_size)
{
	FileHeader hdr{};
	hdr.magic = BbsStore::FILE_MAGIC;
	hdr.version = BbsStore::SCHEMA_VERSION;
	hdr.record_size = (uint16_t)record_size;
	hdr.next_id = 1;
	return hdr;
}

bool headerValid(const FileHeader& hdr, size_t record_size)
{
	return hdr.magic == BbsStore::FILE_MAGIC && hdr.version == BbsStore::SCHEMA_VERSION &&
	       hdr.record_size == record_size;
}

template <typename T>
Load loadArrayFile(Backend* b, const char* path, T* arr, int cap, uint32_t& next_id_out)
{
	if (!b->exists(path)) {
		return Load::Absent;
	}
	FileHeader hdr{};
	size_t n = 0;
	if (!b->readFile(path, 0, &hdr, sizeof(hdr), &n) || n != sizeof(hdr) || !headerValid(hdr, sizeof(T))) {
		return Load::Bad;
	}
	for (int i = 0; i < cap; i++) {
		arr[i].clear();
	}
	const int count = (hdr.count < cap) ? (int)hdr.count : cap;
	const size_t bytes = (size_t)count * sizeof(T);
	size_t got = 0;
	if (count > 0 && (!b->readFile(path, sizeof(hdr), arr, bytes, &got) || got != bytes)) {
		for (int i = 0; i < cap; i++) {
			arr[i].clear();
		}
		return Load::Bad;
	}
	next_id_out = hdr.next_id;
	return Load::Ok;
}

template <typename T>
bool saveArrayFile(Backend* b, const char* path, const T* arr, int cap, uint32_t next_id)
{
	FileHeader hdr = emptyHeader(sizeof(T));
	hdr.count = (uint16_t)cap;
	hdr.next_id = next_id;
	return b->replaceFile(path, &hdr, sizeof(hdr), arr, (size_t)cap * sizeof(T));
}

}  // namespace

BbsStore::BbsStore()
	: _backend(nullptr),
	  _failed_file(nullptr),
	  _failed_path{},
	  _users_dirty(false),
	  _users_touched(false),
	  _next_mail_id(1),
	  _next_wall_id(1),
	  _next_poll_id(1)
{
	for (int i = 0; i < MAX_USERS; i++) _users[i].clear();
	for (int i = 0; i < MAX_BOARDS; i++) _boards[i].clear();
	for (int i = 0; i < MAX_WALL; i++) _wall[i].clear();
	for (int i = 0; i < MAX_POLLS; i++) _polls[i].clear();
	for (int i = 0; i < MAX_BULLETINS; i++) _bulletins[i].clear();
}

void BbsStore::safeCopy(char* dst, size_t cap, const char* src)
{
	if (!dst || cap == 0) {
		return;
	}
	if (!src) {
		dst[0] = '\0';
		return;
	}
	size_t n = zcmd::utf8Cut(src, cap - 1);
	memcpy(dst, src, n);
	dst[n] = '\0';
}

void BbsStore::sanitizeHandle(const char* in, char* out, size_t cap)
{
	if (!out || cap == 0) {
		return;
	}
	size_t w = 0;
	if (in) {
		for (size_t i = 0; in[i] && w + 1 < cap; i++) {
			unsigned char c = (unsigned char)in[i];
			if (isalnum(c) || c == '_' || c == '-' || c == '.') {
				out[w++] = (char)c;
			}
		}
	}
	out[w] = '\0';
}

uint32_t BbsStore::pubkeyHash32(const uint8_t* pubkey)
{
	uint32_t h = 2166136261u;
	for (size_t i = 0; i < PUBKEY_LEN; i++) {
		h ^= pubkey[i];
		h *= 16777619u;
	}
	return h;
}

void BbsStore::boardPath(uint8_t board_id, char* out, size_t cap)
{
	snprintf(out, cap, "boards/b%u.dat", (unsigned)board_id);
}

template <typename T>
bool BbsStore::loadOrCreate(const char* path, T* arr, int cap, uint32_t& next_id, bool create)
{
	switch (loadArrayFile(_backend, path, arr, cap, next_id)) {
	case Load::Ok:
		return true;
	case Load::Absent:
		for (int i = 0; i < cap; i++) {
			arr[i].clear();
		}
		next_id = 1;
		return !create || saveArrayFile(_backend, path, arr, cap, next_id);
	default:
		_failed_file = path;
		return false;
	}
}

bool BbsStore::begin(Backend* backend, uint8_t default_lang)
{
	_backend = backend;
	_failed_file = nullptr;
	_users_dirty = false;
	_users_touched = false;
	if (!_backend) {
		return false;
	}
	if (!_backend->ensureDir("boards")) {
		return false;
	}

	uint32_t unused = 0;
	if (!loadOrCreate("users.dat", _users, MAX_USERS, unused, true) ||
	    !loadOrCreate("boards.dat", _boards, MAX_BOARDS, unused, false) ||
	    !loadOrCreate("wall.dat", _wall, MAX_WALL, _next_wall_id, true) ||
	    !loadOrCreate("polls.dat", _polls, MAX_POLLS, _next_poll_id, true) ||
	    !loadOrCreate("bulletins.dat", _bulletins, MAX_BULLETINS, unused, false)) {
		return false;
	}
	FileHeader hdr{};
	for (int i = 0; i < MAX_BOARDS; i++) {
		if (_boards[i].valid && !readBoardHeader(_boards[i].id, hdr)) {
			boardPath(_boards[i].id, _failed_path, sizeof(_failed_path));
			_failed_file = _failed_path;
			return false;
		}
	}
	if (!ensureMailHeader(hdr)) {
		_failed_file = "mail.dat";
		return false;
	}
	_next_mail_id = hdr.next_id ? hdr.next_id : 1;

	seedDefaults(default_lang);
	return true;
}

void BbsStore::seedDefaults(uint8_t default_lang)
{
	if (countBoards() == 0) {
		if (default_lang == LANG_EN) {
			addBoard("General");
			addBoard("Emergency");
			addBoard("Tech");
			addBoard("Market");
		} else {
			addBoard("General");
			addBoard("Emergencias");
			addBoard("RadioTech");
			addBoard("Mercadillo");
		}
	}

	bool has_bulletin = false;
	for (int i = 0; i < MAX_BULLETINS; i++) {
		if (_bulletins[i].valid) {
			has_bulletin = true;
			break;
		}
	}
	if (!has_bulletin) {
		if (default_lang == LANG_EN) {
			setBulletin("rules", "BBS Rules",
				    "Be respectful, keep posts concise, and avoid flooding.", 0);
			setBulletin("emerg", "Emergency Info",
				    "Use #emerg or Board 2 for urgent off-grid traffic.", 0);
		} else {
			setBulletin("normas", "Normas BBS",
				    "Respeto en tablones, mensajes breves y sin spam en la red.", 0);
			setBulletin("emerg", "Emergencias",
				    "Usa #emerg o el Tablon 2 para trafico off-grid prioritario.", 0);
		}
	}
}

void BbsStore::flushIfDirty()
{
	if (_users_dirty) {
		flush();
	}
}

void BbsStore::flush()
{
	if ((_users_dirty || _users_touched) && _backend && saveUsers()) {
		_users_dirty = false;
		_users_touched = false;
	}
}

bool BbsStore::saveUsers()
{
	return saveArrayFile(_backend, "users.dat", _users, MAX_USERS, 0);
}

bool BbsStore::saveBoards()
{
	return saveArrayFile(_backend, "boards.dat", _boards, MAX_BOARDS, 0);
}

bool BbsStore::saveWall()
{
	return saveArrayFile(_backend, "wall.dat", _wall, MAX_WALL, _next_wall_id);
}

bool BbsStore::savePolls()
{
	return saveArrayFile(_backend, "polls.dat", _polls, MAX_POLLS, _next_poll_id);
}

bool BbsStore::saveBulletins()
{
	return saveArrayFile(_backend, "bulletins.dat", _bulletins, MAX_BULLETINS, 0);
}

/* ── Users ──────────────────────────────────────────────────────────── */

int BbsStore::findUserByPubKey(const uint8_t* pubkey) const
{
	if (!pubkey) return -1;
	for (int i = 0; i < MAX_USERS; i++) {
		if (_users[i].valid && memcmp(_users[i].pubkey, pubkey, PUBKEY_LEN) == 0) {
			return i;
		}
	}
	return -1;
}

int BbsStore::findUserByHandle(const char* handle) const
{
	if (!handle) return -1;
	if (handle[0] == '@') handle++;
	if (!handle[0]) return -1;
	for (int i = 0; i < MAX_USERS; i++) {
		if (_users[i].valid && ciCompare(_users[i].handle, handle) == 0) {
			return i;
		}
	}
	return -1;
}

int BbsStore::findUserByPrefix(const uint8_t* prefix, size_t prefix_len) const
{
	if (!prefix || prefix_len == 0 || prefix_len > PUBKEY_LEN) return -1;
	int match = -1;
	for (int i = 0; i < MAX_USERS; i++) {
		if (_users[i].valid && memcmp(_users[i].pubkey, prefix, prefix_len) == 0) {
			if (match >= 0) {
				return -1;  // ambiguous
			}
			match = i;
		}
	}
	return match;
}

int BbsStore::findUserByHexPrefix(const char* hex) const
{
	if (!hex) return -1;
	size_t len = strlen(hex);
	if (len < 2 || (len % 2) != 0 || len > PUBKEY_LEN * 2) {
		return -1;
	}
	uint8_t raw[PUBKEY_LEN];
	size_t bytes = len / 2;
	for (size_t i = 0; i < bytes; i++) {
		int hi = hexVal(hex[i * 2]);
		int lo = hexVal(hex[i * 2 + 1]);
		if (hi < 0 || lo < 0) return -1;
		raw[i] = (uint8_t)((hi << 4) | lo);
	}
	return findUserByPrefix(raw, bytes);
}

const UserRecord* BbsStore::getUser(int idx) const
{
	if (idx < 0 || idx >= MAX_USERS || !_users[idx].valid) return nullptr;
	return &_users[idx];
}

UserRecord* BbsStore::getUserMut(int idx)
{
	if (idx < 0 || idx >= MAX_USERS || !_users[idx].valid) return nullptr;
	return &_users[idx];
}

bool BbsStore::isReservedHandle(const char* handle)
{
	return ciCompare(handle, SYSOP_AUTHOR) == 0;
}

int BbsStore::upsertUser(const uint8_t* pubkey, const char* default_name, uint8_t default_lang,
			 uint32_t now, bool* is_new)
{
	if (is_new) *is_new = false;
	if (!pubkey) return -1;

	int idx = findUserByPubKey(pubkey);
	if (idx >= 0) {
		if (now > _users[idx].last_seen) {
			_users[idx].last_seen = now;
			_users_touched = true;
		}
		return idx;
	}

	/* Free slot, or the least recently seen user that is neither SysOp nor banned. */
	int slot = -1;
	int oldest_idx = -1;
	uint32_t oldest_ts = 0xFFFFFFFFu;
	for (int i = 0; i < MAX_USERS; i++) {
		if (!_users[i].valid) {
			slot = i;
			break;
		}
		if (!_users[i].isSysOp() && !_users[i].isBanned() && _users[i].last_seen <= oldest_ts) {
			oldest_ts = _users[i].last_seen;
			oldest_idx = i;
		}
	}
	if (slot < 0) {
		slot = oldest_idx;
	}
	if (slot < 0) {
		return -1;
	}

	UserRecord& u = _users[slot];
	u.clear();
	u.valid = 1;
	u.lang = (default_lang == LANG_EN) ? LANG_EN : LANG_ES;
	memcpy(u.pubkey, pubkey, PUBKEY_LEN);
	u.last_seen = now;

	char cand[HANDLE_MAX + 1];
	sanitizeHandle(default_name, cand, sizeof(cand));
	if (!cand[0] || isReservedHandle(cand) || findUserByHandle(cand) >= 0) {
		snprintf(cand, sizeof(cand), "u%02x%02x%02x",
			 (unsigned)pubkey[0], (unsigned)pubkey[1], (unsigned)pubkey[2]);
	}
	safeCopy(u.handle, sizeof(u.handle), cand);
	_users_dirty = true;
	if (is_new) *is_new = true;
	return slot;
}

bool BbsStore::setHandle(int idx, const char* handle)
{
	UserRecord* u = getUserMut(idx);
	if (!u || !handle) return false;
	if (handle[0] == '@') handle++;

	size_t len = strlen(handle);
	if (len == 0 || len > HANDLE_MAX) return false;
	for (size_t i = 0; i < len; i++) {
		unsigned char c = (unsigned char)handle[i];
		if (!(isalnum(c) || c == '_' || c == '-' || c == '.')) {
			return false;
		}
	}
	if (isReservedHandle(handle)) {
		return false;
	}
	int existing = findUserByHandle(handle);
	if (existing >= 0 && existing != idx) {
		return false;
	}
	safeCopy(u->handle, sizeof(u->handle), handle);
	_users_dirty = true;
	return true;
}

bool BbsStore::setBio(int idx, const char* bio)
{
	UserRecord* u = getUserMut(idx);
	if (!u || !bio) return false;
	safeCopy(u->bio, sizeof(u->bio), bio);
	_users_dirty = true;
	return true;
}

bool BbsStore::setLang(int idx, uint8_t lang)
{
	UserRecord* u = getUserMut(idx);
	if (!u) return false;
	u->lang = (lang == LANG_EN) ? LANG_EN : LANG_ES;
	_users_dirty = true;
	return true;
}

bool BbsStore::setNotify(int idx, bool enabled)
{
	UserRecord* u = getUserMut(idx);
	if (!u) return false;
	if (enabled) u->flags |= USER_FLAG_NOTIFY;
	else u->flags &= (uint8_t)~USER_FLAG_NOTIFY;
	_users_dirty = true;
	return true;
}

bool BbsStore::setSysOp(int idx, bool sysop)
{
	UserRecord* u = getUserMut(idx);
	if (!u) return false;
	if (sysop) u->flags |= USER_FLAG_SYSOP;
	else u->flags &= (uint8_t)~USER_FLAG_SYSOP;
	_users_dirty = true;
	return true;
}

bool BbsStore::setBanned(const uint8_t* prefix, size_t prefix_len, bool banned)
{
	int idx = findUserByPrefix(prefix, prefix_len);
	if (idx < 0) return false;
	if (banned) _users[idx].flags |= USER_FLAG_BANNED;
	else _users[idx].flags &= (uint8_t)~USER_FLAG_BANNED;
	_users_dirty = true;
	flushIfDirty();
	return true;
}

int BbsStore::countUsers() const
{
	int n = 0;
	for (int i = 0; i < MAX_USERS; i++) {
		if (_users[i].valid) n++;
	}
	return n;
}

int BbsStore::listUsersPage(int page, int per_page, int* out_indices, int& total_pages) const
{
	if (per_page <= 0) per_page = 1;
	int all[MAX_USERS];
	int total = 0;
	for (int i = 0; i < MAX_USERS; i++) {
		if (_users[i].valid) all[total++] = i;
	}
	/* Sort most recently seen first (simple insertion sort on small index list). */
	for (int i = 1; i < total; i++) {
		int k = all[i];
		int j = i - 1;
		while (j >= 0 && _users[all[j]].last_seen < _users[k].last_seen) {
			all[j + 1] = all[j];
			j--;
		}
		all[j + 1] = k;
	}
	total_pages = (total == 0) ? 1 : ((total + per_page - 1) / per_page);
	if (page < 1) page = 1;
	if (page > total_pages) page = total_pages;
	int start = (page - 1) * per_page;
	int count = 0;
	for (int i = start; i < total && count < per_page; i++) {
		out_indices[count++] = all[i];
	}
	return count;
}

/* ── Boards & Posts ─────────────────────────────────────────────────── */

int BbsStore::countBoards() const
{
	int n = 0;
	for (int i = 0; i < MAX_BOARDS; i++) {
		if (_boards[i].valid) n++;
	}
	return n;
}

const BoardMeta* BbsStore::getBoard(int idx) const
{
	if (idx < 0 || idx >= MAX_BOARDS || !_boards[idx].valid) return nullptr;
	return &_boards[idx];
}

int BbsStore::findBoardIndex(uint8_t board_id) const
{
	for (int i = 0; i < MAX_BOARDS; i++) {
		if (_boards[i].valid && _boards[i].id == board_id) return i;
	}
	return -1;
}

int BbsStore::addBoard(const char* name)
{
	if (!name || !name[0] || !_backend) return -1;
	uint8_t max_id = 0;
	int free_slot = -1;
	for (int i = 0; i < MAX_BOARDS; i++) {
		if (_boards[i].valid) {
			if (ciCompare(_boards[i].name, name) == 0) return -1;
			if (_boards[i].id > max_id) max_id = _boards[i].id;
		} else if (free_slot < 0) {
			free_slot = i;
		}
	}
	if (free_slot < 0) return -1;

	BoardMeta& b = _boards[free_slot];
	b.clear();
	b.valid = 1;
	b.id = (uint8_t)(max_id + 1);
	b.post_count = 0;
	b.next_seq = 1;
	safeCopy(b.name, sizeof(b.name), name);

	char path[32];
	boardPath(b.id, path, sizeof(path));
	const FileHeader hdr = emptyHeader(sizeof(BoardPost));
	_backend->replaceFile(path, &hdr, sizeof(hdr), nullptr, 0);
	saveBoards();
	return b.id;
}

bool BbsStore::readBoardHeader(uint8_t board_id, FileHeader& hdr)
{
	if (!_backend) return false;
	char path[32];
	boardPath(board_id, path, sizeof(path));
	if (!_backend->exists(path)) {
		hdr = emptyHeader(sizeof(BoardPost));
		return _backend->replaceFile(path, &hdr, sizeof(hdr), nullptr, 0);
	}
	size_t n = 0;
	return _backend->readFile(path, 0, &hdr, sizeof(hdr), &n) && n == sizeof(hdr) &&
	       headerValid(hdr, sizeof(BoardPost));
}

uint32_t BbsStore::addPost(uint8_t board_id, const uint8_t* author_pub, const char* author_name,
			   const char* text, uint32_t now, bool* ok)
{
	if (ok) *ok = false;
	int bidx = findBoardIndex(board_id);
	if (bidx < 0 || !author_pub || !text || !text[0] || !_backend) return 0;

	FileHeader hdr{};
	if (!readBoardHeader(board_id, hdr)) return 0;

	char path[32];
	boardPath(board_id, path, sizeof(path));

	int slots = (hdr.count < MAX_POSTS_PER_BOARD) ? (int)hdr.count : MAX_POSTS_PER_BOARD;
	int target_slot = -1;
	int evict_non_pinned = -1;
	uint32_t oldest_non_pinned_seq = 0xFFFFFFFFu;
	int evict_any = -1;
	uint32_t oldest_any_seq = 0xFFFFFFFFu;

	BoardPost tmp;
	for (int i = 0; i < slots; i++) {
		uint32_t ofs = (uint32_t)(sizeof(hdr) + (size_t)i * sizeof(BoardPost));
		size_t got = 0;
		if (!_backend->readFile(path, ofs, &tmp, sizeof(tmp), &got) || got != sizeof(tmp) || !tmp.valid) {
			target_slot = i;
			break;
		}
		if (!tmp.pinned && tmp.seq < oldest_non_pinned_seq) {
			oldest_non_pinned_seq = tmp.seq;
			evict_non_pinned = i;
		}
		if (tmp.seq < oldest_any_seq) {
			oldest_any_seq = tmp.seq;
			evict_any = i;
		}
	}

	if (target_slot < 0) {
		if (slots < MAX_POSTS_PER_BOARD) {
			target_slot = slots;
			hdr.count = (uint16_t)(slots + 1);
		} else {
			target_slot = (evict_non_pinned >= 0) ? evict_non_pinned : evict_any;
		}
	}
	if (target_slot < 0) return 0;

	uint32_t seq = hdr.next_id ? hdr.next_id : 1;
	hdr.next_id = seq + 1;

	BoardPost post;
	post.clear();
	post.valid = 1;
	post.seq = seq;
	post.timestamp = now;
	memcpy(post.author_pub, author_pub, PUBKEY_LEN);
	safeCopy(post.author_name, sizeof(post.author_name), author_name ? author_name : "anon");
	safeCopy(post.text, sizeof(post.text), text);

	uint32_t ofs = (uint32_t)(sizeof(hdr) + (size_t)target_slot * sizeof(BoardPost));
	if (!_backend->writeFileAt(path, ofs, &post, sizeof(post)) ||
	    !_backend->writeFileAt(path, 0, &hdr, sizeof(hdr))) {
		return 0;
	}

	/* Recount valid posts for accurate metadata. */
	uint16_t valid_cnt = 0;
	for (int i = 0; i < (int)hdr.count; i++) {
		uint32_t rofs = (uint32_t)(sizeof(hdr) + (size_t)i * sizeof(BoardPost));
		size_t got = 0;
		if (_backend->readFile(path, rofs, &tmp, sizeof(tmp), &got) && got == sizeof(tmp) && tmp.valid) {
			valid_cnt++;
		}
	}
	_boards[bidx].post_count = valid_cnt;
	_boards[bidx].next_seq = hdr.next_id;
	saveBoards();
	if (ok) *ok = true;
	return seq;
}

int BbsStore::listPostsPage(uint8_t board_id, int page, int per_page, BoardPost* out_posts,
			    int& total_posts, int& total_pages)
{
	total_posts = 0;
	total_pages = 1;
	if (per_page <= 0) per_page = 1;
	if (findBoardIndex(board_id) < 0 || !_backend) return 0;

	FileHeader hdr{};
	if (!readBoardHeader(board_id, hdr)) return 0;

	char path[32];
	boardPath(board_id, path, sizeof(path));

	struct Key {
		uint16_t slot;
		uint8_t pinned;
		uint32_t seq;
	};
	Key keys[MAX_POSTS_PER_BOARD];
	int count = 0;
	int slots = (hdr.count < MAX_POSTS_PER_BOARD) ? (int)hdr.count : MAX_POSTS_PER_BOARD;

	BoardPost tmp;
	for (int i = 0; i < slots; i++) {
		uint32_t ofs = (uint32_t)(sizeof(hdr) + (size_t)i * sizeof(BoardPost));
		size_t got = 0;
		if (_backend->readFile(path, ofs, &tmp, sizeof(tmp), &got) && got == sizeof(tmp) && tmp.valid) {
			keys[count++] = Key{(uint16_t)i, tmp.pinned, tmp.seq};
		}
	}

	/* Pinned first, then newest seq first. */
	for (int i = 1; i < count; i++) {
		Key k = keys[i];
		int j = i - 1;
		while (j >= 0 &&
		       (keys[j].pinned < k.pinned ||
			(keys[j].pinned == k.pinned && keys[j].seq < k.seq))) {
			keys[j + 1] = keys[j];
			j--;
		}
		keys[j + 1] = k;
	}

	total_posts = count;
	total_pages = (count == 0) ? 1 : ((count + per_page - 1) / per_page);
	if (page < 1) page = 1;
	if (page > total_pages) page = total_pages;

	int start = (page - 1) * per_page;
	int out_n = 0;
	for (int i = start; i < count && out_n < per_page; i++) {
		uint32_t ofs = (uint32_t)(sizeof(hdr) + (size_t)keys[i].slot * sizeof(BoardPost));
		size_t got = 0;
		if (_backend->readFile(path, ofs, &out_posts[out_n], sizeof(BoardPost), &got) &&
		    got == sizeof(BoardPost)) {
			out_n++;
		}
	}
	return out_n;
}

bool BbsStore::getPost(uint8_t board_id, uint32_t seq, BoardPost& out)
{
	if (findBoardIndex(board_id) < 0 || !_backend) return false;
	FileHeader hdr{};
	if (!readBoardHeader(board_id, hdr)) return false;
	char path[32];
	boardPath(board_id, path, sizeof(path));
	int slots = (hdr.count < MAX_POSTS_PER_BOARD) ? (int)hdr.count : MAX_POSTS_PER_BOARD;
	for (int i = 0; i < slots; i++) {
		uint32_t ofs = (uint32_t)(sizeof(hdr) + (size_t)i * sizeof(BoardPost));
		size_t got = 0;
		if (_backend->readFile(path, ofs, &out, sizeof(out), &got) && got == sizeof(out) &&
		    out.valid && out.seq == seq) {
			return true;
		}
	}
	return false;
}

bool BbsStore::deletePost(uint8_t board_id, uint32_t seq)
{
	int bidx = findBoardIndex(board_id);
	if (bidx < 0 || !_backend) return false;
	FileHeader hdr{};
	if (!readBoardHeader(board_id, hdr)) return false;
	char path[32];
	boardPath(board_id, path, sizeof(path));
	int slots = (hdr.count < MAX_POSTS_PER_BOARD) ? (int)hdr.count : MAX_POSTS_PER_BOARD;
	BoardPost tmp;
	for (int i = 0; i < slots; i++) {
		uint32_t ofs = (uint32_t)(sizeof(hdr) + (size_t)i * sizeof(BoardPost));
		size_t got = 0;
		if (_backend->readFile(path, ofs, &tmp, sizeof(tmp), &got) && got == sizeof(tmp) &&
		    tmp.valid && tmp.seq == seq) {
			tmp.clear();
			_backend->writeFileAt(path, ofs, &tmp, sizeof(tmp));
			if (_boards[bidx].post_count > 0) {
				_boards[bidx].post_count--;
				saveBoards();
			}
			return true;
		}
	}
	return false;
}

bool BbsStore::togglePin(uint8_t board_id, uint32_t seq, bool& pinned_out)
{
	if (findBoardIndex(board_id) < 0 || !_backend) return false;
	FileHeader hdr{};
	if (!readBoardHeader(board_id, hdr)) return false;
	char path[32];
	boardPath(board_id, path, sizeof(path));
	int slots = (hdr.count < MAX_POSTS_PER_BOARD) ? (int)hdr.count : MAX_POSTS_PER_BOARD;
	BoardPost tmp;
	for (int i = 0; i < slots; i++) {
		uint32_t ofs = (uint32_t)(sizeof(hdr) + (size_t)i * sizeof(BoardPost));
		size_t got = 0;
		if (_backend->readFile(path, ofs, &tmp, sizeof(tmp), &got) && got == sizeof(tmp) &&
		    tmp.valid && tmp.seq == seq) {
			tmp.pinned = tmp.pinned ? 0 : 1;
			pinned_out = tmp.pinned != 0;
			return _backend->writeFileAt(path, ofs, &tmp, sizeof(tmp));
		}
	}
	return false;
}

/* ── Private Mail ───────────────────────────────────────────────────── */

bool BbsStore::ensureMailHeader(FileHeader& hdr)
{
	if (!_backend) return false;
	if (!_backend->exists("mail.dat")) {
		hdr = emptyHeader(sizeof(MailRecord));
		return _backend->replaceFile("mail.dat", &hdr, sizeof(hdr), nullptr, 0);
	}
	size_t n = 0;
	return _backend->readFile("mail.dat", 0, &hdr, sizeof(hdr), &n) && n == sizeof(hdr) &&
	       headerValid(hdr, sizeof(MailRecord));
}

uint32_t BbsStore::sendMail(const uint8_t* from_pub, const char* from_name,
			    const uint8_t* to_pub, const char* text, uint32_t now, MailError* err)
{
	MailError dummy;
	MailError& e = err ? *err : dummy;
	e = MailError::Io;
	if (!from_pub || !to_pub || !text || !text[0] || !_backend) return 0;
	FileHeader hdr{};
	if (!ensureMailHeader(hdr)) return 0;

	int slots = (hdr.count < MAX_MAIL) ? (int)hdr.count : MAX_MAIL;
	int free_slot = -1;
	int oldest_read_slot = -1;
	uint32_t oldest_read_id = 0xFFFFFFFFu;
	int unread_from_sender = 0;

	MailRecord tmp;
	for (int i = 0; i < slots; i++) {
		uint32_t ofs = (uint32_t)(sizeof(hdr) + (size_t)i * sizeof(MailRecord));
		size_t got = 0;
		if (!_backend->readFile("mail.dat", ofs, &tmp, sizeof(tmp), &got) || got != sizeof(tmp)) {
			return 0;
		}
		if (!tmp.valid) {
			if (free_slot < 0) free_slot = i;
			continue;
		}
		if (tmp.unread) {
			if (memcmp(tmp.from_pub, from_pub, PUBKEY_LEN) == 0) unread_from_sender++;
		} else if (tmp.id < oldest_read_id) {
			oldest_read_id = tmp.id;
			oldest_read_slot = i;
		}
	}

	if (unread_from_sender >= MAIL_UNREAD_PER_SENDER) {
		e = MailError::Quota;
		return 0;
	}
	int target_slot = free_slot;
	if (target_slot < 0 && slots < MAX_MAIL) {
		target_slot = slots;
		hdr.count = (uint16_t)(slots + 1);
	}
	if (target_slot < 0) target_slot = oldest_read_slot;
	if (target_slot < 0) {
		e = MailError::Full;
		return 0;
	}

	uint32_t id = hdr.next_id ? hdr.next_id : 1;
	hdr.next_id = id + 1;

	MailRecord rec;
	rec.clear();
	rec.valid = 1;
	rec.unread = 1;
	rec.id = id;
	rec.timestamp = now;
	memcpy(rec.from_pub, from_pub, PUBKEY_LEN);
	memcpy(rec.to_pub, to_pub, PUBKEY_LEN);
	safeCopy(rec.from_name, sizeof(rec.from_name), from_name ? from_name : "anon");
	safeCopy(rec.text, sizeof(rec.text), text);

	uint32_t ofs = (uint32_t)(sizeof(hdr) + (size_t)target_slot * sizeof(MailRecord));
	if (!_backend->writeFileAt("mail.dat", ofs, &rec, sizeof(rec)) ||
	    !_backend->writeFileAt("mail.dat", 0, &hdr, sizeof(hdr))) {
		return 0;
	}
	_next_mail_id = hdr.next_id;
	e = MailError::None;
	return id;
}

uint16_t BbsStore::countUnreadMail(const uint8_t* to_pub)
{
	if (!to_pub || !_backend) return 0;
	FileHeader hdr{};
	if (!ensureMailHeader(hdr)) return 0;
	int slots = (hdr.count < MAX_MAIL) ? (int)hdr.count : MAX_MAIL;
	uint16_t cnt = 0;
	MailRecord tmp;
	for (int i = 0; i < slots; i++) {
		uint32_t ofs = (uint32_t)(sizeof(hdr) + (size_t)i * sizeof(MailRecord));
		size_t got = 0;
		if (_backend->readFile("mail.dat", ofs, &tmp, sizeof(tmp), &got) &&
		    got == sizeof(tmp) && tmp.valid && tmp.unread &&
		    memcmp(tmp.to_pub, to_pub, PUBKEY_LEN) == 0) {
			cnt++;
		}
	}
	return cnt;
}

int BbsStore::listInboxPage(const uint8_t* to_pub, int page, int per_page, MailRecord* out_mail,
			    int& total_mail, int& total_pages)
{
	total_mail = 0;
	total_pages = 1;
	if (!to_pub || per_page <= 0 || !_backend) return 0;
	FileHeader hdr{};
	if (!ensureMailHeader(hdr)) return 0;

	struct Key {
		uint16_t slot;
		uint32_t id;
	};
	Key keys[MAX_MAIL];
	int count = 0;
	int slots = (hdr.count < MAX_MAIL) ? (int)hdr.count : MAX_MAIL;
	MailRecord tmp;
	for (int i = 0; i < slots; i++) {
		uint32_t ofs = (uint32_t)(sizeof(hdr) + (size_t)i * sizeof(MailRecord));
		size_t got = 0;
		if (_backend->readFile("mail.dat", ofs, &tmp, sizeof(tmp), &got) &&
		    got == sizeof(tmp) && tmp.valid &&
		    memcmp(tmp.to_pub, to_pub, PUBKEY_LEN) == 0) {
			keys[count++] = Key{(uint16_t)i, tmp.id};
		}
	}

	for (int i = 1; i < count; i++) {
		Key k = keys[i];
		int j = i - 1;
		while (j >= 0 && keys[j].id < k.id) {
			keys[j + 1] = keys[j];
			j--;
		}
		keys[j + 1] = k;
	}

	total_mail = count;
	total_pages = (count == 0) ? 1 : ((count + per_page - 1) / per_page);
	if (page < 1) page = 1;
	if (page > total_pages) page = total_pages;

	int start = (page - 1) * per_page;
	int out_n = 0;
	for (int i = start; i < count && out_n < per_page; i++) {
		uint32_t ofs = (uint32_t)(sizeof(hdr) + (size_t)keys[i].slot * sizeof(MailRecord));
		size_t got = 0;
		if (_backend->readFile("mail.dat", ofs, &out_mail[out_n], sizeof(MailRecord), &got) &&
		    got == sizeof(MailRecord)) {
			out_n++;
		}
	}
	return out_n;
}

bool BbsStore::readMail(const uint8_t* to_pub, uint32_t mail_id, MailRecord& out)
{
	if (!to_pub || !_backend) return false;
	FileHeader hdr{};
	if (!ensureMailHeader(hdr)) return false;
	int slots = (hdr.count < MAX_MAIL) ? (int)hdr.count : MAX_MAIL;
	for (int i = 0; i < slots; i++) {
		uint32_t ofs = (uint32_t)(sizeof(hdr) + (size_t)i * sizeof(MailRecord));
		size_t got = 0;
		if (_backend->readFile("mail.dat", ofs, &out, sizeof(out), &got) &&
		    got == sizeof(out) && out.valid && out.id == mail_id &&
		    memcmp(out.to_pub, to_pub, PUBKEY_LEN) == 0) {
			if (out.unread) {
				out.unread = 0;
				_backend->writeFileAt("mail.dat", ofs, &out, sizeof(out));
			}
			return true;
		}
	}
	return false;
}

bool BbsStore::deleteMail(const uint8_t* to_pub, uint32_t mail_id)
{
	if (!to_pub || !_backend) return false;
	FileHeader hdr{};
	if (!ensureMailHeader(hdr)) return false;
	int slots = (hdr.count < MAX_MAIL) ? (int)hdr.count : MAX_MAIL;
	MailRecord tmp;
	for (int i = 0; i < slots; i++) {
		uint32_t ofs = (uint32_t)(sizeof(hdr) + (size_t)i * sizeof(MailRecord));
		size_t got = 0;
		if (_backend->readFile("mail.dat", ofs, &tmp, sizeof(tmp), &got) &&
		    got == sizeof(tmp) && tmp.valid && tmp.id == mail_id &&
		    memcmp(tmp.to_pub, to_pub, PUBKEY_LEN) == 0) {
			tmp.clear();
			return _backend->writeFileAt("mail.dat", ofs, &tmp, sizeof(tmp));
		}
	}
	return false;
}

/* ── Wall ───────────────────────────────────────────────────────────── */

uint32_t BbsStore::addWall(const uint8_t* author_pub, const char* author_name,
			   const char* text, uint32_t now)
{
	if (!author_pub || !text || !text[0] || !_backend) return 0;
	int slot = -1;
	uint32_t oldest_id = 0xFFFFFFFFu;
	int oldest_slot = 0;
	for (int i = 0; i < MAX_WALL; i++) {
		if (!_wall[i].valid) {
			slot = i;
			break;
		}
		if (_wall[i].id < oldest_id) {
			oldest_id = _wall[i].id;
			oldest_slot = i;
		}
	}
	if (slot < 0) slot = oldest_slot;

	const WallEntry previous = _wall[slot];
	uint32_t id = _next_wall_id++;
	_wall[slot].clear();
	_wall[slot].valid = 1;
	_wall[slot].id = id;
	_wall[slot].timestamp = now;
	memcpy(_wall[slot].author_pub, author_pub, PUBKEY_LEN);
	safeCopy(_wall[slot].author_name, sizeof(_wall[slot].author_name), author_name ? author_name : "anon");
	safeCopy(_wall[slot].text, sizeof(_wall[slot].text), text);
	if (!saveWall()) {
		_wall[slot] = previous;
		_next_wall_id = id;
		return 0;
	}
	return id;
}

int BbsStore::listWallPage(int page, int per_page, WallEntry* out_entries,
			   int& total_entries, int& total_pages) const
{
	if (per_page <= 0) per_page = 1;
	int indices[MAX_WALL];
	int count = 0;
	for (int i = 0; i < MAX_WALL; i++) {
		if (_wall[i].valid) indices[count++] = i;
	}
	for (int i = 1; i < count; i++) {
		int k = indices[i];
		int j = i - 1;
		while (j >= 0 && _wall[indices[j]].id < _wall[k].id) {
			indices[j + 1] = indices[j];
			j--;
		}
		indices[j + 1] = k;
	}
	total_entries = count;
	total_pages = (count == 0) ? 1 : ((count + per_page - 1) / per_page);
	if (page < 1) page = 1;
	if (page > total_pages) page = total_pages;
	int start = (page - 1) * per_page;
	int out_n = 0;
	for (int i = start; i < count && out_n < per_page; i++) {
		out_entries[out_n++] = _wall[indices[i]];
	}
	return out_n;
}

/* ── Polls ──────────────────────────────────────────────────────────── */

uint32_t BbsStore::createPoll(const char* question, const char* const* options,
			      uint8_t option_count, uint32_t now)
{
	if (!question || !question[0] || !options || option_count < 2 ||
	    option_count > POLL_MAX_OPTIONS || !_backend) {
		return 0;
	}
	int slot = -1;
	uint32_t oldest_id = 0xFFFFFFFFu;
	int oldest_slot = 0;
	for (int i = 0; i < MAX_POLLS; i++) {
		if (!_polls[i].valid) {
			slot = i;
			break;
		}
		if (_polls[i].id < oldest_id) {
			oldest_id = _polls[i].id;
			oldest_slot = i;
		}
	}
	if (slot < 0) slot = oldest_slot;

	uint32_t id = _next_poll_id++;
	PollRecord& p = _polls[slot];
	const PollRecord previous = p;
	p.clear();
	p.valid = 1;
	p.id = id;
	p.timestamp = now;
	p.option_count = option_count;
	safeCopy(p.question, sizeof(p.question), question);
	for (uint8_t i = 0; i < option_count; i++) {
		safeCopy(p.options[i].label, sizeof(p.options[i].label), options[i]);
	}
	if (!savePolls()) {
		p = previous;
		_next_poll_id = id;
		return 0;
	}
	return id;
}

int BbsStore::pollCount() const
{
	int count = 0;
	for (int i = 0; i < MAX_POLLS; i++) {
		if (_polls[i].valid) count++;
	}
	return count;
}

const PollRecord* BbsStore::latestPoll() const
{
	const PollRecord* latest = nullptr;
	for (int i = 0; i < MAX_POLLS; i++) {
		if (_polls[i].valid && (!latest || _polls[i].id > latest->id)) latest = &_polls[i];
	}
	return latest;
}

int BbsStore::votePoll(uint32_t poll_id, uint8_t option_1based, const uint8_t* voter_pub)
{
	if (!voter_pub) return -1;
	for (int i = 0; i < MAX_POLLS; i++) {
		if (!_polls[i].valid || _polls[i].id != poll_id) continue;
		PollRecord& p = _polls[i];
		if (p.closed) return -2;
		if (option_1based < 1 || option_1based > p.option_count) return -1;

		uint32_t h = pubkeyHash32(voter_pub);
		for (uint8_t v = 0; v < p.voter_count; v++) {
			if (p.voter_hashes[v] == h) {
				return -2;
			}
		}
		if (p.voter_count >= POLL_MAX_VOTERS) return -3;
		const PollRecord previous = p;
		p.options[option_1based - 1].votes++;
		p.voter_hashes[p.voter_count++] = h;
		if (!savePolls()) {
			p = previous;
			return -4;
		}
		return 0;
	}
	return -1;
}

/* ── Bulletins ──────────────────────────────────────────────────────── */

bool BbsStore::setBulletin(const char* key, const char* title, const char* body, uint32_t now)
{
	if (!key || !key[0] || !title || !body || !_backend) return false;
	int slot = -1;
	uint8_t max_id = 0;
	for (int i = 0; i < MAX_BULLETINS; i++) {
		if (_bulletins[i].valid) {
			if (ciCompare(_bulletins[i].key, key) == 0) {
				slot = i;
				break;
			}
			if (_bulletins[i].id > max_id) max_id = _bulletins[i].id;
		} else if (slot < 0) {
			slot = i;
		}
	}
	if (slot < 0) return false;

	BulletinRecord& b = _bulletins[slot];
	const BulletinRecord previous = b;
	if (!b.valid) {
		b.clear();
		b.valid = 1;
		b.id = (uint8_t)(max_id + 1);
	}
	b.updated_at = now;
	safeCopy(b.key, sizeof(b.key), key);
	safeCopy(b.title, sizeof(b.title), title);
	safeCopy(b.body, sizeof(b.body), body);
	if (!saveBulletins()) {
		b = previous;
		return false;
	}
	return true;
}

int BbsStore::bulletinCount() const
{
	int count = 0;
	for (int i = 0; i < MAX_BULLETINS; i++) {
		if (_bulletins[i].valid) count++;
	}
	return count;
}

const BulletinRecord* BbsStore::bulletinAt(int index) const
{
	for (int i = 0; i < MAX_BULLETINS; i++) {
		if (_bulletins[i].valid && index-- == 0) return &_bulletins[i];
	}
	return nullptr;
}

const BulletinRecord* BbsStore::getBulletin(uint8_t id_or_1based) const
{
	int ordinal = 0;
	for (int i = 0; i < MAX_BULLETINS; i++) {
		if (_bulletins[i].valid) {
			ordinal++;
			if (_bulletins[i].id == id_or_1based || ordinal == id_or_1based) {
				return &_bulletins[i];
			}
		}
	}
	return nullptr;
}

const BulletinRecord* BbsStore::getBulletinByKey(const char* key) const
{
	if (!key || !key[0]) return nullptr;
	for (int i = 0; i < MAX_BULLETINS; i++) {
		if (_bulletins[i].valid && ciCompare(_bulletins[i].key, key) == 0) {
			return &_bulletins[i];
		}
	}
	return nullptr;
}

/* ── Stats ──────────────────────────────────────────────────────────── */

void BbsStore::getStats(BbsStats& out) const
{
	memset(&out, 0, sizeof(out));
	out.users = (uint16_t)countUsers();
	for (int i = 0; i < MAX_BOARDS; i++) {
		if (_boards[i].valid) {
			out.boards++;
			out.posts += _boards[i].post_count;
		}
	}
	for (int i = 0; i < MAX_WALL; i++) {
		if (_wall[i].valid) out.wall++;
	}
	for (int i = 0; i < MAX_POLLS; i++) {
		if (_polls[i].valid) out.polls++;
	}
	for (int i = 0; i < MAX_BULLETINS; i++) {
		if (_bulletins[i].valid) out.bulletins++;
	}
	if (_backend) {
		FileHeader hdr{};
		size_t n = 0;
		if (_backend->readFile("mail.dat", 0, &hdr, sizeof(hdr), &n) && n == sizeof(hdr) &&
		    headerValid(hdr, sizeof(MailRecord))) {
			int slots = (hdr.count < MAX_MAIL) ? (int)hdr.count : MAX_MAIL;
			MailRecord tmp;
			for (int i = 0; i < slots; i++) {
				uint32_t ofs = (uint32_t)(sizeof(hdr) + (size_t)i * sizeof(MailRecord));
				size_t got = 0;
				if (_backend->readFile("mail.dat", ofs, &tmp, sizeof(tmp), &got) &&
				    got == sizeof(tmp) && tmp.valid) {
					out.mail++;
				}
			}
		}
		_backend->getUsage(out.fs_used_bytes, out.fs_total_bytes);
	}
}

}  // namespace bbs
