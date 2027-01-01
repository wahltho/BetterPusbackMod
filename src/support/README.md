# Private BPB support modules (migration P1-P4)

These are the private support modules enabled in the P5 plugin. Do not mix
the old and the new dataref registry, container, or RNG owners in one plugin.
P1-P5 adaptations are by wahltho (2026); individual source notices record
the contributor without replacing the original copyright notices.

## Provenance

The public BPB CDDL license in ../../COPYING applies to these extracted
modules. Preserve the individual notices and the Zibo and BPB reference
provenance when distributing them.

* Zibo X-RAAS compatibility and geometry: private Zibo checkout commit
  `0b0dff226437b8d64eca72b6d4f2f4f376f21646`,
  `zibomod/raas/xraas_compat.h`, `xraas_geom_local.c/.h`. Clock and
  dataref candidates `xraas_time` and `xraas_dr` were compared; BPB needs
  the unsigned realtime/monotonic/QPC and double/array/registration
  contracts, respectively.
* BPB reference: libacfutils `2b10d83b78b8dc6f9a8e94bcfea0d4d3c9b85413`.
  The differing geometry expressions, extra geometry functions, math,
  allocation, assertions, clock, and log format come from this reference.
  The intrusive AVL/list algorithms, file/path and parser helpers, dataref
  conversions and SDK callback/notification logic, config FILE parser and
  Base64 helper, ACF property reader, PO parser, locale tables, and CRC64
  RNG are extracted from the corresponding reference modules. The unused
  command registry, gzip/buffer config API and general lib dependencies
  are not carried forward.
* P4 audio and RIFF helpers derive from
  the same pinned BPB reference. The embedded MPEG Layer III decoder
  derives from Fabrice Bellard and Martin J. Fiedler (LGPL 2.1 or later);
  retain its individual source notices and satisfy its distinct static-link
  distribution requirements. No product or third-party audio assets were
  changed.
* The BPB MP3 frame-loader (`mp3_pcm.c/.h`) is CDDL-1.0; the adapted
  standard-libc shim retains its original public-domain provenance. The
  legacy `minimp3.c/.h` decoder remains LGPL-2.1-or-later.

Use the BPB-specific aliases and the single plugin CRT. Do not install
`acfutils/` shadow headers. Include private headers by path, not by adding
the support directory to the system include search path. The eventual
product target must use the same release assertion profile as the pinned
reference library; in particular, list C assertions must remain active
when DEBUG and NDEBUG are both defined.

## Verification

`python3 tests/run_support_differential_tests.py --oracle /path/to/pinned/libacfutils`
builds separate temporary reference and replacement test executables. It
does not build the plugin. Optional `--sdk`, `--arch x86_64` (macOS),
`--release` (no DEBUG), `CC`, `CXX`, `BPB_TEST_CFLAGS` and
`BPB_TEST_LDLIBS` select the test environment.

The runner checks the source pin, compares numerical, config, filesystem,
translation, clock, log, RNG, and SDK-call traces, and compiles the replacement
C/C++ headers against sizes, alignments, and offsets emitted by the oracle.
The SDK mock is below the adapter, not a stub of the adapter.

P4 audio/graphics/codec verification (generate fixtures once outside iCloud):

```sh
python3 tests/generate_support_mp3_fixtures.py "$HOME/dev/BPB/p4-dry"
python3 tests/run_support_p4_tests.py --deps "$HOME/dev/BPB/deps" \
    --codec-fixtures "$HOME/dev/BPB/p4-dry" --arch arm64
```

Use the corresponding macOS x86_64, Linux, and MinGW cross configurations;
see `deps/README.md`. The P4 runner compares all packaged audio clips against
the original decoder/OpenAL wrapper, compares valid MP3 frame PCM against
the original frame decoder (not the faulty legacy loader), checks invalid
input, and uses SDK/OpenAL spies.
`tests/support_p4/CMakeLists.txt` compiles the explicit support-source list
against the independent hash-locked dependency targets, including the
two's-complement compiler option for the retained fixed-point MP3 decoder.

## Boundary checks

Run `python3 tests/run_support_bounds_tests.py --sanitize` on macOS and
Linux. For Windows, run without sanitizers in the Windows environment, or
use the project MinGW toolchain with `--emit-windows PATH.exe` and execute
the result on Windows with a fresh empty scratch directory as argument.
Compilation alone does not count as execution.

The boundary tests complement the pinned reference traces. They cover
SDK array ranges and size queries, text and configuration parsing, Base64,
paths and directory creation, invalid geometry, unaligned RIFF data,
container ownership and deterministic CRC/RNG behavior. The audio checks
include malformed PCM, Opus link changes and cleanup after OpenAL failures.
The ACF reader and outline have a separate `run_aircraft_file_tests.py` gate.

The intrusive containers, registry and CRC/RNG still require a single owner
and valid object lifetimes. Allocation helpers intentionally fail fast on
out-of-memory. Callers must supply the documented buffer capacities; SDK
providers must honor the requested write limits. Tests use SDK and OpenAL
spies and do not replace the product link audit or simulator acceptance.
