/*
 * SPDX-License-Identifier: MIT
 * ZTC: The second BLE client's transport (ztc ADR 0056), with the reply it had
 * no room for. CompanionSerial's one held reply stops every client; held here,
 * it stops this client alone: none of its commands is read and it gets no
 * other frame until retry() sends the reply. Main thread only.
 */

#pragma once

#include <string.h>
#include <helpers/BaseSerialInterface.h>

class PrivateClientSerial : public BaseSerialInterface {
	BaseSerialInterface &_inner;
	uint16_t _held_len = 0;  /* 0 = nothing held */
	uint8_t _held[MAX_FRAME_SIZE];

public:
	explicit PrivateClientSerial(BaseSerialInterface &inner) : _inner(inner) {}

	void enable() override { _inner.enable(); }
	void disable() override { _inner.disable(); }
	bool isEnabled() const override { return _inner.isEnabled(); }
	bool isConnected() const override { return _inner.isConnected(); }
	bool isWriteBusy() const override { return holding() || _inner.isWriteBusy(); }

	/* A reply (code < 0x80) that does not fit is held and reported as sent;
	 * a push is lost. */
	size_t writeFrame(const uint8_t src[], size_t len) override
	{
		if (len == 0 || len > MAX_FRAME_SIZE || holding() || !_inner.isConnected()) {
			return 0;
		}
		if (_inner.writeFrame(src, len) == len) {
			return len;
		}
		if (src[0] >= 0x80) {
			return 0;
		}
		memcpy(_held, src, len);
		_held_len = (uint16_t)len;
		return len;
	}

	size_t checkRecvFrame(uint8_t dest[]) override
	{
		return holding() ? 0 : _inner.checkRecvFrame(dest);
	}

	/* Send the held reply if there is room now; drop it once the client is gone. */
	void retry()
	{
		if (holding() && (!_inner.isConnected() ||
				  _inner.writeFrame(_held, _held_len) == _held_len)) {
			_held_len = 0;
		}
	}

	/* Its link dropped: a new one, already up or not, is another session. */
	void sessionEnded() { _held_len = 0; }

	bool holding() const { return _held_len != 0; }
};
