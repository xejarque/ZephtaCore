#include "test.h"
#include <cerrno>
#include <cstdint>
#include <cstring>

#undef CONFIG_ZEPHTACORE_MESHTASTIC
#undef LOG_WRN
#undef LOG_DBG
#undef LOG_INF
#define LOG_WRN(...) ((void)0)
#define LOG_DBG(...) ((void)0)
#define LOG_INF(...) ((void)0)
#undef LOG_ERR
#define LOG_ERR(...) ((void)0)
#undef MIN
#undef CLAMP
#undef ARG_UNUSED
#define MIN(a, b) ((a) < (b) ? (a) : (b))
#define CLAMP(v, lo, hi) ((v) < (lo) ? (lo) : (v) > (hi) ? (hi) : (v))
#define ARG_UNUSED(x) ((void)(x))
#define k_mutex_lock(lock, wait) ((void)(lock))
#define k_mutex_unlock(lock) ((void)(lock))
#define lora_radio_zc_rx_reset(dev) ((void)(dev))
#define CHECK_CMD(ctx, name) ((void)(ctx))

namespace {

enum lora_radio_op { LORA_RADIO_OP_NONE, LORA_RADIO_OP_CAD, LORA_RADIO_OP_TX, LORA_RADIO_OP_RX, LORA_RADIO_OP_RX_DUTY_CYCLE };
struct Common { int lock; lora_radio_op op; };

namespace lr11 {
enum { LR11XX_STATUS_OK, LR11XX_HAL_STATUS_OK = 0, LR11XX_SYSTEM_STANDBY_CFG_RC, LR11XX_SYSTEM_CHIP_MODE_RX,
	LR11XX_RADIO_RX_DUTY_CYCLE_MODE_RX };
enum { LR11XX_SYSTEM_IRQ_RX_DONE = 1, LR11XX_SYSTEM_IRQ_CRC_ERROR = 2, LR11XX_SYSTEM_IRQ_HEADER_ERROR = 4,
	LR11XX_SYSTEM_IRQ_ALL_MASK = 255 };
typedef int lr11xx_status_t;
typedef struct { int chip_mode; } lr11xx_system_stat2_t;
typedef struct { uint8_t pld_len_in_bytes, buffer_start_pointer; } lr11xx_radio_rx_buffer_status_t;
struct lr11xx_config {};
struct lr11xx_data {
	Common common;
	int hal_ctx, last_snr_x4;
	uint32_t last_irq_raw;
	bool rx_boost_enabled, rx_boost_applied, in_standby;
};
struct device { lr11xx_data *data; const lr11xx_config *config; };
int calls, fail_at, boost, rx_entries;
int bus() { return ++calls == fail_at; }
int lr11xx_radio_cfg_rx_boosted(void *, bool on) { if (bus()) return 1; boost = on; return 0; }
int lr11xx_rx_enter_standby(lr11xx_data *) { return 0; }
int lr11xx_apply_modem_config(lr11xx_data *, const lr11xx_config *, bool) { return 0; }
int lr11xx_radio_set_rx_with_timeout_in_rtc_step(void *, uint32_t) { rx_entries++; return 0; }
int lr11xx_radio_set_rx_duty_cycle_with_timings_in_rtc_step(void *, uint32_t, uint32_t, int) { rx_entries++; return 0; }
int lr11xx_system_get_status(void *, void *, lr11xx_system_stat2_t *s2, void *) { s2->chip_mode = LR11XX_SYSTEM_CHIP_MODE_RX; return 0; }
int lr11xx_system_set_standby(void *, int) { return 0; }
int lr11xx_standby(lr11xx_data *) { return 0; }
int lr11xx_system_clear_irq_status(void *, uint32_t) { return 0; }
int lr11xx_regmem_clear_rxbuffer(void *) { return 0; }
bool lr11xx_rx_header_lacks_crc(lr11xx_data *) { return false; }
int lr11xx_radio_get_rx_buffer_status(void *, lr11xx_radio_rx_buffer_status_t *s) { if (bus()) return 1; *s = {3, 0}; return 0; }
int lr11xx_hal_read(void *, const uint8_t *, int, uint8_t *raw, int) { if (bus()) return 3; raw[0] = 100; raw[1] = 40; return 0; }
int lr11xx_regmem_read_buffer8(void *, uint8_t *buf, uint8_t, int len) { if (bus()) return 1; memset(buf, 0xA5, len); return 0; }
static int lr11xx_rx_start(const struct device *dev, bool continuous);
void lora_radio_rx_restart(const struct device *dev) { lr11xx_rx_start(dev, true); }
#include "ztc_lr11_rx.inc"
} // namespace lr11

namespace lr20 {
typedef int lr20xx_status_t;
enum { LR20XX_STATUS_OK, LR20XX_SYSTEM_STANDBY_MODE_RC, LR20XX_RADIO_COMMON_RX_PATH_BOOST_MODE_NONE,
	LR20XX_RADIO_COMMON_RX_PATH_BOOST_MODE_7 };
enum { LR20XX_SYSTEM_IRQ_RX_DONE = 1, LR20XX_SYSTEM_IRQ_CRC_ERROR = 2, LR20XX_SYSTEM_IRQ_LORA_HEADER_ERROR = 4,
	LR20XX_SYSTEM_IRQ_ALL_MASK = 255 };
typedef struct { int rssi_pkt_in_dbm; uint8_t snr_pkt_raw; int freq_offset_hz; } lr20xx_radio_lora_packet_status_t;
struct lr20xx_data {
	Common common;
	int hal_ctx, last_snr_x4;
	struct { uint32_t frequency; bool public_network; } modem_cfg;
	uint8_t rx_sync_word, tx_sync_word;
	bool rx_boost_enabled, rx_boost_applied;
};
struct device { lr20xx_data *data; };
int calls, fail_at, boost, fifo_clears;
int bus() { return ++calls == fail_at; }
int lr20xx_status(int st) { return st ? -EIO : 0; }
int lr20xx_rx_path_for(uint32_t freq) { return freq >= 1500000000u; }
int lr20xx_radio_common_set_rx_path(void *, int, int mode) { if (bus()) return 1; boost = mode == LR20XX_RADIO_COMMON_RX_PATH_BOOST_MODE_7; return 0; }
int lr20xx_system_clear_irq_status(void *, uint32_t) { return 0; }
int lr20xx_system_set_standby_mode(void *, int) { return 0; }
int lr20xx_standby(lr20xx_data *) { return 0; }
int lr20xx_radio_lora_set_syncword(void *, uint8_t) { return 0; }
void lr20xx_apply_side_detectors(lr20xx_data *, bool) {}
void lr20xx_set_pkt_params(lr20xx_data *, int, bool) {}
void lora_radio_rx_restart(const struct device *) {}
bool lr20xx_rx_header_lacks_crc(lr20xx_data *) { return false; }
int lr20xx_radio_fifo_clear_rx(void *) { fifo_clears++; return 0; }
void lr20xx_track_freq_offset(lr20xx_data *, int) {}
int lr20xx_radio_common_get_rx_packet_length(void *, uint16_t *len) { *len = 3; return bus(); }
int lr20xx_radio_lora_get_packet_status(void *, lr20xx_radio_lora_packet_status_t *s) { if (bus()) return 1; *s = {-50, 40, 0}; return 0; }
int lr20xx_radio_fifo_read_rx(void *, uint8_t *buf, uint16_t len) { if (bus()) return 1; memset(buf, 0xA5, len); return 0; }
#include "ztc_lr20_rx.inc"
} // namespace lr20

namespace sx {
struct sx126x_data { Common common; bool rx_boost_enabled; };
struct device { sx126x_data *data; };
int writes;
int sx126x_set_rx_gain(const struct device *, bool) { return ++writes; }
#include "ztc_sx_boost.inc"
} // namespace sx

struct LoRaRadio {
	struct { void (*set_rx_boost)(bool); } _ops;
	bool _rx_boost_enabled;
	long _in_recv_mode;
	int told;
	long atomic_get(const long *v) { return *v; }
	void hwSetRxBoost(bool on) { told = on; }
	bool setRxBoost(bool enable);
};
#include "ztc_adapter_boost.inc"

} // namespace

TEST(boost_adapter, "ZTC-LRRX-001", "RX boost changed while transmitting reaches the driver") {
	LoRaRadio r = {{[](bool) {}}, true, 0, -1};
	CHECK(r.setRxBoost(false) && r.told == 0);
	r._in_recv_mode = 1;
	CHECK(r.setRxBoost(true) && r.told == 1);
	r._ops.set_rx_boost = nullptr;
	r.told = -1;
	CHECK(!r.setRxBoost(true) && r.told == -1);
}

TEST(boost_lr11xx, "ZTC-LRRX-002", "LR11xx: RX boost changed outside a reception, off included, is written once at the next RX entry") {
	using namespace lr11;
	const lr11xx_config cfg;
	for (bool duty : {false, true}) {
		for (bool on : {false, true}) {
			lr11xx_data d = {};
			const struct device dev = {&d, &cfg};
			auto enter = [&] { return duty ? lr11xx_rx_duty_cycle_start(&dev, 1000, 1000) : lr11xx_rx_start(&dev, true); };
			d.rx_boost_enabled = d.rx_boost_applied = !on;  // the chip holds the other value
			boost = !on;
			fail_at = calls = 0;
			d.common.op = LORA_RADIO_OP_CAD;
			lr11xx_set_rx_boost(&dev, on);
			CHECK(boost == !on && calls == 0);
			d.common.op = duty ? LORA_RADIO_OP_RX_DUTY_CYCLE : LORA_RADIO_OP_RX;
			fail_at = 1;  /* the write fails: said, and written at the next entry */
			CHECK(enter() == -EIO && boost == !on);
			CHECK(enter() == 0 && boost == on && calls == 2);
			CHECK(enter() == 0 && calls == 2);
			lr11xx_set_rx_boost(&dev, !on);  /* in a reception: at once */
			CHECK(boost == !on && calls == 3);
			CHECK(enter() == 0 && calls == 3);
		}
	}
}

TEST(boost_lr20xx, "ZTC-LRRX-003", "LR20xx: RX boost changed during a CAD is written when the reception resumes, once") {
	using namespace lr20;
	for (bool on : {false, true}) {
		lr20xx_data d = {};
		const struct device dev = {&d};
		d.rx_boost_enabled = !on;
		d.rx_boost_applied = true;
		boost = !on;
		fail_at = calls = 0;
		d.common.op = LORA_RADIO_OP_CAD;
		lr20xx_set_rx_boost(&dev, on);
		CHECK(boost == !on && calls == 0);
		d.common.op = LORA_RADIO_OP_RX;
		CHECK(lr20xx_rx_rearm_prep(&dev, false) == 0 && boost == on && calls == 1);
		CHECK(lr20xx_rx_rearm_prep(&dev, false) == 0 && calls == 1);
		lr20xx_set_rx_boost(&dev, !on);
		CHECK(boost == !on && calls == 2);
	}
}

TEST(read_lr11xx, "ZTC-LRRX-005", "LR11xx: a packet whose length, status or content could not be read is an error, not a packet") {
	using namespace lr11;
	const lr11xx_config cfg;
	for (int fail = 0; fail <= 3; fail++) {
		lr11xx_data d = {};
		const struct device dev = {&d, &cfg};
		uint8_t buf[8] = {};
		int16_t rssi = 7;
		int8_t snr = 7;
		d.last_snr_x4 = 7;
		calls = 0;
		fail_at = fail;
		const int len = lr11xx_rx_read(&dev, LR11XX_SYSTEM_IRQ_RX_DONE, buf, sizeof(buf), &rssi, &snr);
		CHECK(d.in_standby);
		if (fail == 0) {
			CHECK(len == 3 && buf[2] == 0xA5 && rssi == -50 && snr == 10 && d.last_snr_x4 == 40);
		} else {
			CHECK(len == -EIO && rssi == 7 && snr == 7 && d.last_snr_x4 == 7);
		}
	}
}

TEST(read_lr20xx, "ZTC-LRRX-006", "LR20xx: a packet whose length, status or content could not be read is an error, and the FIFO is emptied") {
	using namespace lr20;
	for (int fail = 0; fail <= 3; fail++) {
		lr20xx_data d = {};
		const struct device dev = {&d};
		uint8_t buf[8] = {};
		int16_t rssi = 7;
		int8_t snr = 7;
		d.last_snr_x4 = 7;
		calls = fifo_clears = 0;
		fail_at = fail;
		const int len = lr20xx_rx_read(&dev, LR20XX_SYSTEM_IRQ_RX_DONE, buf, sizeof(buf), &rssi, &snr);
		if (fail == 0) {
			CHECK(len == 3 && buf[2] == 0xA5 && rssi == -50 && snr == 10 && d.last_snr_x4 == 40 && fifo_clears == 0);
		} else {
			CHECK(len == -EIO && rssi == 7 && snr == 7 && d.last_snr_x4 == 7 && fifo_clears == 1);
		}
	}
}

TEST(boost_sx126x, "ZTC-LRRX-004", "SX126x: RX boost touches the chip in a reception only, and is kept for the RX entry that writes it") {
	using namespace sx;
	for (lora_radio_op op : {LORA_RADIO_OP_NONE, LORA_RADIO_OP_CAD, LORA_RADIO_OP_TX, LORA_RADIO_OP_RX, LORA_RADIO_OP_RX_DUTY_CYCLE}) {
		sx126x_data d = {{0, op}, true};
		const struct device dev = {&d};
		writes = 0;
		sx126x_set_rx_boost(&dev, false);
		CHECK(!d.rx_boost_enabled && writes == (op >= LORA_RADIO_OP_RX));
	}
}
