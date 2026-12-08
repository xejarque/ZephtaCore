# ZephCore 1.19.0 sync
Branch `sync/1.19.0` targets `xejarque/ZephtaCore:dev`; baseline `e39074d5a3d91607c388e4605f9b301910043242`.
Upstream `c6e4958c49d5961e6d135f6e846e88f93587c18d` → `0076c9213a4357e5e413382ec64faf12863ef4e5`; normal two-parent merge per ztc ADR 0031.

## Specs

- S1 — “acaba de salir la version 1.19.0 de zephcore que es mi origin.”
- S2 — “haz un plan detallado de todo lo que hay que traer nuevo y sobretodo no te dejes nada.”
- S3 — “crea un worktree y una pr a dev cuando termines, que haremos release nueva.”

## Tasks

- T1 [done] — S1–S3 | parent + explore | freeze refs, create worktree, record complete inventory | `5d15f6c5`
- T2 [done] — S1–S2 | merge + bounded worker | resolve textual and semantic seams and audit | merge `5d15f6c5`, backup `dfde3053`, audit `ba8cd741`
- T3 [done, bench pending] — S1–S2 | parent + independent verify | candidate version/notes, host/web/manifest/firmware and bench status | `b3fc07d5`
- T4 [done] — S3 | parent | publish sync branch and open PR to fork dev, no release | PR #50

## Log

L1:

> acaba de salir la version 1.19.0 de zephcore que es mi origin.
> haz un plan detallado de todo lo que hay que traer nuevo y sobretodo no te dejes nada.
> crea un worktree y una pr a dev cuando termines, que haremos release nueva.

L2: The previous release is the actual merge base. Tag-to-tag delta: 39 paths, +1022/-129, seven non-merge commits. The merge preview reports five content conflicts. Worktree registered at `/Users/xavier.ejarque/git/ZephCore-sync-1.19.0`. Baseline tests launched on an archive of the frozen fork commit.

L3: `docs/zephtacore/sync-1.19.0.md` inventories the upstream release; a set comparison with `git diff --name-only` verified exactly 39/39 paths with no duplicates. Target repository confirms merge commits are enabled and there is no existing PR for this branch.

L4: Real merge is in progress with the five predicted conflicts. `west` initialized in the new worktree with Zephyr `add26c03`; manifest check reported 47 manifests, 0 errors. The tag and fork candidate have no changes to `west.yml` or the Zephyr patches. Baseline web: 130/130; initial host: 494/501, with seven subprocess timeouts, then all seven passed individually on the unchanged baseline. The fork web backup is also being checked for the new repeater-only setting.

L5: Baseline RAK4631 nRF52840 companion, ZephtaCore manifest fragment: 469,060 B flash and 200,296 B RAM. Candidate host build exposed the upstream empty-filesystem shim missing `fs_sync` and `fs_rename` for the fork's atomic-write wrapper; added the two failing stubs without changing the wrapper or the filesystem model. Host rerun and firmware matrix are running.

L6: Created a genuine two-parent merge `5d15f6c5`; read-only backup compatibility is a separate commit `dfde3053` (worker RED 16/18, GREEN 18/18). Parent web suite passed 131/131 and the baseline/candidate public restore differential for older backups matched exit status, stdout, and stderr. The host runner at default concurrency hit two 10-second subprocess timeouts (514/516); both passed alone. Both full suites then passed with the same two-worker, unchanged-assertion and unchanged-timeout setup: baseline 501/501 and candidate 516/516. The first audit found no missing tests and flagged 27 changed lines; each was checked against its replacement before preparing line-specific exception rules. A new audit is running. Independent verifiers wait on neither live nor unstaged code: both have immutable candidate SHAs.

L7: Independent web verification passed the full committed suite in an isolated archive (131/131) and verified the destination role pass-through by inspection. Its additional ad-hoc restore probe was denied by the sensitive-token guard and was not retried; its independent evidence is partial. A separate generic UI response check recognized the upstream collision error as a refusal without accessing any node, backup, or credentials.

L8: Firmware verifier confirmed both merge parents, the 39/39 inventory, 14/14 focused host regressions in an isolated archive, and structurally reviewed the relevant production call sites. It did not execute those call sites on hardware. Final audit exited 0 on the exact tree of `ba8cd741`: zero missing fork/upstream files, lines, or host test cases outside narrowly documented exceptions. The branch contains the release tag as an ancestor. Risk item 2: the sync changes access tiers and credential handling; independent firmware and web evidence is recorded above. Compiler matrix and physical bench status remain separate under T3.

L9: The compiler matrix found a real companion-only defect: the fork's `CompanionMeshtastic.cpp` still called the old `addPendingAck(expected, contact_idx)` and read `AckEntry::contact_idx`, which upstream replaced with a peer-keyed entry. Fixed in `e82e45f7`: the Meshtastic ACK is now resolved through `lookupContactByPubKey(e.peer_key)`, and the now-unused `mtContactIndex` helper was removed. All nine companion builds pass after the fix (5 nRF52840/LR2021, 4 ESP32-S3/C6). Host 516/516 and web 131/131 re-run afterwards. Final audit on the committed tree: zero missing lines or tests.

L10: Size delta on the control board RAK4631 companion (zephtacore fragment), same toolchain: baseline `469,060 B` flash / `200,296 B` RAM, candidate `471,056 B` / `201,256 B`; delta **+1,996 B flash (+0.29%), +960 B RAM (+0.37%)**.

L11: Review correction. L9 and the first PR #50 text said upstream had replaced `contact_idx` with a peer-keyed ACK entry. It had not: the merge commit introduced that change. Reverted to upstream. Findings, fixes and checks: `docs/zephtacore/sync-1.19.0.md`, "Review and fixes".
