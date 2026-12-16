# Selective upstream sync, 2026-12-16

## References and Boundary

- Local starting point: `11bd0a141b5e6ab47e30db0b062d31cba09cad2e`, on `main`.
- Upstream reference: `fast-ground-handling` at
  `fd4d0c66684c4b7d2bec50f847fdbc35775be800`.
- [Release 1.17](https://github.com/olivierbutler/BetterPusbackMod/releases/tag/v1.17)
  was published on 2026-12-16. Its annotated tag resolves to `452e477`, before
  the later speed PR and Chinese assets, despite those being in its notes.
  The published ZIP was not inspected; this is a source-tag discrepancy,
  not a conclusion about that ZIP's contents.
- Our steering fixes ([PR 75](https://github.com/olivierbutler/BetterPusbackMod/pull/75))
  and motion-speed feature ([PR 76](https://github.com/olivierbutler/BetterPusbackMod/pull/76))
  are merged upstream. Their existing implementations are retained locally.
- This is a selective source integration, not a merge, rebase or complete
  upstream alignment. No Git topology or release/version changes were made.

## Adopted Changes

1. Preferences layout from upstream: four tabs, 300-pixel scrollable tab area,
   smaller standard font, and the updated contributor credit. Existing widget
   IDs, preference writers, runtime setting calls, Save and reload guards are
   preserved. Unrelated formatting outside the interface method was not copied.
2. Window presentation persistence from `796f411`: load the saved compact,
   expanded or hidden presentation. Hidden startup must not create a window.
   A first installation still defaults to compact; an explicit show can restore
   the last visible presentation. The unrelated AST-1X selection change in the
   same upstream commit was excluded.
3. Simplified Chinese from `a9ebf74`, `e9c17f7`, `12cc130`, and `331fb4d`:
   separate language option, Chinese font detection, catalog, 18 icon/source
   files and 15 voice files. New assets match the pinned upstream blobs; the
   catalog only drops one upstream trailing space outside a quoted string.
   Icon packaging now includes locale directories such as `zh_CN`.
   Real/local voice matching uses the base language instead of constructing
   a double-region name. Voice messages, durations and random selection are
   otherwise unchanged; no new GPU announcement was added.
4. Plugin-reload fix `503e9b4` / PR 77: lazily resolve only the five ground-status
   datarefs before reading them when `bp_init()` has not run. Existing initialized
   references are reused; the normal initialization still resets them.

The existing POT already contains all keys needed by these changes; the only
additional upstream POT key is an obsolete Fast tooltip, so the regenerated
upstream template and its stale source locations were not copied wholesale.

## Deliberately Not Adopted

- PR 61/67 Fast parking-brake detection, hydraulic valve/trap datarefs, and
  common-brake fallback; the proven local handoff remains unchanged.
- Additional artificial-delay bypasses and the changed STARTING ordering.
- PR 61 aircraft-eligibility UI gating; existing local visibility rules remain.
- AST-1X aircraft compatibility thresholds and unrelated French punctuation.
- Any removal of local tracing, numeric update comparison or tighter route
  recall/replacement limits (inclusive 1 m / 1 degree).
- Dependencies, SDK, build paths and platform toolchains were not replaced.

## Review and Validation

The read-only source audit established:

- Removing precisely the new reload helper, its call, comment and copyright
  line reproduces the previous `bp.c` byte for byte. No controller, physics,
  parking-brake, Fast timer or nosewheel producer changes are hidden in it.
- The protected handoff header, planner/compass, route-cache source, motion
  helpers, tug sources, tracing, telemetry and version helper remain unchanged.
- Existing preference writer/runtime calls and widget IDs are retained; only
  the three additional table IDs are new. Save, preference migration, feature
  getters and the numeric update comparator remain byte-identical.
- Frozen source oracles retain their original reference commits. They permit
  the reload change through a separate exact test-only transformation, not by
  moving the baseline or weakening brake/motion comparisons.

Validation completed locally on macOS:

- Full `tests/run_all_tests.sh`: passed, including original frozen-owner proofs,
  tracing off/on parity and sanitizer checks, KSEA N16 / BGTL / KBNA at all
  existing speed/cadence combinations, 5,040 frozen driving cases, 144 coupled
  tug cases, Fast brake handoff, nosewheel producer contract, and 99 legacy
  route-cache load/save cases.
- Extended reload fixture: ground-status query before initialization, cached
  subsequent queries, initialized-cache reset, airborne, moving and gear-up.
- New compatibility fixture: actual preference loader and startup action for
  compact/panel/hidden, missing/invalid settings, last-visible restoration,
  window size/mode, regional voice matching, icon enumeration and voice-set
  completeness. Chinese catalog checked by the real translation reader.
- `cfg.cpp` syntax-only check with the existing SDK feature defines: passed.
- `git diff --check`: passed.

The native suite required temporary compiler wrappers for pre-existing
SDK/vendor diagnostics. After the runners' own arguments, they added
`-U_FORTIFY_SOURCE -D_FORTIFY_SOURCE=0` for portable libacfutils fixtures, and
`-Wno-nontrivial-memcall -Wno-uninitialized-const-pointer` for vendored ImGui
C++ fixtures. No dependency or production compiler settings were edited.
The test log is `/Users/wahltho/dev/BPB/upstream-sync-20261216/macos-tests.log`.

At completion of the source-integration phase, no plugin build, packaging,
deployment, simulator reload, runtime flight test, commit or push had been
performed. Subsequent authorized build/deployment evidence is recorded
separately under the project's `deploy/` directory. The existing untracked
embedded-Zibomod concept document was left untouched. Simulator acceptance
remains separate from offline validation and deployment.
