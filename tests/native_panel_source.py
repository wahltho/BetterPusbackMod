"""Reverse only the exact, reviewed native-UI hunks for older source oracles."""
import hashlib
import json
from pathlib import Path
import subprocess
from plugin_exclusion_source import without_plugin_exclusion

ROOT = Path(__file__).resolve().parents[1]
PIN = "4d7fe9c9d7a233c2e1e0e8f55184e5cd8571c320"
HUNKS = json.loads(Path(__file__).with_suffix(".json").read_text())


def without_native_panel(path, source):
    source = without_plugin_exclusion(path, source)
    key = Path(path).name
    if key not in HUNKS:
        return source
    relative, changes = HUNKS[key]
    original = subprocess.check_output(
        ["git", "show", f"{PIN}:{relative}"], cwd=ROOT).decode().splitlines(keepends=True)
    lines = source.splitlines(keepends=True)
    for old, old_count, new, new_count, expected in reversed(changes):
        # Earlier fixtures may already have removed independent hunks.
        # Locate the exact UI hunk by digest, never by approximate content.
        def matches(i):
            return hashlib.sha256("".join(lines[i:i + new_count]).encode()).hexdigest() == expected
        if not matches(new):
            found = [i for i in range(len(lines) - new_count + 1) if matches(i)]
            if len(found) != 1:
                raise AssertionError(f"{relative}:{new + 1}: unexpected native-panel delta")
            new = found[0]
        lines[new:new + new_count] = original[old:old + old_count]
    return "".join(lines)
