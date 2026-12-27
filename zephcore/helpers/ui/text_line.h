/*
 * SPDX-License-Identifier: MIT
 * ZephtaCore: lines added to a display text of fixed size. Pure code, host tested.
 */

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

/* Adds line to the text in out, on a line of its own. False when it does not fit: out is left as it was. */
static inline bool text_add_line(char *out, size_t cap, const char *line)
{
	size_t used = strlen(out);
	int n = snprintf(out + used, cap - used, "%s%s", used > 0 ? "\n" : "", line);

	if (n < 0 || (size_t)n >= cap - used) {
		out[used] = '\0';
		return false;
	}
	return true;
}
