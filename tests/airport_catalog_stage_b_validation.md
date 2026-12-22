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

## Local simulator measurement and performance follow-up

Installed v1.17-wahltho.11, first cache construction on the actual local
X-Plane 12 scenery: 6,512 airports, 103,260 ramps. Helper preparation took
196.659 s, handoff 3.873 s, publication 33.951 s, total 234.484 s. Approximately
150 s elapsed between plugin enable and the first START; enable to ready was
approximately 385 s. A worker sample was dominated by file opens during CIFP
discovery (88 of 89 samples), not parser calculation.

The Zibo port's existing source-cache strategy separates path metadata from
content reads. BPB now follows that approach on POSIX: regular-file probes
use stat and read-access checks, retaining identity, size, mtime and ctime.
Only actual content reads open the source and still validate the descriptor
and path. The POSIX path is shared by macOS and Linux.

This changes the original Stage B open-access contract deliberately: POSIX
metadata reuse verifies file identity, version and effective read permission,
not whether a fresh open would succeed at this instant (for example during a
temporary Linux write lease). Such an open-only failure does not invalidate
unchanged cached facts. A required content read still opens and validates the
source and fails closed if it cannot be read. Every P0/P1/P2 metadata and
provider revalidation remains in place. This distinction must be accepted
before release; it is not exact equivalence to the original open-based probe.

An isolated helper run against the same local scenery after this correction
returned 6,512 airports and 103,260 ramps on both runs:

| Metric | First build | Unchanged cache |
|---|---:|---:|
| Prepare | 74.572 s | 1.546 s |
| Handoff | 0.246 s | 0.229 s |
| Publication/revalidation | 0.675 s | 0.657 s |
| Helper total | 75.494 s | 2.433 s |

KSEA query results were unchanged (three airports, 268 ramps). These are
isolated dry-run timings, not a simulator acceptance test; filesystem cache
state and host workload were not controlled between the installed and isolated
runs. A further startup correction submits START immediately after spawn via the
nonblocking transport, without issuing GRANT or adopting the catalog outside
the normal flight-loop poll. Unavailable enabled scenery packs request the
existing bounded retry instead of publishing incomplete data.

## Cross-platform metadata follow-up

On Windows, the optional Win32 `GetFileInformationByName` function supplies
the file version and full volume/file identity (`FileStatBasicByNameInfo`),
and the effective access mask (`FileStatByNameInfo`). Both snapshots must
agree. The fast path is limited to regular files with compatible 64-bit file
IDs represented in the existing 128-bit identity on recognized disk devices;
reparse points, unusual
identities, missing files, unsupported API/filesystem and uncertain access
fall back to the original handle-based probe. No new import or minimum Windows
version is imposed. The full basic information class is available starting
with Windows 11 24H2; older or unsupported systems retain the handle path.
The fast path has the same open-only failure limitation as POSIX metadata
reuse; actual source reads still use the checked handle path.

Reference: [GetFileInformationByName](https://learn.microsoft.com/windows/win32/api/winbase/nf-winbase-getfileinformationbyname),
[FILE_STAT_BASIC_INFORMATION](https://learn.microsoft.com/windows-hardware/drivers/ddi/ntifs/ns-ntifs-file_stat_basic_information).

Validation: the standalone actual-parser cache/mutation suite passed on macOS
and in the Linux x64 build container as an unprivileged user. Linux transport
and real-worker integration suites also passed. The Windows standalone driver
compiled and linked via MinGW (including the established `bpb-cross` toolchain
with its Windows target define), including the native metadata/handle parity
and denied-read fixtures. A native Windows run with `--require-windows-fast-probe` is still
needed to prove use of the fast path on the intended filesystem and measure
its startup time. No production build or deployment performed.
