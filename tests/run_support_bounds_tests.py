#!/usr/bin/env python3
"""Compile the support boundary checks without a plugin build or simulator."""
import argparse
import os
from pathlib import Path
import subprocess
import sys
import tempfile


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--deps", type=Path, default=Path(
        os.environ.get("BPB_DEPS_ROOT", Path.home() / "dev/BPB/deps")))
    parser.add_argument("--emit-windows", type=Path)
    parser.add_argument("--sanitize", action="store_true")
    args = parser.parse_args()
    root = Path(__file__).resolve().parents[1]
    win = sys.platform == "win32" or args.emit_windows is not None
    mac = sys.platform == "darwin" and not win
    cc = os.environ.get("CC", "x86_64-w64-mingw32-gcc" if args.emit_windows
                        else "gcc" if win else "cc")
    flags = ["-std=gnu11", "-DDEBUG", "-D_GNU_SOURCE", "-DXPLM200=1",
             "-DXPLM210=1", "-DXPLM300=1", "-DXPLM400=1", "-Isrc",
             f"-DAPL={int(mac)}", f"-DIBM={int(win)}",
             f"-DLIN={int(not mac and not win)}",
             f"-I{args.deps / 'sdk/4.1.1/CHeaders/XPLM'}",
             "-ffunction-sections", "-fdata-sections",
             "-Wno-deprecated-declarations",
             "-Wl,-dead_strip" if mac else "-Wl,--gc-sections"]
    platform = "win-64" if win else "mac-64" if mac else "linux-64"
    flags += [f"-I{args.deps / platform / 'curl/include'}"]
    libraries = []
    if win:
        flags += ["-DUNICODE", "-D_UNICODE", "-D__USE_MINGW_ANSI_STDIO=1",
                  "-DCURL_STATICLIB", "-DXPLM=1", "-D_WIN32_WINNT=0x0602",
                  "-static"]
        libraries = [str(args.deps / platform / lib) for lib in (
            "curl/lib/libcurl.a", "openssl/lib/libssl.a",
            "openssl/lib/libcrypto.a", "zlib/lib/libz.a")]
        libraries += ["-lbcrypt", "-ladvapi32", "-lcrypt32", "-liphlpapi",
                      "-lsecur32", "-lwldap32", "-lws2_32"]
    if args.sanitize:
        flags += ["-fsanitize=address,undefined", "-fno-sanitize-recover=all"]
    modules = ("avl base64 config dataref dataref_registry fs geom "
               "icao_locale list log math_support riff rng strings")
    with tempfile.TemporaryDirectory() as tmp:
        exe = args.emit_windows or Path(tmp) / ("bounds.exe" if win else "bounds")
        subprocess.run([cc, *flags, "tests/support_bounds_test.c",
                        *(f"src/support/{m}.c" for m in modules.split()),
                        *libraries, "-lm", "-o", str(exe)], cwd=root, check=True)
        if not args.emit_windows:
            subprocess.run([str(exe), tmp], check=True)


if __name__ == "__main__":
    main()
