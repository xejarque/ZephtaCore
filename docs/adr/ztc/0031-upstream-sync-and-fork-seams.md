# ADR 0031 — Upstream sync workflow and fork seams

Status: accepted (2026-12-04), amended 2026-12-04 after the review of the 1.18.3 rebuild.

## Context

Between `1.18.2-zephcore` and `1.18.3-zephcore`, ZephtaCore accumulated ~300 fork commits touching 348 files, and a
merge of the new release gave 44 conflicts. A prior alignment commit (`115634e1`) had used `git merge -s ours` against
an intermediate upstream commit (`de9471be`): git took upstream code as integrated that was not, so a normal merge would
have dropped it without a conflict.

1.18.3 was therefore rebuilt: the fork was re-ported onto `1.18.3-zephcore` in layered commits (`sync/1.18.3`). The
review of that rebuild found fork fixes lost inside files that still existed (CLI validation, `get password`, radio
fixes, CI jobs). `git diff --stat` cannot see a line lost inside a file, so the audit has to be line-level.

## Decision

### 1. Normal sync: a real merge

Every upstream release `X.Y.Z-zephcore` enters through a branch `sync/X.Y.Z` created from `fork/dev`, with
`git merge X.Y.Z-zephcore` (two parents, conflicts resolved by hand, `git rerere` on). Git then merges only the
incremental upstream diff. Sync every upstream release; do not stack releases.

### 2. Rebuild: only when the merge base is wrong

A rebuild on the release tag is allowed only when the merge base no longer reflects what the fork contains (as after
`115634e1`). It is closed without a force-push by a merge whose tree is the rebuilt tree:

```sh
M=$(git commit-tree 'sync/X.Y.Z^{tree}' -p fork/dev -p sync/X.Y.Z -m "Merge ZephCore X.Y.Z (rebuild)")
git diff --quiet "$M" sync/X.Y.Z                    # the validated tree, nothing else
git merge-base --is-ancestor X.Y.Z-zephcore "$M"     # the release is an ancestor
```

then `fork/dev` is fast-forwarded to `$M`. This commit discards the old fork tree, so it is made only after
`zephcore/scripts/sync_audit.py` reports nothing outside its allow file (§4).

### 3. What "never -s ours" means

No merge may record upstream code as integrated when the tree does not have it: no `-s ours` (or equivalent) against an
upstream branch or tag. The closing merge of §2 discards the old *fork* tree, which the audit has shown to be carried
over; that is the only accepted form, and only for a rebuild.

### 4. Line-level audit before any sync lands

`python3 zephcore/scripts/sync_audit.py --old-base <prev upstream> --old-fork fork/dev --new-base X.Y.Z-zephcore
--new-fork sync/X.Y.Z` must report nothing, except entries in `docs/zephtacore/sync-audit-allow.txt`, each with its
reason. It checks every line the fork and upstream added, the fork's files and the host test cases the fork added.

### 5. Seams and sidecars

- Fork logic lives in fork files (`helpers/meshtastic/`, `*_ztc.*`, `MtRelayPort`, `Repeater*.cpp` sidecars,
  `zephtacore.cmake`, `Kconfig.zephtacore`, `tests/CMakeLists.ztc.cmake`, `tests/unit/ztc_*_tests.cpp`).
- An edit in an upstream file is fenced `ZTC` (`// ZTC:` or `/* ZTC */` in C/C++, `# ZTC:` in CMake, Kconfig and YAML).
  Existing `// ZEPHCORE:` fences in files ported from MeshCore belong to upstream and stay as they are.
- Fewer modified upstream files is the direction, not a gate: after 1.18.3 there are 164. Each sync should remove seams
  (fork board variants from one manifest file, upstream PRs) rather than add them.
- Fork host tests use IDs `ZTC-<AREA>-NNN`.

### 6. Namespaces

- Fork ADRs live in `docs/adr/ztc/` and are cited as "ztc ADR 00NN"; `docs/adr/00NN` is upstream's.
- Fork docs live in `docs/zephtacore/`. Upstream `releasenotes/RELEASE_NOTES_*-zephcore.md` are never deleted; fork
  releases add `RELEASE_NOTES_<base>-ztc.<n>.md` (ztc ADR 0020).
- Fork CI changes sit fenced inside `.github/workflows/build.yml` and `tests.yml`; `pages.yml` is fork-only.

### 7. MeshCore fidelity and upstream first

MeshCore behaviour follows upstream ZephCore. A fork fix that does not depend on Meshtastic is listed in the upstream PR
backlog of `docs/zephtacore/UPSTREAM_SYNC.md` and offered upstream; once upstream has it, the fork copy is dropped.
At each sync every fork change in an upstream file is re-justified against the new release.

### 8. Forwarder role

Upstream's two-radio `forwarder` stays compiled in CI (compile-only) and is not published by the fork.

## Consequences

- From 1.18.3 on, the merge base with upstream is `1.18.3-zephcore`; later syncs are normal merges.
- Clean merges can still change behaviour; the `ZTC-*` host tests and `sync_audit.py` are the gate, not the absence
  of conflicts.
