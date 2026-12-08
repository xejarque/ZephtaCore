#include "test.h"
#include <MeshTimeSync.h>

TEST(timesync_shift_stamp, "ZTC-SYNC-001", "A clock step moves set stamps, keeps 0 unset and never yields 0") {
	CHECK(shiftWallStamp(0, 1000) == 0);
	CHECK(shiftWallStamp(1700000000, 60000000) == 1760000000u);
	CHECK(shiftWallStamp(100, -100) == 1);
	CHECK(shiftWallStamp(100, -500) == 1);
	CHECK(shiftWallStamp(0xFFFFFFF0u, 0) == 0xFFFFFFF0u);
}
