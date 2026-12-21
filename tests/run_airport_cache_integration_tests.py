#!/usr/bin/env python3
"""Exercise the production initializer and pinned library with an isolated airport."""
import hashlib
import os
from pathlib import Path
import platform
import subprocess
import tempfile

repo = Path(__file__).resolve().parents[1]
library = Path(os.environ.get("BPB_TEST_LIBACFUTILS", repo.parent / "libacfutils"))
mac = platform.system() == "Darwin"
platform_name = "mac" if mac else "linux"
archive = library / "qmake" / ("mac64" if mac else "lin64") / "libacfutils.a"
iconv = library / "libiconv" / f"libiconv-{platform_name}-64/lib/libiconv.a"
assert archive.is_file() and iconv.is_file(), "Set BPB_TEST_LIBACFUTILS to the pinned built library"
source = (repo / "src/xplane.c").read_text()
start = source.index("static bool_t\ninit_airport_database(void)")
end = source.index("static bool_t\nbp_priv_enable(void)", start)
assert "if (!init_airport_database())\n        goto errout;" in source[end:]


def write(path, content):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(content)


def snapshot(root):
    return {str(p.relative_to(root)): (p.stat().st_ino, p.stat().st_mtime_ns,
        hashlib.sha256(p.read_bytes()).hexdigest()) for p in root.rglob("*") if p.is_file()}


with tempfile.TemporaryDirectory(prefix="bpb-airport-cache-integration-") as temp:
    temp = Path(temp).resolve()
    (temp / "airport_cache_init.inc").write_text(source[start:end])
    binary = temp / "cache-test"
    subprocess.run([os.environ.get("CC", "cc"), "-std=gnu11", "-D_GNU_SOURCE", f"-DAPL={int(mac)}",
        "-DIBM=0", f"-DLIN={int(not mac)}", "-D_LACF_WITHOUT_XPLM",
        f"-I{library / 'src'}", f"-I{repo / 'src'}", f"-I{temp}",
        str(repo / "tests/airport_cache_integration_test.c"),
        str(repo / "src/airport_cache_manifest.c"), str(archive), str(iconv),
        "-lcurl" if mac else "-l:libcurl.so.4",
        "-lz", "-lm", "-pthread", "-o", str(binary)], check=True)
    root = temp / "Physical simulator"
    alias = temp / "Launch alias one"
    alias2 = temp / "Launch alias two"
    root.mkdir()
    alias.symlink_to(root, target_is_directory=True)
    alias2.symlink_to(alias, target_is_directory=True)
    apt = root / "Custom Scenery/Test Airport/Earth nav data/apt.dat"
    write(apt, "I\n1200 Synthetic test data\n\n1 100 0 0 KZZZ Test Airport\n"
        "1302 icao_code KZZZ\n1302 datum_lat 40.0\n1302 datum_lon -100.0\n"
        "100 45 1 1 0.00 0 3 0 09 40.0000 -100.0100 0 0 3 0 0 0 "
        "27 40.0000 -99.9900 0 0 3 0 0 0\n"
        "1300 40.0010 -100.0000 90 gate jets Test Gate\n99\n")
    write(root / "Custom Scenery/scenery_packs.ini", "I\n1000 Version\nSCENERY\n"
        "SCENERY_PACK Custom Scenery/Test Airport/\n")
    write(root / "Global Scenery/Global Airports/Earth nav data/apt.dat", "I\n1200 Test\n99\n")
    nav = root / "Resources/default data/earth_nav.dat"
    write(nav, "I\n1200 Version - data cycle 2601, synthetic\n")
    approach = [" "] * 38
    approach[4] = "RW09"
    approach[28] = "-300"
    write(root / "Resources/default data/CIFP/KZZZ.dat", "APPCH:" + ",".join(approach) + "\n")

    def run(path):
        output = subprocess.check_output([str(binary), str(path)], text=True)
        print(output, end="")
        return output

    cache = root / "Output/caches/BetterPushbackAirports.cache"
    output = run(root)
    assert "manifest missing" in output and "manifest written" in output
    assert (cache / "index.dat").stat().st_size > 0
    assert str(root) in (cache / "apt_dats").read_text()
    sentinel = cache / "must-survive-warm-start"
    sentinel.write_text("warm reuse")
    initial = snapshot(cache)
    for launch in (alias, alias2):
        output = run(launch)
        assert "manifest matched" in output and "manifest unchanged" in output
        assert snapshot(cache) == initial, "Warm alias caused a rewrite/rebuild"
    with apt.open("a") as data:
        data.write("\n")  # size changes even within the same timestamp second
    output = run(root)
    assert "manifest inputs changed" in output and "manifest written" in output
    assert not sentinel.exists()
    sentinel.write_text("AIRAC rebuild")
    write(nav, "I\n1200 Version - data cycle 2602, synthetic\n")
    output = run(alias)
    assert "manifest matched" in output and "manifest written" in output
    assert not sentinel.exists()
    assert (cache / "airac_cycle").read_text() == "2602"

    # Cache invalidation failure and a genuine library initialization failure.
    (cache / "scenery_inputs_v1").unlink()
    (cache / "version").unlink()
    (cache / "version").mkdir()
    output = subprocess.check_output([str(binary), str(root), "failure"], text=True)
    assert "Unable to invalidate the stale" in output
    (cache / "version").rmdir()
    (root / "Resources/default data/CIFP/KZZZ.dat").unlink()
    (root / "Resources/default data/CIFP").rmdir()
    output = subprocess.check_output([str(binary), str(root), "failure"], text=True)
    assert "library initialization failed" in output
    print("Airport cache integration: invalidation and library failure returned without aborting")

print("Airport cache integration: real library cold build, two warm aliases, scenery and AIRAC rebuild passed")
