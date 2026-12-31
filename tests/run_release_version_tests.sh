#!/bin/sh
set -eu

test_dir=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
repo_dir=$(CDPATH= cd -- "$test_dir/.." && pwd)
test_work=$(mktemp -d "${TMPDIR:-/tmp}/betterpushback-release-version.XXXXXX")
trap 'rm -rf "$test_work"' EXIT HUP INT TERM
test_bin="$test_work/version-test"
cmake -DTEST_WORK="$test_work" -P "$test_dir/release_version_test.cmake"

# cfg.cpp consumes the same header; verify both C and C++ compilation.
cc -std=c99 -Wall -Wextra -Werror -I"$repo_dir/src" -I"$test_work" \
    "$test_dir/release_version_test.c" -o "$test_bin"
"$test_bin"
c++ -x c++ -std=c++11 -Wall -Wextra -Werror -I"$repo_dir/src" -I"$test_work" \
    "$test_dir/release_version_test.c" -o "$test_bin"
"$test_bin"

if [ "${1:-}" = "--check-upstream" ]; then
    latest=$(gh api repos/olivierbutler/BetterPusbackMod/releases/latest --jq .tag_name)
    "$test_bin" "$latest"
fi
