# Native macOS and Docker Windows/Linux builds

## Prerequisites

- Native Xcode/AppleClang, CMake, Python 3, Bash, and rsync on the Mac.
- Docker with the reviewed local `bpb-cross` amd64 image. Its required ID is
  `sha256:75864ad8e87647a428ad15ad9d4727ff985882af5a4667f5b15038952c6f7b84`.
- Verified independent dependencies under `~/dev/BPB/deps`; see
  [deps/README.md](deps/README.md). Override with `BPB_DEPS_ROOT` (absolute path).
- GNU gettext and zip/unzip for release packaging.

The build never fetches a Docker image or runs apt, Qt/qmake, a dependency
rebuild, or a reference-library build. `Dockerfile.win-lin` records the
candidate Ubuntu 22.04 compiler recipe, not a new qualified image. See
[the toolchain provenance](deps/REBUILD.md) for reproduction limits.

## Commands

From the plugin source checkout inside the BPB project:

```bash
./deps/build_deps.sh verify
BPB_DRY_RUN=1 ./build_xpl.sh -fmt  # verify inputs and print commands only
BPB_DRY_RUN=1 ./build_release     # dry-run full release
./build_xpl.sh                    # native Mac only
./build_xpl.sh -f                 # native Mac, then pinned Windows/Linux container
./build_release                   # build all three and package local output
```

The last three commands actually build; run only after build approval.
`-m` and `-t` are propagated to both cross targets, `-n` notarizes only the
Mac build, `-h` prints help. `BPB_JOBS` optionally sets parallelism. `-f` on
Linux remains redundant (both cross targets already build). The release
entry point requires a Mac host and always builds all three; `-f` remains
accepted. It stages fresh XPLs and runtime assets, checks the extracted PO
keys against the tracked catalog without writing it, then creates the local
`BetterPushback/` directory and `BetterPushback_V<version>.zip`. Existing
package/ZIP and previous XPLs are retained below `.bpb-build/`. The validated
`deps/mingw-x64.cmake` is used for Windows. The mandatory
`deps/check_link_contract.py` gate runs on every linked XPL before stripping
and again on the final candidate bytes. A single-platform or full build uses
one fresh `.bpb-build/xpl.*` transaction; the Docker child cannot publish
outputs independently. All requested XPLs and package copies are promoted
together after their checks, with previous outputs retained under that
transaction's `previous/` directory and restored if a promotion move fails.
Build/audit/cross failures leave the previous qualified XPLs untouched. A
build lock prevents concurrent builds sharing the same CMake directories.

## Local release validation

The reviewed canonical V1.17-wahltho.14 ZIP lists 513 files. Its deployed
directory also has `readme.pdf` and `skunkcrafts_updater.cfg`, which are not
tracked inputs and were not shipped in the ZIP. They are intentionally not
imported into the new package. There is no access to `deploy/` during a build.
The release checks the locked canonical ZIP file-set fingerprint, the full
staging file list, and ZIP payload SHA-256 hashes. The local package/ZIP are
promoted only after these checks;
if a promotion move fails, the previous outputs are restored.

For packaging-only verification in a fresh separate scratch checkout,
`BPB_PACKAGE_ARTIFACTS_ROOT=/absolute/triple-build ./build_release` seeds
copies of all three XPLs in the private release stage, validates them and exercises packaging without
compiling. The ordinary `./build_release -f` instead builds all three from
source. Neither mode deploys. The package includes a third-party notice and
license inventory; **public distribution is blocked** pending corresponding
source, patch, static LGPL relink and remaining attribution/permission review.
`BPB_PUBLICATION=1` is explicitly rejected; notices alone are not clearance.

The canonical project mirrors to `~/dev/BPB/BetterPusbackMod-main` first,
including untracked support files, then re-executes there. CMake binary
directories are `.bpb-build/{mac-64,win-64,linux-64}`; output XPL locations
remain `{mac_x64,win_x64,lin_x64}/BetterPushback.xpl`. All output is local.
For `-n`, keep `notarize/user.make` in the local build checkout, not in Git.

From the already synced local workspace (or a dedicated isolated build
checkout) Windows/Linux can be built directly, using only two mounts:

```bash
docker run --rm --platform linux/amd64 --pull never --network none \
  -e BPB_SKIP_LOCAL_REEXEC=1 -e BPB_BUILD_ROOT=/work -e BPB_DEPS_ROOT=/deps \
  -v "$HOME/dev/BPB/BetterPusbackMod-main:/work/BetterPusbackMod-main" \
  -v "$HOME/dev/BPB/deps:/deps:ro" -w /work/BetterPusbackMod-main \
  sha256:75864ad8e87647a428ad15ad9d4727ff985882af5a4667f5b15038952c6f7b84 \
  bash ./build_xpl.sh
```

Add `-e BPB_DRY_RUN=1` to exercise this entry point without writing. No
common parent, old dependency checkout or Zibo tree is mounted. A standalone
build checkout without the outer workbench should be prepared on local disk
before running these commands; do not generate output in iCloud.

