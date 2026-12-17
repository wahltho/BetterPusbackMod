# Saved Route Projection Fix

Status: **projection implemented, independently reviewed and host-tested**, 2026-12-17.
The separate implementation Go covers source and host tests, not plugin builds,
deployment or Git publication. No universal pendulum cure is claimed.
Product HEAD: `c039c03b5114d7ae487bb676846284514c913f66`; the pre-existing dirty
worktree is preserved. Runtime patch scope: **driving.c and driving.h only**.
Existing test guards permit only the exact hash-checked projection delta.
This document supersedes projection contract A in the earlier external
`cylw-trace-20261217/FIX_DESIGN.md`, notably its convergence and parser scope.

## Problem and Evidence Boundary

Legacy recall selects a route geographically using the existing inclusive
1 m / 1 degree limits. It then projects geographic segment endpoints with
`XPLMWorldToLocal(..., altitude=0)`. Saving used terrain Y before calling
`XPLMLocalToWorld`, so loading is not its inverse. Geographic selection cannot
detect a displacement introduced later by that conversion.

The recorded CYLW entry has a 3.83895 m loaded-start displacement. The existing
controller's first command is reproduced as -21.79725 degrees; frozen geometry
with the approximate terrain-height correction gives +23.64294 degrees. The
height reconstruction is approximate, not a live SDK roundtrip. Evidence:
`/Users/wahltho/dev/BPB/cylw-trace-20261217/entry_projection.json` and
`FIX_DESIGN.md` in that directory.

BGGH's reported main-stand versus satellite-stand occurrence concerns wrong
route selection, already separately limited to 1 m / 1 degree. The user reports
a much tighter KEWR turn completing normally. Neither radius alone nor every
nonzero entry mismatch is a proven sufficient cause of sustained oscillation.
This patch fixes a coordinate defect. It does not certify a universal pendulum
cure or modify the motion controller to obtain one.

## SDK Contract

Use the simulator's conversions, not an earth model in runtime code. Altitude
is meters MSL; local coordinates are meters. The probe API accepts float
coordinates and returns a float hit position. [WorldToLocal](https://developer.x-plane.com/sdk/XPLMWorldToLocal/),
[ProbeTerrainXYZ](https://developer.x-plane.com/sdk/XPLMProbeTerrainXYZ/),
[ProbeInfo](https://developer.x-plane.com/sdk/XPLMProbeInfo_t/).

`xplm_ProbeY` returns the highest physical scenery on the local Y line. The
proposed query keeps **local** originY at zero, consistent with the current
saver; it is not an MSL height or a downward ray started at sea level.
[ProbeType](https://developer.x-plane.com/sdk/XPLMProbeType/).

Only `xplm_ProbeHitTerrain` is accepted. An SDK hit does not independently
prove loaded mesh availability: documented out-of-area behavior can return a
zero-MSL sphere. The patch adds no application-generated sea-level fallback;
it must not claim to detect every unloaded-scenery condition. Probing is done
only during recall, never in the movement flightloop. [Terrain API](https://developer.x-plane.com/sdk/XPLMScenery/).

## Exact Algorithm

Change `seg_world2local(seg_t *)` to return project-native `bool_t`. Only the
common `route_load` and `route_load_legacy` chains use it, through their shared
`route_copy_local` helper after this patch.
The planner currently calls the latter; keep both correct. Gate-slot loading
has a different relative-coordinate reconstruction and is out of scope.

For an already-local segment, return true immediately. Do not probe, validate
or mutate it, including its length. For a geographic segment:

1. Require `have_world_coords`, finite latitude/longitude, latitude in
   [-90,90] and longitude in [-180,180] for both endpoints. No normalization,
   snapping or replacement of saved coordinates.
2. Allocate one local `xplm_ProbeY` handle for this segment. Check allocation;
   destroy a successfully allocated handle exactly once on every exit path.
3. Solve both endpoints into local temporary variables with the same handle.
   Start with `WorldToLocal(original_lat, original_lon, 0)`. This is a probe
   seed, never a successful fallback result.
4. One evaluation consists of probing at candidate X/Z, accepting a finite
   hit XYZ, converting **that returned XYZ triplet** to geographic altitude,
   and reprojecting the **original saved latitude/longitude** at that altitude.
   Validate all conversion outputs and float-representable local coordinates.
5. At most **four complete evaluations per endpoint**, counting the seed
   probe. Always perform a corrected-location reprobe: success is possible
   only after the second evaluation. Compare successive double-precision
   projected X/Z candidates with Euclidean distance `<= 0.01 m`. Commit the
   newly projected candidate, with BPB north `=-SDK_Z`. Exhaustion fails.
6. This is a numerical convergence threshold, not a centimeter terrain
   accuracy guarantee. Do not compare rounded probe X/Z to projected X/Z or
   loosen route, endpoint, steering or parking-brake tolerances.
7. For STRAIGHT only, derive `len = vect2_dist(new_start,new_end)` and require
   finite length. Commit endpoints, this derived length and the local flag
   atomically after both endpoints succeed. Do not write the length union
   member for TURN: radius/right and all headings remain exactly as saved.

The old cache parser derives straight length from altitude-zero ECEF endpoints;
that is not a stored field. Recomputing it deliberately corrects loaded-route
geometry at **all** speed factors, including 1x. It influences existing speed
planning, segment completion, envelope lookahead and remaining distance. No
completion or control formula changes; do not call this input correction
bit-identical runtime behavior for geographic recalls. Already-local routes
remain byte-identical.

## Transactional Recall

Use one private clone/project helper shared by both loaders:

```c
static bool_t route_copy_local(const list_t *source, list_t *destination);
```

The destination must initially be empty. Create a temporary `list_t`; allocate
an independently owned clone of each parsed segment, reset its intrusive node,
and convert it before staging. On failure, free the uninserted failed clone,
drain staged clones, destroy the temporary list, leave the destination empty,
log one warning at the loader, and release the source table normally. On
success, transfer through `list_move_tail`, then destroy the empty staging list.
Never assign list structs: their sentinel links reference their own address.

Keep selection and public loader signatures unchanged. Common loader retains
exact AVL lookup; legacy retains nearest match with inclusive 1 m / 1 degree.
Unsuccessful projection behaves as no recalled route so the existing planner
can accept fresh planning. Do not alter the disk cache on a load failure.

Atomic rejection applies to conversion failures among the **parsed segments**.
The existing parser may retain a valid prefix after malformed later input;
fixing that parser or the save-path error handling is explicitly separate.

## Comparison and Failure Tests

Executable host-test artifacts (not linked into the plugin):

- `tests/route_projection_design_test.c`: real `seg_t`, real list/AVL library,
  actual extracted projection/clone/load owners, unchanged driving/selection
  owners, frozen original save/load converters and a terrain SDK model.
- `tests/run_route_projection_design_tests.py`: extraction, host-only compile,
  normal and Address/UndefinedBehavior Sanitizer runs, source hash manifest.
- `tests/route_projection_source.py`: exact SHA-checked reversal of the approved
  delta for existing frozen-source guards, without moving their old baselines.

The design-only `proposal_` prototype was removed when production extraction
replaced it. Its historical runs remain in the design evidence directory.

The SDK fixture uses WGS84 ECEF and an ENU local scene with an independent
inverse transform. Its surface heights share the transform's height datum;
it does not emulate X-Plane's exact earth/geoid or collision mesh. Unlike the
old neighboring-stands stub, height affects horizontal projection. Terrain
probe arguments/results use actual SDK float types. Positive and negative
altitude, high latitude, antimeridian, large local offsets and sloping surfaces
are included, including local coordinates beyond 131072 m where float spacing
exceeds the convergence threshold. ASan/UBSan are enabled in the sanitized run;
LeakSanitizer is disabled on this host. Explicit counters check all production
clone ownership and probe create/destroy paths.

Keep the four-segment CYLW route fixed within each comparison. Test recalled
terrain-corrected geometry against the same freshly local geometry, using
unchanged production driving functions. Exercise both turn/straight heads,
forward/reverse equivalents, mirrored turns, speed factors 1/1.5/2, heading
offsets -1/0/+1 degree and cadences 20/60/120 fps. Start offsets in meters:
zero; +/-0.5 lateral/longitudinal; 0.99; 1.01; observed CYLW vector
(+1.8387731,-3.3699287); BGGH-sized (+16.357,+23.036).

For offsets outside recall limits, distinguish two tests: actual legacy lookup
must reject a neighboring stand without probes; direct driving comparisons
intentionally bypass lookup to examine identical displaced observations. A
successful direct comparison is not permission to load an out-of-policy route.

Comparison assertions concern route geometry, consumed segment count and the
next steering/speed command, not physical closed-loop stability. Require
roundtrip error <0.01 m, fresh/converted steering agreement <0.001 degree,
normalized-to-physical speed agreement <0.00001 m/s, unchanged saved fields and
preserved real start offsets. These are host numerical oracles, not relaxed
simulator endpoint or parking-brake thresholds. Reconstruct the recorded first
three seconds with unchanged driving code to <0.00001 degree, separately from
any changed-geometry result.

Failure injection covers allocation failure, invalid geographic values,
nonfinite transformations/hits, terrain miss, nonconvergence, failure of the
second endpoint, and failure in a later route segment. Verify no partial
publication, no changed source cache, balanced probe handles and clone counts.

## Implementation and Guard Updates

The separately authorized implementation follows this reviewed scope:

1. `src/driving.c`: terrain conversion helper, bool conversion, shared
   transaction, both loader call sites. No parser/writer/controller changes.
2. `src/driving.h`: void-to-bool declaration and failure/no-mutation contract.
3. Replace proposal-prefix scaffolding in tests with extraction of the actual
   new owners. No independent rewritten production algorithm in the oracle.
4. `tests/run_classic_route_tests.py`: narrow old whole-`route_load` equality
   protection to the reviewed transaction; retain save/comparator equality.
   Update `legacy_route_cache_test.c`'s void stub/list dependencies only as
   necessary, keeping all selection boundaries and neighboring-stand cases.
5. `tests/run_pushback_speed_tests.py` and `run_runtime_trace_tests.py`: permit
   only the reviewed driving projection/header delta, without moving frozen
   controller baselines or weakening brake, force or heading-owner protection.

All pbrake detectors/writers, handoff states, aircraft datarefs, tug behavior,
heading ownership, force generation, speed governor, Classic/Fast settings,
cache format/selection/writing and gate slots stay unchanged. No new settings,
aircraft/airport special cases or runtime dependencies.

Host tests can establish patch readiness of this conversion change. Only a
later simulator run can establish physical pendulum behavior for a particular
route; no such run is claimed here. There are no plugin builds, deployments,
commits or pushes in this task.

## Historical Design Run and Review

Evidence root: `/Users/wahltho/dev/BPB/projection-design-20261217/`.
`final/results.json` and `manifest.json` record normal and sanitized
runs with identical results:

| Check | Result per run |
| --- | --- |
| Geographic/terrain roundtrips | 500 passed |
| Entry/segment command comparisons | 3,888 passed |
| Recorded first-three-second samples | 140 reproduced |
| Injected conversion failures | 10 passed |
| Shared/legacy transaction and lookup cases | 8 passed |
| Largest model roundtrip error | 0.000013165 m |
| Largest fresh/converted steering difference | 3.57e-6 degree |
| Largest recorded steering reconstruction error | 3.28e-6 degree |

The explicit negative control holds the entry observation fixed: old loading
shifts the route by 3.84357 m and requests -22.04862 degrees; corrected loading
requests +23.14634 degrees, matching the fresh local route. These numbers come
from the synthetic WGS84 scene at the captured approximate height, not an exact
SDK reconstruction of the flight. The separate recorded-command reconstruction
above is the actual frozen-trace check. Neither is a new flown trajectory.

Existing unmodified suites also passed in the design task: classic recall/save and
99 legacy load/save cases; frozen movement/45 route-factor-cadence cases and
tracing-off/on action parity; runtime trace normal/ASan/lifecycle/quota checks.
These establish the unchanged product baseline, not execution of an already
integrated projection patch. Runtime trace output is retained at
`regressions/runtime_trace.log`.

Independent reviewer: separate agent Planck
(`01a283ae-94a0-7100-b672-370952accf7a`). The reviewer independently executed
normal and ASan/UBSan tests against the final revision; results and product,
test and trace hashes match the main run. The reviewer's float half-ULP coverage
note was closed by adding fractional large-coordinate roundtrips. Final
decision: **no blocking findings; projection A is patch-ready**, not proof of
a pendulum cure. Independent evidence: `reviewer-final/results.json` and
`reviewer-final/manifest.json`; narrative record: `REVIEW.md` in the evidence
root. All 130 product-source file hashes remain unchanged during this task.

No product source was changed during that historical design task. No plugin
build, deploy, commit or push occurred.

## Product Implementation Verification

Evidence root: `/Users/wahltho/dev/BPB/projection-implementation-20261217/`.
`before.json` and `preexisting.diff` record the original worktree before edits.
Only `src/driving.c` and `src/driving.h` differ among product sources from that
snapshot; in particular, all parking-brake, motion and stand-selection owners
retain their original bytes. Host-test guard mutations exercise the new pass
budget, convergence tolerance, segment commit, list transaction and matching.

`host-main/results.json` and `manifest.json` record normal and ASan/UBSan runs
of the **actual production owners**, not a proposal overlay. All 500 roundtrips,
10 failure cases, 8 loader cases, 3,888 entry comparisons and 140 recorded samples
pass with the same numerical results as the reviewed design above.

Additional regression results: classic recall/save plus all 99 boundary/cache
cases; all 45 KSEA/BGTL/KBNA route-factor-cadence cases; 5,040 frozen driving
comparisons; steering damping, lookahead, axle and selected-nosegear cases;
tracing-off/on action parity; runtime writer normal/ASan/budget checks; passive
brake-controller integration; planner cache and gate-slot policy. Logs include
`motion.log` and `trace.log` in the evidence root.

Independent final source/test review: Dalton
(`01a283c7-bb39-7fc3-864b-b78152b7bb3e`), **no findings at any severity**.
The reviewer repeated normal and ASan/UBSan production-owner tests and all 99
Classic load/save cases. Results and product/test/trace input hashes match the
main run. All 22 additional guard mutations were rejected. Probe and clone
counters balance; all 130 product-source hashes remain unchanged during tests.
The reviewer inspected, but did not independently repeat, the main movement
and runtime-writer runs. Independent evidence: `host-reviewer/results.json`
and `manifest.json`; consolidated record: `REVIEW.md` in the evidence root.

A simulator pendulum acceptance is not claimed. No plugin build, deploy,
commit or push has been performed.

The statements above close the implementation/review task. The subsequently
authorized delivery uses fork revision `v1.17-wahltho.2`; build, publication and
installation verification are recorded separately under the established
`deploy/` and local build evidence directories. Unapproved motion-controller
prototypes are not part of this source patch or release.
