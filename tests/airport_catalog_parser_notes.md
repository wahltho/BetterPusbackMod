# B1 parser provenance and dry-test evidence

Scope: `apt_parser.cpp`, `cifp_facts.cpp`, `parser_private.hpp` and these
standalone tests. No changes to the common structures, production adapter,
cache transport, source selection, build scripts, user simulator data or
route caches. CDDL-1.0, see `COPYING`. The worker parser has no SDK or
libacfutils includes or linked dependencies.

## Provenance

Legacy pin: libacfutils `2b10d83b78b8dc6f9a8e94bcfea0d4d3c9b85413`,
CDDL-1.0, Copyright 2023 Saso Kiselkov. Adjacent Zibo reference pin:
`9ac0016052184cf6d42ed44072549a2a946a8241`. DATGEN source-cache history:
`9f10159d`. No private Zibo/FMS implementation is copied; the portable
reader/block/CSV patterns are independently implemented. The exact
geometry subset is derived from the pinned CDDL libacfutils source, not
from an assumed equivalent of the Zibo compatibility layer.

| B1 function(s) | Reference (pin above) | License / reuse |
|---|---|---|
| `Reader::next`, `parse_apt` outer loop, `Block::finish` | Zibo `zibomod.cpp:24180-24365`, `B738DatgenAptReader`, `B738_datgen_parse_apt_file`; legacy `airportdb.c:1548-1699` | Independently written bounded chunk reader and block loop; no reuse of private source text. Legacy CDDL row policy adapted. |
| `space`, `trim`, `split`, `prefix` | Zibo `zibomod.cpp:23156-23185`; legacy `parser_funcs.h:49-66`, `helpers.c:650-705` | Independent ASCII trim and delimiter reader; exact literal-space/CSV legacy semantics. |
| `Numeric::*` | Legacy `airportdb.c:829-920,1209-1315,1330-1392,1705-1794,1810-1923` | Independent use of explicit per-call C numeric locale and classic decimal formatting; no locale mutation. |
| `valid_lat`, `valid_lon`, `valid_elev`, `valid_heading`, `heading`, `relative_heading`, `runway_id`, `valid_runway_id`, `valid_icao`, `hard_surface`, `pair_id`, `valid_end`, `valid_pair` | Legacy `helpers.h:90-235`, `helpers.c:194-208,312-342,379-439`; `airportdb.c:439-465,557-584,1115-1137,1209-1315` | CDDL-derived validation, ID normalization and acceptance policy. |
| `rad`, `deg`, `sq`, `ecef`, `sub`, `add`, `neg`, `norm`, `unit`, `set_abs`, `dot`, `dir_heading`, `Fpp::init`, `Fpp::project` | Legacy `geom.c:38-78,115-155,227-281,536-543,829-892,1371-1388,1497-1595,1680-1716,1749-1773`; `geom.h:151-158`, `perf.h:49-50`; Zibo `raas/xraas_geom_local.c` (inspected, not imported) | CDDL geometry port of the needed pinned arithmetic and operation order only; no polygons or simulator geometry changes. |
| `Block::start`, `Block::finish`, `metadata`, `runway`, `ramp` | Legacy `airportdb.c:655-688,765-920,1209-1392,1462-1540,1548-1699`; `airportdb.h:179-235,261-287` | CDDL-derived independent C++ block/row implementation, no name/country/frequency policy needed for BPB. |
| `RwyGeometry::RwyGeometry`, `along`, `fuzzy`, `vgsi` | Legacy `airportdb.c:925-1102,2750-2809,2844-2867` | CDDL-derived direct matching/fallback rules, fixed first-load projection, displaced thresholds, signed lateral comparison and else-if order. |
| `parse_cifp` | Zibo `fms.inc:65993ff`, `B738_fms_datgen_cifp_evidence` (field extraction pattern only); legacy `airportdb.c:1810-1923` | Independent CSV parsing, CDDL-derived legacy prefix/field/range policy, no FMS-specific code. |
| `eligible`, `reload_name`, `project_catalog`, `copy` | Legacy `airportdb.c:389-397,1115-1137,1209-1315,1330-1392,1705-1794,1810-1923,2502-2608` | CDDL-derived post-cache write/reread interpretation, independent compact projection. |

Reference SHA256 at inspection:

| File | SHA256 |
|---|---|
| Zibo `zibomod/zibomod.cpp` | `887316db464b5cf3c4b8d368fbebafb9d727c7828dafe7de2d1a1dbb6292b73f` |
| Zibo `zibomod/fms.inc` | `1fb53a460560d15a6537754e472356fe617a7c084401bc8a9b374c7ae597c5c0` |
| Zibo `zibomod/raas/xraas_geom_local.c` | `b60aa08be9a2944ec96f8534858505aa21a26162733b84976d3ee2db44463c60` |
| Legacy `src/airportdb.c` (both source and build checkout) | `0013f28b4b492d3c9bc7807754accece24abeacbbd240a202b16512544ae86ea` |
| Legacy `src/geom.c` | `6e9d84f2972aa5e4044ccaf34f1955daabb1b43e5f9c4a83e024b76fb281488a` |
| Legacy `src/helpers.c` | `90b41ecb10b5f5e5ae164963dab747ee211f658a14ba8e4f6b1d999d88636db4` |
| Legacy `src/acfutils/helpers.h` | `5fab393a021816923a74d41ae716300d25c25726d950e5d90decbe72db29ab8c` |

## Interface and limits

`parse_apt` adds first accepted ident candidates, in input-file order. A
failed file does not publish partially parsed candidates. `parse_cifp`
replaces facts only after successful EOF. Both take an already opened
`FILE *`; source identity, close/error handling and metadata revalidation
remain the caller's responsibility. A successful parse can return a
bounded diagnostic in `error` for an ignored malformed record. A short
`APPCH:` still sets the approach flag. Overlong (>1 MiB) or NUL-containing
records and I/O errors fail preparation. `project_catalog` produces raw
tile lat/lon then ident order, with contiguous ranges in ramp-name order.

Legacy `ramp_start_t::hdgt` is a **float** on both sides of legacy text
serialization, despite binary64 in the B1 image. The real PHLI fixture
exposed this before correction (e.g. 14.2 vs 14.199999809265137).
Both float promotion steps are now reproduced. APT/CIFP facts retain
original binary64 values except where the legacy field itself is float.

Exceptional cases for cross-stage review: the APT runway validator allows
NaN threshold elevation as in the pinned source; CIFP may replace it with
a valid integer before projection. If still nonfinite for an IFR record,
the parser fails explicitly instead of the legacy writer assertion.
The cache codec must not silently reject a recoverable pre-CIFP NaN or
lose a valid GPA override that rounds to zero on float underflow. Reversed
runway pairs use first unique pair semantics as reviewed; pathological
non-transitive comparator cases of the original AVL duplicate lookup are
not exhaustive. Undefined-input cases (overlong CIFP identifiers, NUL,
legacy asserted geometry, malformed code tokens) are not crash-parity
requirements. No corrections to normal source selection are implied.

## Standalone verification (2026-12-22)

Host macOS 27.2.1 arm64, Apple clang 21.0.0. Existing universal static
archive at `~/dev/BPB/libacfutils/qmake/mac64/libacfutils.a`, SHA256
`2ca607b65e8ccdb4932014446316f2496462175f14a6950b1dc2d24e06cf3ed3`.
No library or plugin build. The runner links the oracle against this
archive, calls `adb_recreate_cache`, then opens each raw tile in an isolated
warm DB. Separately it compiles the actual `src/airport_catalog.cpp` and
calls `adopt_image`, `bp_airport_catalog_visit_near` and
`bp_airport_catalog_get_ramp`. The actual production `hash_string` and
`gate_identity_hash` definitions are extracted into a temporary test
include, verified byte-identical to BPB `fdf9f8f400259546812138b673ada0a9e01c5323`,
and linked into both oracle and adapter harness. No Python query or hash
implementation remains. Double comparisons include signed-zero bits.

Command (temporary fixture copies only):

```sh
python3 tests/run_airport_catalog_parser_tests.py \
  --legacy-dir "$HOME/dev/BPB/libacfutils" --real-root "$HOME/X-Plane 12" --sanitize
```

Observed: parser unit tests and read failure passed with AddressSanitizer
and UndefinedBehaviorSanitizer; Windows x64 MinGW and macOS x86_64
standalone C++11 syntax checks passed. Inventory matches for 17 synthetic
airports / 6 ramps and 6 selected actual airports / 213 ramps. The actual
production adapter matches 7/7 actual and 10/10 synthetic queries including
equal-distance ident order, boundary relink suppressing `NEIGH`, dateline
no-wrap and airport-free location. One adapter regression was found and
reported to the integration owner: `Q 0.9999999999999999 15` originally
returned `ULPEDGE` from the new adapter while the legacy query returned none. The legacy
computes `floor(query + offset)` for every tile, not `floor(query) + offset`.
The reviewed nine-cell indexing must use the actual requested tile
coordinates. The integration owner corrected this; the regression is
retained and the final full runner exited 0. The production adapter is
owned separately and has not been edited in B1. Adapter source SHA256 at
the passing test:
`242f2d5d814660da00ff3c2f20d7bcc14fb9d5fe22e0f4ac1aebe26ef8007244`.
Production gate hash slice SHA256:
`4dab1191228ced439cb744846775f3c357740de2a103ea05aa22b43dc86579f8`.

Actual source fixture: selected real global APT blocks plus custom EFOU
override. All actual selected airports and ramp names/poses are compared:
BGGH 16, BGTL 9, CYLW 14, EFOU 29, KSEA 134, PHLI 11. This is not a full
local or remote airport inventory, real saved-route recall, native Windows
or Linux runtime test, or a plugin performance/acceptance result. The
fixture sources are copied read-only, with identity/metadata checks around
the copy. The local EFOU source changed between earlier and later runs;
the following hashes refer to the final, separately captured fixture.

| Fixture | SHA256 |
|---|---|
| Synthetic custom APT | `307728c1170413fdce5d6077ea2ce6c2bb220142918495f63840dd5f9442ae28` |
| Synthetic default APT | `e8fceb57f2d445f1c591fbc6da25e0598fd23cfcdb7fad3ecbf393f48bad9b4d` |
| Synthetic ordinary default CIFP (`APPCH` nonmatching) | `e31ef63699a9363eb95b1e71b507939271e7b34211fd8a7a0b0be2dbc865f2da` |
| Synthetic `NOIFR` custom | `caa892eb645f66cb0b9b4aeb0af7ce39b677e007b22f5a344b5a487b5d5b383c` |
| Synthetic `ELEV` default | `46036c1f6fb77758d05543aa1e5751f57d57ec584e6374331ef2e08018185430` |
| Synthetic `RESTORE` default | `e590f991701abc6a41764cd2098edea396a013bf03577ba834f14475a191bf7c` |
| Synthetic `TCHFIX` default | `7e7c4bdc639a91f0b3253aa51d69395e8889925bf89b69a4b94eae60dadac106` |
| Actual extracted custom EFOU APT | `276f15315c1940b1471ea60fb394ca8e5193d1b49ec6b8e291632bfe51ec1075` |
| Actual extracted global APT | `019f83485895fe190e7d1ce447e20392b7713df59f5ae067be63f299a834e299` |
| Actual custom CIFP BGGH | `64c400f24b014250820bc282acebb5ccd8fb2bf4674929eea338838d3c0f768d` |
| Actual custom CIFP BGTL | `775c07a6715e3af6325a62ab3f1a2958ab9bcee2bce5d2d2cff42dab56a79c21` |
| Actual custom CIFP CYLW | `24bda698773e9e33b752c1d815200911769510af23c6866fda073c4ab02c73ac` |
| Actual custom CIFP EFOU | `f47a94d847c22167064b4e21c2b0052a9c370cf751c18be8eefda1d2e9d576b0` |
| Actual custom CIFP KSEA | `c05fc1c7de8ea22bafa8f7bfad496b29227063bde0091e852f41e95701e87a05` |
| Actual custom CIFP PHLI | `aa3ca58f557d79ce6deab0364a1c58c1443405d70716cf6d2a975b31e7de6de7` |
| Actual default CIFP BGGH | `12a28cb07de0d2a305faa0eddc6c3c6d42c0f80e62de9e7c9cdc8a78e7aa3e50` |
| Actual default CIFP BGTL | `a11d4d98b4875c8bbbf7c2e0705ecd724b623672da65d9f516195a5fb3d6c577` |
| Actual default CIFP CYLW | `f89a4c683fcfa4f6440cb64476c2758a41d8b613ff7c3836ba1b08946e1aefaa` |
| Actual default CIFP EFOU | `045cfcfaef42ecd24abdbbaf6dca5a8a15540440971397b29fc4f6ba89440192` |
| Actual default CIFP KSEA | `7713f698dbb098524a93cd39f46f78803c34ad425a079269b2d00acbf762363a` |
| Actual default CIFP PHLI | `b5b666cd2ecae491093ae859f959585f568cfb8e922c018a31412fde7a757454` |

All fixture digests are also emitted by the runner. No actual APT/CIFP
contents, generated legacy cache or private aircraft data are checked in.
