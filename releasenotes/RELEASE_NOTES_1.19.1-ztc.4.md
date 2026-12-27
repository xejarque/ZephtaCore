# ZephtaCore 1.19.1-ztc.4

Still based on [ZephCore 1.19.1](RELEASE_NOTES_1.19.1-zephcore.md). This prerelease opens the repeater BBS to
Meshtastic, sends lost BBS messages again, and fixes what a review of [1.19.1-ztc.3](RELEASE_NOTES_1.19.1-ztc.3.md)
found.

> [!IMPORTANT]
> **The BBS name now ends in `ZBBS`** (it ended in `BBS`), on MeshCore and Meshtastic. The ZephtaBBS app and
> terminal released with this version list only `ZBBS` names, so update the repeater too.

> [!IMPORTANT]
> **A node with a screen and no PIN of yours now draws a random pairing PIN at each boot**, shown on its Bluetooth
> page (joystick boards: "BLE Code"). It was 123456. Nodes without a screen keep 123456. A PIN set from the app stays.

> [!NOTE]
> A normal upgrade keeps your identity, settings, contacts and phone pairing.

## BBS

- **From Meshtastic:** send the repeater a direct message with `menu`. Boards, mail, rooms and games work from any
  Meshtastic node that has heard the repeater.
- **Lost messages are sent again.** A reply or notification that nobody acknowledges goes out up to three times. A
  companion in BBS modem mode does the same with requests, and now reaches the BBS through Meshtastic too.
- **`LIST games`** shows the matches waiting on you first, then the newest, also when you have more than four.
- **Limits that keep one user from blocking the rest:** unread mail per mailbox, idle or unwanted chess and checkers
  matches, and unknown keys pushing out users of a full BBS. A long post can replace several short ones on a full board.
- **Fixed:** a power cut during the first start no longer keeps the BBS from starting; opening Mail from a client no
  longer overflows the stack; long passwords are taken whole; a working sync route survives a Discover; the chess and
  checkers bots weigh every move.

## Meshtastic

- **Position on its own interval**, every 24 h by default (`mt.position.interval`), also the live GPS position of a
  repeater with `gps advert share`.
- **A repeater with its BBS on** says that it takes direct messages, so apps offer them whatever its role.
- **A message a node could not open** is sent again with a new id. A new name or channel is announced as soon as
  possible. A NodeInfo without the node's known key is dropped.
- **Contacts survive a new private key** on a companion.

## Rooms, companions and radio

- **Virtual room:** wrong passwords are limited; `setperm` with role 0 also removes the client from the room; its
  password must differ from the admin one; its timers no longer break after 49 days.
- **Companions:** contacts and channels that could not be read or saved are no longer lost; a recorded remote CLI
  command no longer runs twice; long lines are no longer cut on the USB console.
- **Joystick boards:** a path edited on the device is saved, and a long neighbour list no longer corrupts memory.
- **Radio:** a packet an LR11xx or LR20xx could not read is dropped instead of delivered with false values, and
  `set radio.rxgain` during a transmission now takes effect.
- **Heltec boards:** the display no longer resets in light sleep.

## Tested, and not

- Host tests, web tests and simulated networks (MeshBench) cover this version, and every published board is compiled.
- **On a Heltec V4.3 repeater, with a SenseCAP T1000-E** as the other node: the BBS from Meshtastic and from MeshCore,
  and the resending of replies with replies lost on purpose.
- **Not tried on hardware:** the BBS modem mode, the resending of notifications and game moves, several hops, the
  random pairing PIN, the radio and board fixes. Please report what you see.

Known limits: on LR boards, a MeshCore sender with old firmware that uses the short preamble at SF7 can be missed while
Meshtastic is on. An app that opens its session stops a contact list being sent to another app.
