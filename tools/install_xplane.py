"""Preview or update existing BetterPushback installations without deleting files."""
import argparse
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile


ROOT = Path(__file__).resolve().parents[1]
WORK = Path(os.environ.get("BPB_LOCAL_WORKSPACE") or
            os.environ.get("BPB_BUILD_ROOT") or Path.home() / "dev/BPB")
XPLS = [Path(platform, "BetterPushback.xpl") for platform in ("mac_x64", "lin_x64", "win_x64")]
DOCS = [Path(name) for name in ("USER_GUIDE.md", "TELEMETRY.md", "THIRD_PARTY_NOTICES.md")]
ASSETS = [Path("objects/wing_walker/wing_walker.obj")]


def digest(path):
    sha = hashlib.sha256()
    with path.open("rb") as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b""):
            sha.update(block)
    return sha.hexdigest()


def checked(root, relative):
    path = root
    for part in relative.parts:
        path /= part
        if path.is_symlink():
            raise ValueError(f"Refusing symlink: {path}")
    if path.exists() and not path.is_file():
        raise ValueError(f"Not a file: {path}")
    return path


def verify(root, expected):
    for relative, value in expected.items():
        path = checked(root, relative)
        if digest(path) != value:
            raise ValueError(f"SHA-256 mismatch: {path}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--dry-run", action="store_true", help="preview only (default)")
    mode.add_argument("--apply", action="store_true", help="back up, install and verify")
    target = parser.add_mutually_exclusive_group()
    for name in ("local", "remote", "both"):
        target.add_argument("--" + name, dest="target", action="store_const", const=name)
    parser.set_defaults(target="local")
    plugin = Path("X-Plane 12/Resources/plugins/BetterPushback")
    parser.add_argument("--local-root", type=Path, default=Path.home() / plugin)
    parser.add_argument("--remote-root", type=Path, default=Path("/Volumes") / plugin)
    parser.add_argument("--backup-root", type=Path, default=WORK / "install-backups")
    parser.add_argument("--package", type=Path, help="override default build package directory")
    args = parser.parse_args()
    source = (args.package or WORK / "BetterPusbackMod-main/BetterPushback").resolve(strict=True)
    if not args.package:
        version = (ROOT / "VERSION").read_text().strip()
        if not version or f"`{version}`" not in (source / "USER_GUIDE.md").read_text():
            raise ValueError(f"Package does not match VERSION ({version}): {source}")
    print(f"Package: {source}")
    expected = {}
    for relative in XPLS + DOCS + ASSETS:
        path = checked(source, relative)
        if not path.is_file() or not path.stat().st_size:
            raise ValueError(f"Missing or empty package file: {path}")
        expected[relative] = digest(path)

    plans = []
    roots = [source]
    for name, root in (("local", args.local_root), ("remote", args.remote_root)):
        if args.target not in (name, "both"):
            continue
        dest = root.resolve(strict=True)
        if root.is_symlink() or dest.name != "BetterPushback" or not dest.is_dir():
            raise ValueError(f"Expected existing BetterPushback installation: {root}")
        if any(dest == old or dest in old.parents or old in dest.parents for old in roots):
            raise ValueError(f"Overlapping source or target: {dest}")
        roots.append(dest)
        before = {}
        for relative, value in expected.items():
            path = checked(dest, relative)
            if not path.exists() and relative in XPLS:
                raise ValueError(f"Missing installed plugin: {path}")
            old = digest(path) if path.exists() else None
            if old != value:
                before[relative] = old
                print(f"{name}: {'add' if old is None else 'update'} {relative} {value}")
        print(f"{name}: {dest} ({len(before)} changed, {len(expected)-len(before)} unchanged)")
        if before:
            plans.append((name, dest, before))
    if not args.apply or not plans:
        return
    if not shutil.which("rsync"):
        raise ValueError("rsync is required")
    backup_root = args.backup_root.resolve()
    if any(backup_root == root or root in backup_root.parents for root in roots):
        raise ValueError(f"Backup directory inside package or installation: {backup_root}")
    backup_root.mkdir(parents=True, exist_ok=True)
    backup = Path(tempfile.mkdtemp(prefix="bpb-", dir=backup_root))
    print(f"Backup: {backup}", flush=True)
    # Finish both backups before the first installation is touched.
    for name, dest, before in plans:
        for relative, old in before.items():
            if old is None:
                continue
            copy = backup / name / relative
            copy.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(dest / relative, copy)
            if digest(copy) != old:
                raise ValueError(f"Backup verification failed: {copy}")
    verify(source, expected)
    for name, dest, before in plans:
        for relative, old in before.items():
            path = checked(dest, relative)
            if (digest(path) if path.exists() else None) != old:
                raise ValueError(f"Destination changed after preview: {path}")
        subprocess.run(["rsync", "-a", "--checksum", "--relative",
                        *map(str, before), str(dest) + "/"], cwd=source, check=True)
        verify(dest, expected)
        print(f"{name}: SHA-256 verified ({len(expected)} files)")


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError, subprocess.CalledProcessError) as error:
        sys.exit(f"Installation stopped: {error}")
