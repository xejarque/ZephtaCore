/*
 * SPDX-License-Identifier: MIT
 * BbsText - parsing and field helpers shared by the BBS engine and the repeater CLI.
 */

#pragma once

#include <ctype.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

namespace bbs {

/* Decimal digits only, no sign or trailing text, no overflow. */
inline bool parseU32(const char* s, uint32_t& out)
{
	if (!s || !isdigit((unsigned char)*s)) return false;
	uint32_t v = 0;
	while (*s && isdigit((unsigned char)*s)) {
		uint32_t d = (uint32_t)(*s - '0');
		if (v > (0xFFFFFFFFu - d) / 10u) return false;
		v = v * 10u + d;
		s++;
	}
	if (*s != '\0') return false;
	out = v;
	return true;
}

/* Board and bulletin ids are 1..255; anything else names none. */
inline bool toId8(uint32_t v, uint8_t& out)
{
	if (v < 1 || v > 255) return false;
	out = (uint8_t)v;
	return true;
}

inline bool parseId8(const char* s, uint8_t& out)
{
	uint32_t v = 0;
	return parseU32(s, v) && toId8(v, out);
}

/* Copies at most cap-1 bytes of in without splitting a UTF-8 sequence; returns the length. */
inline size_t copyText(const char* in, char* out, size_t cap)
{
	if (!out || cap == 0) return 0;
	size_t n = in ? strlen(in) : 0;
	if (n > cap - 1) {
		n = cap - 1;
		while (n > 0 && ((uint8_t)in[n] & 0xC0) == 0x80) n--;
	}
	if (n > 0) memcpy(out, in, n);
	out[n] = '\0';
	return n;
}

/* copyText, with ':' '|' CR and LF turned into spaces so the text stays one B1 field. */
inline size_t copyField(const char* in, char* out, size_t cap)
{
	const size_t n = copyText(in, out, cap);
	for (size_t i = 0; i < n; i++) {
		if (out[i] == ':' || out[i] == '|' || out[i] == '\r' || out[i] == '\n') out[i] = ' ';
	}
	return n;
}

/* Appends an item snprintf wrote into a buffer of item_cap: whole, or not at all when
 * it was cut or does not fit in out. */
inline void appendItem(char* out, size_t cap, size_t& used, const char* item, int len, size_t item_cap)
{
	if (len <= 0 || (size_t)len >= item_cap || used + (size_t)len >= cap) return;
	memcpy(out + used, item, (size_t)len);
	used += (size_t)len;
}

}  // namespace bbs
