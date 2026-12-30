#!/usr/bin/env python3
"""Standalone mock SDK tests. No CMake, plugin build or X-Plane installation."""
import argparse
import os
from pathlib import Path
import platform
import subprocess
import sys
import hashlib
import tempfile

ROOT = Path(__file__).resolve().parents[1]
FLAGS = ["-std=gnu++17", "-UNDEBUG", "-Isrc", "-Isrc/imgui",
         *[f"-DXPLM{v}=1" for v in (200, 210, 300, 301, 303, 400, 411, 420)]]
SOURCES = ["tests/native_panel_test.cpp", "src/bp_panel.cpp",
           *[f"src/imgui/imgui{part}.cpp" for part in ("", "_draw", "_tables", "_widgets")]]
SYMBOLS = ["XPLMCreateWindowEx", "XPLMCreateTexture", "XPLMDestroyTexture",
           "XPLMDrawCalls", "XPLMTransformPush", "XPLMTransformPop",
           "XPLMTransformTranslate", "XPLMTransformScale"]


def run(cmd):
    subprocess.run(cmd, check=True, cwd=ROOT, timeout=120)


def check_imports():
    sys.path.insert(0, str(ROOT / "deps"))
    import check_link_contract as link

    linux = link.LINUX_UNDEFINED
    win = link.WIN_IMPORTS
    mac = link.pairs(link.MAC_COMMON)
    assert hashlib.sha256(("\n".join(sorted(linux)) + "\n").encode()).hexdigest() == link.LINUX_UNDEFINED_SHA256
    assert (len(linux), sum(map(len, win.values())), len(mac)) == (562, 502, 546)
    assert "DeviceIoControl" in win["kernel32.dll"]  # FSCTL_GET_REPARSE_POINT
    for symbol in ("glBegin", "glXGetProcAddress", "glewInit", "XPCreateWidget",
                   "XPLMSetGraphicsState", "XPLMBindTexture2d", "XPLMCreateWindowEx"):
        for present, allowed in (({symbol}, linux), ({symbol}, win["xplm_64.dll"]),
                                  ({("XPLM", "_" + symbol)}, mac)):
            try:
                link.subset(present, allowed, "native panel negative import")
            except link.ContractError:
                continue
            raise AssertionError(f"unexpected permitted import: {symbol}")
    assert "opengl32.dll" not in win and "xpwidgets_64.dll" not in win
    assert not any("opengl" in owner.lower() or "xpwidgets" in owner.lower() for owner, _ in mac)
    print("Native panel import policy passed", flush=True)


def main():
    check_imports()
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--deps", type=Path, default=Path.home() / "dev/BPB/deps")
    parser.add_argument("--sdk44", type=Path, help="SDK 4.4 root for the ABI check")
    parser.add_argument("--windows-vm", help="cross-compile and run in a Parallels Windows VM")
    parser.add_argument("--work", type=Path, help="temporary directory parent, shared for VM")
    args = parser.parse_args()
    win = bool(args.windows_vm) or platform.system() == "Windows"
    mac = not win and platform.system() == "Darwin"
    cxx = os.environ.get("CXX", "x86_64-w64-mingw32-g++" if args.windows_vm else "c++")
    flags = [cxx, *FLAGS, f"-DIBM={int(win)}", f"-DAPL={int(mac)}",
             f"-DLIN={int(not win and not mac)}"]
    if win:
        flags += ["-DXPLM=1", "-static"]
    if args.sdk44:
        run([*flags, "-DXPLM430=1", "-DXPLM440=1", "-fsyntax-only",
             "-I", args.sdk44.resolve() / "CHeaders/XPLM", "tests/native_panel_abi.cpp"])
        print("SDK 4.4 ABI passed", flush=True)
    with tempfile.TemporaryDirectory(dir=args.work) as tmp:
        exe = Path(tmp).resolve() / ("native.exe" if win else "native")
        run([*flags, "-I", args.deps.resolve() / "sdk/4.1.1/CHeaders/XPLM",
             *SOURCES, "-o", exe])
        cases = ["0", "124411", "124412", "124413", "124418", *SYMBOLS,
                 "124420 12440", "124519 12450", "125019 12500", ""]
        if args.windows_vm:
            shared = "\\\\Mac\\Home\\" + str(exe.relative_to(Path.home())).replace("/", "\\")
            script = "$ErrorActionPreference='Stop'; foreach ($case in @(" + ",".join(
                f"'{c}'" for c in cases) + ")) { if ($case) { $params = $case -split ' '; & '" + shared + "' @params } " \
                "else { & '" + shared + "' }; if ($LASTEXITCODE -ne 0) { exit 1 } }; exit 0"
            run(["prlctl", "exec", args.windows_vm, "powershell.exe", "-NoProfile",
                 "-NonInteractive", "-Command", script])
        else:
            for case in cases:
                run([exe, *case.split()])
        print(f"Native panel: {len(cases)} cases passed")


if __name__ == "__main__":
    main()
