#!/usr/bin/env python3
"""Compile isolated SDK-free transport fixtures. Never build/install BPB."""
import os
from pathlib import Path
import shlex
import subprocess
import sys
import tempfile
import time


ROOT = Path(__file__).resolve().parents[1]
SRC = ROOT / "src"
CAT = SRC / "airport_catalog"
TEST = ROOT / "tests"
CASES = """no-start bad-start early-start large empty hit progress absolute-warning busy prepare-fail publish-fail prepare-retry publish-retry
invalid lower-ident lower-icao heading-360 adopt-fail missing block async-block supervisor-death cancel-p2 death digest wrong-epoch wrong-nonce sequence overlong
truncated prepared-mismatch premature-done duplicate-ident forced-hit done-mismatch trailing duplicate bad-exit fragmented split-data
delayed-exit early-eof early-eof-fail postgrant async-postgrant""".split()


def build(compiler, output, sources, extra=()):
    subprocess.run([*compiler, "-std=c++11", "-O2", "-Wall", "-Wextra", "-Werror",
                    '-DBP_AIRPORT_CACHE_BUILD_ID="transport-fixture-v1"', "-I", str(SRC),
                    *map(str, sources), *extra, "-o", str(output)], check=True)


def alive(pid):
    result = subprocess.run(["ps", "-p", str(pid), "-o", "stat="], text=True,
                            capture_output=True, check=False)
    return result.returncode == 0 and bool(result.stdout.strip()) and not result.stdout.strip().startswith("Z")


def main():
    if sys.argv[1:] == ["--windows-compile"]:
        compiler = shlex.split(os.environ.get("MINGW_CXX", "x86_64-w64-mingw32-g++"))
        with tempfile.TemporaryDirectory(prefix="bpb-transport-win-") as temp:
            base = Path(temp)
            common = [CAT / (name + ".cpp") for name in ("protocol", "query_wire", "transport_win")]
            flags = ["-D_WIN32_WINNT=0x0602", "-pthread", "-lbcrypt"]
            build(compiler, base / "bpb-airport-cache.exe", common + [CAT / "worker_main.cpp",
                  TEST / "airport_cache_transport_fake_cache.cpp"], [*flags, "-municode"])
            build(compiler, base / "test.exe", common + [SRC / "airport_cache_service.cpp",
                  TEST / "airport_cache_transport_fake_adopt.cpp",
                  TEST / "airport_cache_transport_test.cpp"], flags)
        print("MinGW fake helper and parent compile/link passed; no Windows execution")
        return
    if sys.argv[1:]:
        raise SystemExit("usage: run_airport_cache_transport_tests.py [--windows-compile]")
    if os.name == "nt":
        raise SystemExit("POSIX runtime fixture; Windows native process acceptance is separate")
    compiler = shlex.split(os.environ.get("CXX", "c++"))
    with tempfile.TemporaryDirectory(prefix="bpb-transport-") as temp:
        base = Path(temp)
        for case in CASES + ["real helper", "fault helper"]:
            (base / case).mkdir()
        real = base / "real helper" / "bpb-airport-cache"
        fault = base / "fault helper" / "bpb-airport-cache"
        test = base / "test"
        common = [CAT / (name + ".cpp") for name in ("protocol", "query_wire", "transport_posix")]
        flags = ["-pthread"] + (["-ldl"] if sys.platform.startswith("linux") else [])
        build(compiler, real, common + [CAT / "worker_main.cpp",
              TEST / "airport_cache_transport_fake_cache.cpp"], flags)
        build(compiler, fault, common + [TEST / "airport_cache_transport_fault_worker.cpp"], flags)
        build(compiler, test, common + [SRC / "airport_cache_service.cpp",
              TEST / "airport_cache_transport_fake_adopt.cpp",
              TEST / "airport_cache_transport_test.cpp"], flags)
        args = [str(test), str(base), str(real.with_name("BetterPushback.xpl")),
                str(fault.with_name("BetterPushback.xpl"))]
        subprocess.run(args, check=True, timeout=60)
        subprocess.run(args + ["death"], check=True, timeout=10)
        for case in ("block", "async-block", "supervisor-death", "death"):
            worker, supervisor, group = map(int, (base / case / "prepared").read_text().split())
            assert group == supervisor and worker != supervisor
            deadline = time.monotonic() + 3
            while (alive(worker) or alive(supervisor)) and time.monotonic() < deadline:
                time.sleep(0.02)
            assert not alive(worker) and not alive(supervisor), (case, worker, supervisor)
        print("POSIX cancellation, parent death, process group and protocol fixtures passed")


if __name__ == "__main__":
    main()
