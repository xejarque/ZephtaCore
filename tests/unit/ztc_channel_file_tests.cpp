// ZTC: the companion's channels file (adapters/datastore/ChannelFile.h) on the pinned LittleFS.
#include "test.h"
#include "host_fs.h"
#include "ChannelFile.h"

#include <zephyr/fs/fs.h>

#include <cstring>
#include <vector>

namespace {

constexpr const char *PATH = "/lfs/channels2";

void writeChannels(uint8_t n, size_t extra = 0)
{
	fs_file_t f;
	uint8_t rec[CHANNEL_RECORD_SZ];
	fs_file_t_init(&f);
	CHECK(fs_open(&f, PATH, FS_O_CREATE | FS_O_WRITE) == 0);
	for (uint8_t i = 0; i < n; i++) {
		std::memset(rec, i + 1, sizeof(rec));
		CHECK(fs_write(&f, rec, sizeof(rec)) == (ssize_t)sizeof(rec));
	}
	CHECK(fs_write(&f, rec, extra) == (ssize_t)extra);
	CHECK(fs_close(&f) == 0);
}

bool load(std::vector<uint8_t> &ids, size_t room = 40)
{
	struct Ctx { std::vector<uint8_t> &ids; size_t room; } ctx{ids, room};
	ids.clear();
	return channel_file_load(PATH, [](void *c, const uint8_t *rec) {
		Ctx *x = static_cast<Ctx *>(c);
		if (x->ids.size() == x->room) return false;
		x->ids.push_back(rec[CHANNEL_RECORD_SZ - 1]);
		return true;
	}, &ctx);
}

}  // namespace

TEST(channel_file_read, "ZTC-CHFILE-001", "Channels are read in order; an absent file, a full table and a cut last record are not read errors") {
	std::vector<uint8_t> ids;
	host_fs_format();
	CHECK(load(ids) && ids.empty());
	writeChannels(3);
	CHECK(load(ids) && ids == std::vector<uint8_t>({1, 2, 3}));
	CHECK(load(ids, 2) && ids.size() == 2);
	writeChannels(3, 10);
	CHECK(load(ids) && ids.size() == 3);
}

TEST(channel_file_error, "ZTC-CHFILE-002", "A file that cannot be read to its end is an error, never a list that is empty or short") {
	std::vector<uint8_t> ids;
	host_fs_format();
	writeChannels(20);
	int failed = 0;
	for (long reads = 0; reads < 1000; reads++) {
		host_fs_remount();
		host_fs_fail_reads_after(reads);
		bool ok = load(ids);
		host_fs_fail_reads_after(-1);
		if (ok) {
			CHECK(ids.size() == 20);
			break;
		}
		failed++;
	}
	CHECK(failed > 3);                                                 // the stat, the open and the data
	host_fs_remount();
	CHECK(load(ids) && ids.size() == 20);
}
