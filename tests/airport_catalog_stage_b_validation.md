# Airport catalog Stage B source validation

Baseline: fork `main` at `fdf9f8f`. This record concerns source and isolated
host tests, not a released or installed plugin. The existing Stage A cache
is retained; Stage B owns a separate cache. No Zibo source or dependency is
required by the new helper.

## Dry tests

- The complete `tests/run_all_tests.sh` suite passed with
  `BPB_TEST_LIBACFUTILS` set to the existing local dependency tree. This also
  executes the legacy Stage A integration oracle and the real Stage B worker.
- The legacy differential compares queries against the actual pinned
  libacfutils AirportDB after serialization and tile load, not just against
  an alternative apt parser. The final focused run covered the synthetic
  fixture (17 eligible airports, six ramps, ten queries) and six actual
  airports (223 ramps, seven queries), including exact ramp pose and gate hash.
- Actual-parser cache fixtures exercise source precedence, reuse, mutations,
  corruption, publication, force rebuild and locking. POSIX process fixtures
  cover framing, cancellation, supervisor/parent death, adoption, and clean
  exit before exposing the new owner to BPB. A forced HIT is rejected before adoption or grant;
  the same receipt succeeds for an ordinary request.
- The SDK-stub activation fixture covers 19 lifecycle scenarios. The
  independent integration review confirmed all 19, including deferred core
  activation, failure/retry, command and role handling, reload, cancellation,
  menu ownership, and XP11 backup ownership.
- The independent provider/cache/protocol re-review closed the remaining four
  findings: combined CIFP/AIRAC validation, Windows absolute path handling,
  canonical cached IFR facts, and rejection of forced HIT receipts.
  New fixtures cover mutation during CIFP enumeration with the old cache
  preserved, drive-root and extended-path classification, and checksummed
  malformed facts even when the current query image is unchanged.
- The SDK-independent parser/cache/transport tests also ran on macOS and
  Linux hosts as applicable; Windows helper/parent MinGW compile/link checks
  are not native Windows process tests. Sanitizer runs were isolated host
  fixtures, not a simulator plugin build.
- Controller and planner source regression guards, including the 1 m / 1 deg
  gate-route contract and the existing parking-brake behavior, passed. The
  `driving.c`, `driving.h`, `fast_brake_handoff.h` and `bp_cam.c` files are
  unchanged against the baseline. Changes in `bp.c` are airport lookup and
  command registration only, and in `tug.c` command registration only.

## Full local scenery smoke

An isolated helper/parent run used the actual local airport and CIFP inputs,
through aliases and a temporary copy of `scenery_packs.ini`. The first run
correctly failed closed on the enabled but absent
`Custom Scenery/a_EFOU - Oulu/` pack. Only that confirmed absent entry was
removed from the temporary INI; no installed scenery or cache was changed.

| Metric | Cold | Unchanged warm |
|---|---:|---:|
| Airports | 6,512 | 6,512 |
| Ramps | 103,260 | 103,260 |
| Prepare | 71.249 s | 20.046 s |
| Handoff | 0.229 s | 0.231 s |
| Publication/revalidation | 9.818 s | 20.635 s |
| Helper total | 81.298 s | 40.914 s |
| Longest measured parent poll | 0.711 ms | 0.560 ms |

KSEA returned the same three nearby airports and 268 ramps in both runs.
The warm cache retained its bytes and file identity. These are the repeated
measurements after the final CIFP validation correction; the earlier run was
111.875 s cold and 22.121 s warm. Host I/O/cache variation and the extra
revalidation preclude comparing the runs as a controlled speed benchmark.
The timings are not X-Plane load-time measurements or proof of a speedup
against the full legacy local catalog.

## Remaining release gates

- Complete inventory parity against the frozen legacy oracle on full local
  and remote scenery snapshots, plus same-input comparative timings.
- Actual native Windows helper process, drive/junction/UNC and XP11 startup
  tests; native FlightFactor shared-dataref re-registration after reload.
- Separately approved three-platform plugin/helper build and package audit,
  then matched-unit deployment and warm/cold simulator acceptance, saved-route
  recall and representative pushbacks.

No production build, package, deployment, commit or push is part of this
source-validation step.
