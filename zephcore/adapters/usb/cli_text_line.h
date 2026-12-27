/*
 * SPDX-License-Identifier: MIT
 * ZephtaCore: a text CLI line typed one byte at a time. A line that does not fit is marked, never cut:
 * a cut command could still be a valid one. Pure code, host tested.
 */

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

struct cli_text_line {
	uint16_t len;
	bool too_long;  /* until the line ends */
};

static inline void cli_text_line_reset(struct cli_text_line *l)
{
	l->len = 0;
	l->too_long = false;
}

/* True when c was stored, so it is echoed. */
static inline bool cli_text_line_add(struct cli_text_line *l, char *buf, size_t cap, char c)
{
	if (l->too_long || (size_t)l->len + 1 >= cap) {
		l->too_long = true;
		return false;
	}
	buf[l->len++] = c;
	return true;
}
