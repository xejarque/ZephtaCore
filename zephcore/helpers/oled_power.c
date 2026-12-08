/*
 * SPDX-License-Identifier: MIT
 * ZephCore - OLED display power management
 *
 * Sends I2C display-off command to SH1106/SSD1306 OLED to save power.
 * The Wio Tracker L1's SH1106 has no hardware power gate, so this is
 * the only way to prevent it from drawing ~20mA in standby.
 */

#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/devicetree.h>

#include <zephyr/logging/log.h>
LOG_MODULE_REGISTER(zephcore_oled_power, CONFIG_ZEPHCORE_BOARD_LOG_LEVEL);

#include "oled_power.h"

/* ZTC: bus and address from the devicetree panel node, never hardcoded 0x3D */
#if DT_HAS_COMPAT_STATUS_OKAY(sinowealth_sh1106)
#define OLED_NODE DT_COMPAT_GET_ANY_STATUS_OKAY(sinowealth_sh1106)
#elif DT_HAS_COMPAT_STATUS_OKAY(solomon_ssd1306)
#define OLED_NODE DT_COMPAT_GET_ANY_STATUS_OKAY(solomon_ssd1306)
#endif

#if defined(OLED_NODE) && IS_ENABLED(CONFIG_I2C) && DT_ON_BUS(OLED_NODE, i2c)

#include <zephyr/drivers/i2c.h>

static const struct i2c_dt_spec oled_bus = I2C_DT_SPEC_GET(OLED_NODE);

void oled_sleep(void)
{
	if (!device_is_ready(oled_bus.bus)) {
		return;
	}

	uint8_t cmd[] = {0x00, 0xAE};  /* Display OFF */
	int ret = i2c_write_dt(&oled_bus, cmd, sizeof(cmd));
	if (ret == 0) {
		LOG_INF("OLED display put to sleep (power saving)");
	} else {
		LOG_DBG("OLED sleep failed (ret=%d)", ret);
	}
}

#else

void oled_sleep(void) { }

#endif
