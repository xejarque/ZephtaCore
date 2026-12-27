/*
 * SPDX-License-Identifier: MIT
 * The position our Meshtastic side sends: the one the MeshCore adverts carry (ztc ADR 0025).
 */

#pragma once

#include "../NodePrefs.h"
#include "MtWire.h"

namespace mt {

/* Follows advert_loc_policy as CommonCLI::buildAdvertData does: share takes the live fix, prefs
 * the stored lat/lon. False when the adverts carry none, or at 0, 0. */
inline bool advertLatLon(const NodePrefs &p, double live_lat, double live_lon, Position &pos)
{
	const bool live = p.advert_loc_policy == ADVERT_LOC_SHARE;
	const double lat = live ? live_lat : p.node_lat;
	const double lon = live ? live_lon : p.node_lon;

	if (p.advert_loc_policy == ADVERT_LOC_NONE || (lat == 0 && lon == 0)) {
		return false;
	}
	pos.has_lat = pos.has_lon = true;
	pos.lat_i = (int32_t)(lat * 1e7);
	pos.lon_i = (int32_t)(lon * 1e7);
	return true;
}

} /* namespace mt */
