# ZephtaCore 1.18.3-ztc.2

Built on **ZephCore `1.18.3-zephcore`**.

## What changes for users of 1.18.3-ztc.1

- **Contacts storage (companion):** contacts are kept in small files of 26 contacts each (`contacts3.0`, `contacts3.1`,
  ...) instead of one `contacts3` file, and a save rewrites only the files that changed (ztc ADR 0032). The first boot
  moves the existing contacts over; nothing to do.
- **510 contacts (was 350)** on T1000-E, RAK4631, RAK3401 1 W, RAK WisMesh Tag, ProMicro SX1262, ProMicro LR2021, ThinkNode M3, ThinkNode M6, Ikoka Nano 30 dBm and Muziworks R1 Neo.
- **Going back to an older firmware loses the contacts** (they are learned again from adverts). The node identity,
  settings and channels are kept. The contact files keep their flash space on the older firmware until this version
  or later runs again.
