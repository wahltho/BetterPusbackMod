#!/usr/bin/env python3
"""Exercise the local ACF, preferences and translation readers."""
import os
from pathlib import Path
import subprocess
import sys
import tempfile

root = Path(__file__).resolve().parents[1]
deps = Path(os.environ.get("BPB_DEPS_ROOT", Path.home() / "dev/BPB/deps"))
mac = sys.platform == "darwin"
win = sys.platform == "win32"
flags = ["-std=gnu11", "-D_GNU_SOURCE", "-DDEBUG", "-DXPLM200=1", "-DXPLM210=1",
         "-DXPLM300=1", "-DXPLM400=1", f"-DAPL={int(mac)}", f"-DIBM={int(win)}",
         f"-DLIN={int(not mac and not win)}", "-Isrc",
         f"-I{deps / 'sdk/4.1.1/CHeaders/XPLM'}", "-ffunction-sections",
         "-fdata-sections", "-Wl,-dead_strip" if mac else "-Wl,--gc-sections"]
if win:
    flags += ["-DUNICODE", "-D_UNICODE", "-D__USE_MINGW_ANSI_STDIO=1", "-static"]
platform = "mac-64" if mac else "win-64" if win else "linux-64"
flags += [f"-I{deps / platform / 'curl/include'}"]
curl = []
if win:
    flags += ["-DCURL_STATICLIB"]
    curl = [str(deps / platform / lib) for lib in (
        "curl/lib/libcurl.a", "openssl/lib/libssl.a", "openssl/lib/libcrypto.a",
        "zlib/lib/libz.a")]
    curl += ["-lbcrypt", "-ladvapi32", "-lcrypt32", "-liphlpapi", "-lsecur32",
             "-lwldap32", "-lws2_32"]
common = [f"src/support/{name}.c" for name in ("avl", "log", "strings")]
aircraft = sorted((root / "objects/override").glob("*.acf"))
with tempfile.TemporaryDirectory() as folder:
    tmp = Path(folder)
    exe = tmp / ("acf-test.exe" if win else "acf-test")
    for test, sources, files in (
        ("aircraft_file", ["src/acf_outline.c", "src/support/aircraft_file.c",
                           "src/support/geom.c", "src/support/math_support.c"], aircraft),
        ("support_input", ["src/support/config.c", "src/support/base64.c",
                           "src/support/translate.c"], sorted((root / "data/po").glob("*/strings.po"))),
    ):
        subprocess.run([os.environ.get("CC", "gcc" if win else "cc"), *flags,
                        f"tests/{test}_test.c", *sources, *common, *curl, "-lm", "-o", str(exe)],
                       cwd=root, check=True)
        subprocess.run([str(exe), str(tmp / "fixture"), *map(str, files)],
                       cwd=root, check=True)
