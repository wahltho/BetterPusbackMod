"""Use real rsync in isolated installations, never a simulator directory."""
from pathlib import Path
import os
import subprocess
import tempfile


script = Path(__file__).resolve().parents[1] / "install_xplane.sh"
files = [Path(p, "BetterPushback.xpl") for p in ("mac_x64", "lin_x64", "win_x64")]
files += [Path(name) for name in ("USER_GUIDE.md", "TELEMETRY.md", "THIRD_PARTY_NOTICES.md")]
files += [Path("objects/wing_walker/wing_walker.obj")]

with tempfile.TemporaryDirectory(prefix="bpb-install-") as tmp:
    root = Path(tmp)
    package = root / "new package"
    local = root / "local X-Plane/BetterPushback"
    remote = root / "remote X-Plane/BetterPushback"
    backups = root / "local backups"

    def run(*options, ok=True):
        result = subprocess.run([str(script), "--both", "--package", str(package),
                                 "--local-root", str(local), "--remote-root", str(remote),
                                 "--backup-root", str(backups), *options],
                                capture_output=True, text=True)
        assert (result.returncode == 0) == ok, (result.stdout, result.stderr)
        return result.stdout

    for dest in (package, local, remote):
        for relative in files:
            path = dest / relative
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(b"new" if dest == package or relative == files[0] else b"old")
        (dest / "plg_exclude.cfg").write_text(str(dest))
    (remote / files[-1]).unlink()
    unchanged = (local / files[0]).stat()
    assert "6 changed" in run()
    assert "6 changed" in run("--dry-run")
    assert not backups.exists() and (local / files[1]).read_bytes() == b"old"
    (remote / files[2]).unlink()
    run("--apply", ok=False)
    assert not backups.exists() and (local / files[1]).read_bytes() == b"old"
    (remote / files[2]).write_bytes(b"old")
    # Identical size and timestamp must not hide a changed binary.
    stamp = (package / files[1]).stat().st_mtime_ns
    os.utime(local / files[1], ns=(stamp, stamp))
    assert run("--apply").count("SHA-256 verified") == 2
    backup, = backups.iterdir()
    for name, dest in (("local", local), ("remote", remote)):
        for relative in files:
            assert (dest / relative).read_bytes() == b"new"
            copy = backup / name / relative
            if relative == files[0] or (dest == remote and relative == files[-1]):
                assert not copy.exists()
            else:
                assert copy.read_bytes() == b"old"
        assert (dest / "plg_exclude.cfg").read_text() == str(dest)
    assert (local / files[0]).stat().st_ino == unchanged.st_ino
    assert run("--apply").count("0 changed") == 2
    assert list(backups.iterdir()) == [backup]
    (remote / files[1]).unlink()
    (remote / files[1]).symlink_to(local / files[1])
    run("--apply", ok=False)
    assert list(backups.iterdir()) == [backup]
print("Installer: preview, preflight, backup, rsync, SHA-256, no-op and symlink guards passed")
