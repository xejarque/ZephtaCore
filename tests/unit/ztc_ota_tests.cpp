// The upload handlers of adapters/ota/, run over the fakes of support/ztc_*_ota.c.
#include "test.h"
#include <bbs/OtaCompat.h>
#include <algorithm>
#include <cstring>
#include <string>
#include <vector>

extern "C" {
int ztc_ble_ota_chunk(size_t off, const uint8_t *data, size_t len, size_t size);
void ztc_ota_scan_begin(ztc_ota_scan_state *state) { ztc_ota_scan_init(state, 0x3c0000, "this_board"); }
}

namespace {
std::vector<uint8_t> image(const char *board, uint32_t slot0 = 0x3c0000) {
    std::vector<uint8_t> data(3000, 0x5a);
    ztc_ota_tag tag = {{'Z', 'T', 'C', 'O', 'T', 'A', '1', ':'},
                       {uint8_t(slot0), uint8_t(slot0 >> 8), uint8_t(slot0 >> 16), uint8_t(slot0 >> 24)}, {}};
    strcpy(tag.board, board);
    if (*board) memcpy(&data[1000], &tag, sizeof(tag));  // split between two chunks
    return data;
}

// The offset of the chunk that was refused, or the image size.
size_t ble_upload(const std::vector<uint8_t> &data) {
    for (size_t off = 0; off < data.size(); off += 512) {
        const int rc = ztc_ble_ota_chunk(off, &data[off], std::min<size_t>(512, data.size() - off), data.size());
        if (rc) {
            CHECK(rc == 3);  // MGMT_ERR_EINVAL
            return off;
        }
    }
    return data.size();
}
}

TEST(ble_ota_board, "ZTC-OTA-002", "BLE OTA refuses the image of another board or slot map, and takes its own and an untagged one") {
    CHECK(ble_upload(image("other_board")) == 1024);
    CHECK(ble_upload(image("this_board")) == 3000);  // a refusal does not outlive its upload
    CHECK(ble_upload(image("this_board", 0x200000)) == 1024);
    CHECK(ble_upload(image("")) == 3000);
}
