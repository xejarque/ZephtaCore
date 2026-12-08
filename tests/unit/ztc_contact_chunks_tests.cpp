#include "test.h"
#include "ContactChunks.h"

#include <map>
#include <string>
#include <vector>

namespace {

using Bytes = std::vector<uint8_t>;

class MemFs {
public:
	std::map<std::string, Bytes> files;
	std::vector<std::string> writes;
	int fail_write_at = -1;  /* open_write number that fails, -1 none */
	std::string unreadable;  /* this file's reads return an error */

	bool exists(const char *p) { return files.count(p) != 0; }
	bool remove(const char *p) { files.erase(p); return true; }
	bool open_read(const char *p)
	{
		if (!exists(p)) return false;
		_r = files[p];
		_rpos = 0;
		_rfail = unreadable == p;
		return true;
	}
	long read(uint8_t *buf, size_t len)
	{
		if (_rfail) return -5;
		size_t n = std::min(len, _r.size() - _rpos);
		std::copy(_r.begin() + _rpos, _r.begin() + _rpos + n, buf);
		_rpos += n;
		return (long)n;
	}
	void close_read() {}
	bool open_write(const char *p)
	{
		_fail = fail_write_at == (int)writes.size();
		writes.push_back(p);
		_wpath = p;
		_w = exists(p) ? files[p] : Bytes();
		_wpos = 0;
		return true;
	}
	bool write(const uint8_t *buf, size_t len)
	{
		if (_wpos + len > _w.size()) _w.resize(_wpos + len);
		std::copy(buf, buf + len, _w.begin() + _wpos);
		_wpos += len;
		return true;
	}
	bool close_write(bool commit, size_t len)
	{
		if (_fail) return false;  /* not synced: the file stays as it was */
		if (!commit) return true;
		_w.resize(len);
		files[_wpath] = _w;
		return true;
	}

private:
	Bytes _r, _w;
	size_t _rpos = 0, _wpos = 0;
	std::string _wpath;
	bool _fail = false;
	bool _rfail = false;
};

Bytes record(uint32_t id)
{
	Bytes r(CONTACT_REC_SZ, 0);
	for (size_t i = 0; i < r.size(); i++) r[i] = (uint8_t)(id * 7 + i);
	r[0] = (uint8_t)id;
	r[1] = (uint8_t)(id >> 8);
	return r;
}

/* A host whose contacts are ids; id 0 stands for an anon contact that is not persisted. */
struct Host {
	std::vector<uint32_t> ids;
	auto next()
	{
		return [this](uint32_t *cursor, uint8_t *rec) {
			while (*cursor < ids.size()) {
				uint32_t id = ids[(*cursor)++];
				if (id != 0) {
					Bytes r = record(id);
					std::copy(r.begin(), r.end(), rec);
					return true;
				}
			}
			return false;
		};
	}
};

std::vector<uint32_t> range(uint32_t from, uint32_t n)
{
	std::vector<uint32_t> v;
	for (uint32_t i = 0; i < n; i++) v.push_back(from + i);
	return v;
}

std::vector<uint32_t> load(MemFs &fs, uint32_t accept = UINT32_MAX, bool *failed = nullptr)
{
	std::vector<uint32_t> got;
	bool f = false;
	auto on = [&](const uint8_t *rec) {
		if (got.size() >= accept) return false;
		got.push_back(rec[0] | (rec[1] << 8));
		return true;
	};
	contact_chunks_load(fs, "/lfs/contacts3", on, failed ? failed : &f);
	return got;
}

bool save(MemFs &fs, Host &h, uint32_t *rewritten = nullptr)
{
	uint32_t saved, rw;
	bool ok = contact_chunks_save(fs, "/lfs/contacts3", h.next(), &saved, &rw);
	if (rewritten) *rewritten = rw;
	return ok;
}

Bytes flat_records(const std::vector<uint32_t> &ids)
{
	Bytes f;
	for (uint32_t id : ids) {
		Bytes r = record(id);
		f.insert(f.end(), r.begin(), r.end());
	}
	return f;
}

}  // namespace

std::string chunk(uint32_t i) { return "/lfs/contacts3." + std::to_string(i); }

TEST(cchunk_layout, "ZTC-CCHUNK-001", "Contacts go to <base>.0.. in chunks of 26 records (one 4 KB block), in order, anon contacts skipped") {
	CHECK(CONTACT_CHUNK_RECS * CONTACT_REC_SZ <= 4096);
	MemFs fs;
	Host h;
	h.ids = range(1, 60);
	h.ids.insert(h.ids.begin() + 10, 0);
	CHECK(save(fs, h));
	CHECK(fs.files.size() == 3);
	CHECK(fs.files[chunk(0)].size() == 26 * CONTACT_REC_SZ);
	CHECK(fs.files[chunk(1)].size() == 26 * CONTACT_REC_SZ);
	CHECK(fs.files[chunk(2)].size() == 8 * CONTACT_REC_SZ);
	CHECK(fs.files[chunk(0)] == flat_records(range(1, 26)));
	CHECK(load(fs) == range(1, 60));
}

TEST(cchunk_only_changed, "ZTC-CCHUNK-002", "A save rewrites only the chunks whose bytes changed") {
	MemFs fs;
	Host h;
	h.ids = range(1, 100);
	CHECK(save(fs, h));
	fs.writes.clear();
	uint32_t rw;
	CHECK(save(fs, h, &rw));
	CHECK(rw == 0 && fs.writes.empty());
	h.ids[30] = 999;  /* chunk 1 */
	CHECK(save(fs, h, &rw));
	CHECK(rw == 1 && fs.writes.size() == 1 && fs.writes[0] == chunk(1));
	h.ids.push_back(1000);  /* last chunk grows */
	fs.writes.clear();
	CHECK(save(fs, h, &rw));
	CHECK(rw == 1 && fs.writes[0] == chunk(3));
	h.ids.erase(h.ids.begin() + 60);  /* chunk 2 and later shift */
	fs.writes.clear();
	CHECK(save(fs, h, &rw));
	CHECK(rw == 2 && fs.writes[0] == chunk(2) && fs.writes[1] == chunk(3));
	CHECK(load(fs).size() == 100);
}

TEST(cchunk_shrink, "ZTC-CCHUNK-003", "A shrink removes the chunks past the last one used; no contacts removes them all") {
	MemFs fs;
	Host h;
	h.ids = range(1, 100);
	CHECK(save(fs, h));
	h.ids = range(1, 52);  /* exactly two full chunks */
	CHECK(save(fs, h));
	CHECK(fs.files.size() == 2 && !fs.exists(chunk(2).c_str()) && !fs.exists(chunk(3).c_str()));
	CHECK(load(fs) == range(1, 52));
	h.ids.clear();
	CHECK(save(fs, h));
	CHECK(fs.files.empty());
	CHECK(load(fs).empty());
}

TEST(cchunk_failed_write, "ZTC-CCHUNK-004", "A chunk write that fails reports the save failed and leaves that chunk as it was") {
	MemFs fs;
	Host h;
	h.ids = range(1, 60);
	CHECK(save(fs, h));
	h.ids[30] = 999;
	fs.fail_write_at = (int)fs.writes.size();
	CHECK(!save(fs, h));
	CHECK(load(fs) == range(1, 60));
	fs.fail_write_at = -1;
	CHECK(save(fs, h));
	CHECK(load(fs) == h.ids);
}

TEST(cchunk_legacy_ignored, "ZTC-CCHUNK-005", "The single contacts3 file is not read") {
	MemFs fs;
	fs.files["/lfs/contacts3"] = flat_records(range(1, 60));
	CHECK(load(fs).empty());
}

TEST(cchunk_round_trip, "ZTC-CCHUNK-006", "Chunks give the records' bytes in order; a full host stops the load there") {
	MemFs fs;
	Host h;
	h.ids = range(1, 510);
	CHECK(save(fs, h));
	CHECK(fs.files.size() == 20);
	std::vector<Bytes> got;
	bool failed = false;
	contact_chunks_load(fs, "/lfs/contacts3", [&got](const uint8_t *rec) {
		got.emplace_back(rec, rec + CONTACT_REC_SZ);
		return true;
	}, &failed);
	CHECK(!failed);
	Bytes flat;
	for (auto &r : got) flat.insert(flat.end(), r.begin(), r.end());
	CHECK(flat == flat_records(h.ids));
	CHECK(load(fs, 100) == range(1, 100));
}

TEST(cchunk_read_error, "ZTC-CCHUNK-007", "A chunk that cannot be read is reported and the load stops there") {
	MemFs fs;
	Host h;
	h.ids = range(1, 60);
	CHECK(save(fs, h));
	fs.unreadable = chunk(1);
	bool failed = false;
	CHECK(load(fs, UINT32_MAX, &failed) == range(1, 26));
	CHECK(failed);
}
