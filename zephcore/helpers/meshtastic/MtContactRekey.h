/*
 * SPDX-License-Identifier: MIT
 * Moves the Meshtastic contacts to the keys of a new identity. Only the key derived from our secret
 * tells a Meshtastic contact, so which ones are is noted before the secret changes. Host tested.
 */

#pragma once

#include <helpers/BaseChatMesh.h>

namespace mt {

/* node_of(contact): Meshtastic by the present secret. new_secret(): replaces it. key_for(node, key):
 * the contact key by the secret in force. Returns how many contacts changed key. */
template <typename NodeOf, typename NewSecret, typename KeyFor>
int rekeyContacts(BaseChatMesh &mesh, uint32_t now, NodeOf node_of, NewSecret new_secret, KeyFor key_for)
{
	uint8_t noted[(MAX_CONTACTS + MAX_ANON_CONTACTS + 7) / 8] = {};
	const int total = mesh.getNumContacts();
	ContactInfo c;
	int moved = 0;

	for (int i = 0; i < total; i++) {
		if (mesh.getContactByIdx((uint32_t)i, c) && node_of(c)) {
			noted[i / 8] |= (uint8_t)(1u << (i % 8));
		}
	}
	new_secret();
	for (int i = 0; i < total; i++) {
		if (!(noted[i / 8] & (1u << (i % 8))) || !mesh.getContactByIdx((uint32_t)i, c)) {
			continue;
		}
		ContactInfo *live = mesh.lookupContactByPubKey(c.id.pub_key, PUB_KEY_SIZE);

		if (live && key_for(c.sync_since, live->id.pub_key)) {
			live->lastmod = now;  /* the app's next contact sync takes it */
			moved++;
		}
	}
	return moved;
}

}  // namespace mt
