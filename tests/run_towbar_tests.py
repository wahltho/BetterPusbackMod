#!/usr/bin/env python3
"""Frozen standard-tug source, packaged asset and articulated host tests."""
import os
from pathlib import Path
import subprocess
import tempfile

from towbar_source import without_towbar
import run_pushback_speed_tests as fixture

repo = Path(__file__).resolve().parents[1]
base = "b51c77b445f4f52916c8b19dd1962bdab42fa406"
for path in ("src/bp.c", "src/tug.c", "src/tug.h", "src/cfg.cpp", "src/cfg.h"):
    original = subprocess.check_output(["git", "show", f"{base}:{path}"],
                                       cwd=repo, text=True)
    assert without_towbar((repo / path).read_text()) == original, path

tug = repo / "objects/tugs/TEVY-Towbar.tug"
cfg = {line.split()[0]: line.split()[1:] for raw in (tug / "info.cfg").read_text().splitlines()
       if (line := raw.split('#')[0].strip())}
assert cfg["lift_type"] == ["towbar"] and cfg["lift_height"] == ["0"]
for name in ("tug_obj", "engine_snd", "engine_snd_inside", "beeper_snd", "beeper_snd_inside"):
    assert (tug / cfg[name][0]).is_file(), name
obj = (tug / cfg["tug_obj"][0]).read_text()
texture = next(line.split()[1] for line in obj.splitlines() if line.startswith("TEXTURE\t"))
assert (tug / "liveries/generic.livery" / texture).is_file()
assert all("bp/anim/" + dr in obj for dr in ("towbar_yaw_deg", "towbar_pitch_deg",
    "front_drive", "rear_drive", "front_steer", "vehicle_lights", "reverse_lights",
    "hazard_lights", "beacon_flash", "cradle_lights"))

with tempfile.TemporaryDirectory(prefix="bpb-towbar-") as temp:
    tmp = Path(temp)
    common = [os.environ.get("CC", "cc"), "-std=c99", "-O2", "-Wall", "-Wextra", "-Werror",
              f"-I{repo / 'src'}", f"-I{tmp}"]
    exe = tmp / "kinematics"
    subprocess.run([*common, str(repo / "tests/towbar_kinematics_test.c"),
                    "-lm", "-o", str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
    fixture.prepare(tmp, None, False)
    lib = repo.parent / "libacfutils"
    exe = tmp / "routes"
    subprocess.run([*common, "-DDEBUG", "-D_GNU_SOURCE", "-DAPL=0", "-DIBM=0", "-DLIN=1",
        "-DXPLM200=1", "-DXPLM300=1", "-DXPLM400=1",
        f"-I{lib / 'src'}", f"-I{lib / 'SDK/CHeaders/XPLM'}",
        str(repo / "tests/towbar_route_test.c"), str(lib / "src/list.c"),
        "-lm", "-o", str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
print("Standard tug sources frozen; towbar asset and motion tests passed")
