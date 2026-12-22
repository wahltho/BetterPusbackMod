# B2 cache/input plan

This is the worker-side disk transaction only. It has no XPLM, transport,
aircraft data, legacy cache migration, or dependency on private source.
The only coordinated shared-interface change is the mandatory `Authorize`
callback on `CacheTransaction::publish` (transport owner Hume uses it).

## Provenance

All B2 files are new, independent CDDL-1.0 implementations. The references
below identify the design inspiration, not copied code. No Zibo source was
incorporated or linked. Private Zibo provenance is deliberately not treated
as redistribution permission.

| BPB function group | Design reference | Origin / treatment |
|---|---|---|
| `join`, `scenery_path`, `resolve_root`, native path conversion, `trim` | `zibomod.cpp:23156-23241` | Independent native API implementation; CDDL-1.0 |
| `inspect`, `absent`, `metadata`, `SourceFile`, `enumerate`, `read_line` | `zibomod.cpp:23251-23376` | Independent read-access / pre-post metadata checks; CDDL-1.0 |
| `discover_apt`, `discover_cifp`, `discover_guard`, `revalidate` | `zibomod.cpp:23381-23448`; pinned libacfutils airportdb.c selection / AIRAC behavior | Independent BPB-specific policy; CDDL-1.0 |
| `Writer`, `Reader`, `digest`, `plan_key`, section codecs, `encode`, `decode` | `source_data_cache.inc:30-86,179-242,244-415,521ff`, history 9f10159d | Independent BPB format, checks and domain-separated FNV-1a; CDDL-1.0 |
| `CacheHandle`, `CacheFiles`, private file-token / owner helpers | `source_data_cache.inc`, history 9f10159d; `zibomod.cpp:24914-25070` | Independent OS lock, single-file candidate and atomic publish; CDDL-1.0 |
| `prepare_cache`, `Transaction::publish`, parse/reuse helpers | Stage B design 3.3, 5.1-5.2 | Independent BPB transaction, no Zibo policy; CDDL-1.0 |
| `airport_catalog_cache_driver.cpp`, runner | Stage B design test matrix | Independent actual-parser fixtures; CDDL-1.0 |

## Transaction and parity details

* The key is based on ordered physical source identities/roles/metadata,
  relevant CIFP candidates, AIRAC header and optional cycle_info.txt metadata,
  and the root physical identity. Path spellings and INI bytes are excluded.
* The legacy absolute-path root prefix is retained; corrected absolute paths
  with real APT data are diagnosed but not used. Explicit real global sources
  before distinct custom APTs fail closed rather than silently changing
  precedence; explicit global sources last are equivalent to append-once.
* APT sources must open for read access in every plan. Relevant CIFP candidates
  are grouped by ident without reordering case variants; every candidate
  must open, even when shadowed. Missing default CIFP or unknown access fails.
  Both CIFP directory identities/metadata (including confirmed absence) are
  captured before either enumeration. After both enumerations, all relevant
  candidates are reopened for access/metadata, the whole AIRAC guard is
  repeated, and both directory states are compared. Directory metadata is
  an attempt-stability check, not an effective-key input. This adds one full
  candidate metadata/open pass, one additional directory probe per directory,
  and one guard read per P0/P1/P2, with no APT/CIFP content reads on HIT.
  Real-scenery timing impact (especially over network filesystems) is unmeasured;
  this is a bounded sequential stability check, not an atomic multi-file
  snapshot.
* Legacy settings.conf is inspected read-only to reject nonstandard settings;
  compressed, binary or escaped relevant settings are unsupported. No other
  old cache file is accessed and nothing in the old cache is written.
* A valid unknown AIRAC header produces a conservative MISS and disables
  CIFP-fact reuse. Input access/I/O failure is not a guard MISS.
* Disk format BPBAPT01, schema/policy/protocol 1, uses bounded LE fields and
  framed records; query records refer to pre-CIFP airport ordinals. The
  canonical envelope digest excludes its own final 8-byte trailer.
  Cache hit validation independently recomputes projection from persisted
  tuples to check completeness (no original APT/CIFP content reads). This
  deliberately trades warm CPU work for exact index validation until the
  real-scenery performance measurements are available.
* Pre-CIFP runway end elevation admits one canonical binary64 unset token
  (0x7ff8000000000000); other fields reject all nonfinite values. This
  preserves a threshold which may later be repaired by CIFP. Raw GPA=10
  remains representable, zero-valued underflow GPA facts remain present,
  and raw finite endpoints must satisfy the B1 WGS84 10m distance check.
  CIFP TCH/elevation facts must be integer-valued; GPA must be the exact
  binary64 widening of the parser's binary32 value, including positive zero.
* P1 follows actual temp reread; P2 is mandatory on HIT and MISS. Root and
  APT equality checks bracket the corresponding CIFP revalidation. The
  progress callback receives `P2: revalidate source plan` before the check;
  frames must be accepted after GRANT, until DONE. The separate mandatory
  `Authorize` callback runs after P2 and after final cache file-token checks
  immediately before the atomic replacement or HIT confirmation. Returning
  false abandons the candidate independently of progress throttling. The
  successful transaction retains the writer lock through DONE until worker
  destruction. Known source mutations are prefixed `RETRY:`; writer
  contention is `BUSY:`. No change to protocol/service ownership.
* Windows uses FileIdInfo, UTF-16 paths and owner/reparse checks; unsupported
  identities/metadata fail closed. POSIX uses directory-relative nofollow
  operations and flock. Windows ReplaceFileW has no supported directory
  fsync; replacement is flushed and errors after replacement are reported
  as uncertain durability. Crash leftovers are bounded-cleaned on MISS.
  Drive roots retain the final slash; extended drive/UNC paths are recognized
  and never constructed as impossible embedded-namespace legacy paths.

## Standalone verification

`python3 tests/run_airport_catalog_cache_tests.py` compiles the actual B1
parsers with wrapper counters, then runs the driver in temporary fixture
roots. `--cxx x86_64-w64-mingw32-g++ --compile-only` compiles/links the
Windows variant without executing it. The runner honors CACHE_TEST_CXXFLAGS
and CACHE_TEST_LDFLAGS for sanitizer or architecture testing.

The GRANT boundary is represented by explicit driver gates, not actual
transport frames. The transport team's process/receipt tests independently
cover actual parent/worker behavior. The driver tests include P0/P1/P2
mutations, cancellation, process death before and after GRANT, contention
with a second process, denial of publication, bounded orphan recovery,
unchanged active bytes on HIT and failure, cache corruption with recomputed
checksums (including an invalid pre-IFR-only runway distance), unset
elevation and GPA underflow cold/warm reuse, and unchanged legacy
contents/mtime. It also exercises P2 mutation during the individual CIFP
directory scans (including an AIRAC change and absent-to-present directory),
Windows lexical path classification independent of host OS, and checksummed
fractional TCH/elevation or non-binary32 GPA facts whose query is unchanged.
POSIX access denial and
rename denial are skipped if running as root; case variants are skipped on
case-insensitive filesystems. RLIMIT_FSIZE simulates a write failure, not
actual ENOSPC. Actual kernel ENOSPC, close/fsync fault injection, Windows
runtime path/junction/SMB/share behavior, abrupt death during rename, and
real-scenery time/size/parity are still separate verification gates.

# In-plugin cache revision (v1.17-wahltho.13)

The former worker/IPC design described below is historical. The provider
now runs synchronously inside BetterPushback on all three platforms, using
the Zibo port's selected-source metadata and snapshot/reuse architecture
(independent BPB implementation). A warm start inventories both CIFP
directories but checks only the first selected file per airport, retains
the prior cache without source-content reads, and performs no P1/P2 scan.
A miss seals actual content reads and rechecks the selected source plan
before atomic replacement. Directory membership remains bracketed.
Windows regular CIFP sources use wide pathname size/write-time metadata,
matching the Zibo cache's invalidation contract. A manual content replacement
that also preserves both size and last-write time is not detected by this
fast path; forcing a rebuild handles that exceptional case.
Special files and actual content reads retain full handle checks. macOS
and Linux use their existing native metadata checks. Changes during an
already validated warm snapshot are picked up on the next initialization.
The existing APT/CIFP parser, catalog ownership, stand lookup, saved route
format, parking-brake behavior and driving controller are unchanged.

## Metadata-only changes (v1.17-wahltho.14)

The Windows simulator test showed that an SMB read can update NTFS
ChangeTime without changing file size or last write time. Cache reuse
therefore compares source identity, provider/order, size and write time,
including the APT and AIRAC inputs, on all platforms. Actual read sealing,
candidate verification and publication revalidation retain strict metadata
comparison. The existing cache format and snapshot checksum are unchanged.
