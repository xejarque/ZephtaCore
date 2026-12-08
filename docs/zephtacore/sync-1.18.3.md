# Sync log: ZephCore 1.18.3 (`1.18.3-ztc.1`)

Record of how the fork moved from `1.18.2-ztc.x` to upstream `1.18.3-zephcore`, what was found and fixed, and what is
still open. The rules that came out of it are in [ztc ADR 0031](../adr/ztc/0031-upstream-sync-and-fork-seams.md) and
the [runbook](UPSTREAM_SYNC.md).

## References

| Name | Commit | What |
|---|---|---|
| old upstream base | `de9471be` | upstream `origin/dev` of 2026-11-08, wrongly marked as merged by `115634e1` |
| old fork | `ec8a46eb` (`fork/dev`) | last fork state before the sync (`1.18.2-ztc.x`, 510 contacts #38) |
| new upstream | `c6e4958c` (`1.18.3-zephcore`) | release the fork moves to |
| rebuild | `007a0f9d..48bd6755` | 10 commits porting the fork onto `c6e4958c` by layer |
| review fixes | `e022c0fb..2ebe4cea` | 6 commits: lost fixes restored, audit script, process docs |

Branch `sync/1.18.3`, worktree `~/git/ZephCore-sync-1.18.3`.

## Why a rebuild and not a merge

`115634e1` ("align fork dev with master") was a `git merge -s ours de9471be`: git took 9 upstream commits as merged
while their code (KISS FEM, sensecap_solar PWM LED, a Zephyr bump, ...) was not in the fork. A plain
`git merge 1.18.3-zephcore` would have used `de9471be` as merge base and dropped that code silently. The fork was
therefore rebuilt on the release tag, which also moved the fork into seams and sidecars (ADR 0031 §5-6):
`zephtacore.cmake`, `Kconfig.zephtacore`, `tests/CMakeLists.ztc.cmake` + `ZTC-*` tests, `docs/adr/ztc/`,
`docs/zephtacore/`, `PrefsJson_ztc.h`, `CommonCLI_ztc.cpp`.

## What the review of the rebuild found

The rebuild was checked with `git diff --stat` only, which cannot see a line lost inside a file that still exists.
A line-level review found fork fixes lost or weakened, all restored after checking each one against 1.18.3 (the fix
was kept only where upstream still has the bug):

| Area | Restored | Still needed because (1.18.3) |
|---|---|---|
| CLI | `clock sync` refuses `0xFFFFFFFF` (`a40d9d61`) | `target = ts + 1` wraps to 0 past the build-epoch floor; the slew would run the clock back |
| CLI | `get password` (`8fd60a0c`) | the web node backup reads it |
| CLI | `sf`/`cr` range before the cast, negative advert intervals, `int.thresh` 0-255 (`a40d9d61`) | still `(uint8_t)atoi`: 263 becomes 7, -5 becomes 251 |
| CLI | companion refuses `password`, `guest.password`, advert intervals | `CompanionJson` does not store them: "OK" was false |
| CLI | unknown-key `get` bounded by `replyCap()`; `set radio` bw text per radio family | 256-byte write into a 161-byte remote reply; text wrong on LR2021 |
| Store | `getBlobByKey()` bounds the length read from flash (`97276ae1`) | a damaged record overflows the export buffer |
| Radio | RADIO-10: LR11xx/LR20xx `busy_when_contended = true` (`3e66ddb1`) | upstream keeps the old LR value with no stated reason; the header-before-latch window exists on LR as on SX126x |
| Radio | RADIO-6: a deferred recalibration retried after 15 s (`37c81a2f`) | 1.18.3 still loses a deferred recalibration |
| Radio | LR20xx rewrites the RX sync word on re-arm only when TX differs | the port wrote it after every packet |
| Mesh | a Meshtastic frame refused by LBT holds MeshCore one slot, not its window | the port blocked MeshCore for seconds |
| Mesh | `cad.ceiling` never sends a Meshtastic frame without CAD | the port let it |
| Mesh | `Packet` back to 264 B; one MAC failure per packet | 4 B of padding per pool packet; double count with the virtual room |
| CI | `build-linux` removed, `gh release delete` without `\|\| true`, observer/uplink compile-only (`54617540`, `3c4a2ff9`, `6aa9b9d7`, `9407adc9`) | the release run would fail; assets pile up toward the 1000 cap; fork-changed roles unbuilt |
| Roles | rescue copy without the forwarder; observer maintenance pass at boot (`7dd90753`) | rescue did not cover side B; a deaf observer raises no event |
| Docs | fork architecture in `docs/zephtacore/ARCHITECTURE.md`, "ztc ADR" references, release notes | lost in the port |

Deliberately not changed: `lora_radio_zc_abort_tx()` return value (would rewrite upstream's abort), the SX126x GFSK
sync-word path (no board enables GFSK), F's CI concurrency groups and action SHA pins (no failure they fix), the
`mc.fw` skip for floods addressed to this node and the escalate-only room login (upstream behaviour, now in the
release notes), MeshCore re-contention (ztc ADR 0019 amendment: upstream LBT replaces it).

## Verification (2026-12-04)

- `python3 zephcore/scripts/sync_audit.py --old-base de9471be --old-fork fork/dev --new-base c6e4958c`: nothing
  outside [the 1.18.3 audit allow file](sync-audit-1.18.3-allow.txt).
- Host tests: 501/501 on macOS (no sanitizers).
- Firmware builds, `--pristine`:

| Board / role | Flash | RAM |
|---|---|---|
| rak4631 repeater zephtacore | 49.6 % | 41.0 % |
| rak4631 companion zephtacore | 67.4 % | 76.4 % |
| t1000_e companion zephtacore (LR1110) | 63.3 % | 77.1 % |
| seeed_lr2021_evk_lm20a companion zephtacore (LR2021) | 20.9 % | 54.1 % |
| heltec_wifi_lora32_v3 companion zephtacore (sysbuild) | 12.3 % | dram0 94.4 % |
| heltec_wifi_lora32_v3 repeater uplink | 12.3 % | dram0 96.8 % (tight) |
| xiao_esp32s3 observer | 10.3 % | 78.8 % |
| rak4631 forwarder (compile-only) | 44.5 % | 43.2 % |
| rak4631 room server (compile-only) | 42.6 % | 33.2 % |

- Hardware: T1000-E companion upgraded by UF2 from `1.18.2-ztc.1` to `1.18.3-ztc.1`: same identity, name, radio
  settings, 8 channels (5 `#mt-`) and 66 contacts; `max_contacts` 350 as before (internal 128 KB `/lfs`).

## Review after landing (2026-12-04)

Independent read-only review of `fork/dev` at `d61cf305` against `master` (`97ea30b1`, still `1.18.2-ztc.3`) and
against `1.18.3-zephcore` (`c6e4958c`). Nothing was found lost: the only differences are the ones this file and
[sync-audit-allow.txt](sync-audit-allow.txt) already state.

- Line-level audit re-run on the landed tree: `sync_audit.py --old-base de9471be --old-fork ec8a46eb --new-base
  1.18.3-zephcore --new-fork d61cf305` exits 0 — 0 fork lines, 0 upstream lines, 0 fork test cases and 0 upstream
  test cases missing. 1250 fork lines are reported as found in another file, which is the re-port moving code.
- Host tests re-run on the same tree: 501/501.
- All 254 paths upstream changed between `1.18.2-zephcore` and `1.18.3-zephcore` are accounted for: 174 are
  byte-identical to upstream, 79 are re-based fork seams, and 1 is `README.md`, which the fork replaces with its
  own landing page.
- The Zephyr patch set is upstream's own (`0001`, `0003`-`0010`, `0019`-`0021`). Upstream has no `0002` and no
  `0011`-`0018`, so the numbering gap is not a dropped patch.
- The 30 files `.editorconfig` lists as ported from MeshCore all exist, and the 11 that differ from upstream carry
  a `// ZEPHCORE:` fence.
- `zephcore/west.yml` is byte-identical to `1.18.3-zephcore` (Zephyr `add26c03`).
- `tests/harness_tests/test_runner.py` and `docs/REGRESSION_TEST_PLAN.md` are gone because upstream 1.18.3 deletes
  them, not because the rebuild dropped them.
- Not re-run: firmware builds, which this review left out, and the bench tests in Open item 1.

## Open

1. Bench tests: mixed MeshCore/Meshtastic traffic, `get password` from the web backup, LR11xx/LR20xx reception under
   load, RX duty cycle, nRF52 BLE/power, ESP32 boot/OTA.
2. Landed on `fork/dev` (`107b70eb`, `Merge ZephCore 1.18.3 (rebuild)`), tip `d61cf305`; `master` still remains to be updated the same way after the bench tests:
   ```sh
   M=$(git commit-tree 'fork/dev^{tree}' -p fork/master -p fork/dev -m "Merge ZephCore 1.18.3 (rebuild)")
   git diff --quiet "$M" fork/dev && git merge-base --is-ancestor 1.18.3-zephcore "$M"
   git push fork "$M":refs/heads/master
   ```
   From then on the merge base with upstream is `1.18.3-zephcore`.
3. Upstream PRs from the backlog in UPSTREAM_SYNC.md §3 (none opened yet).
4. Fewer seams: the `zephtacore` variant from one manifest file instead of 37 `zephcore.yml` edits; 510-contact
   lines out of upstream `board.conf` files; `0003` patch maintained as a Zephyr branch.
