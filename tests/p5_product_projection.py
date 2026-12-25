"""Revert only the enumerated P5 include/diagnostic deltas for frozen tests."""
import json
from pathlib import Path
from manual_towbar_source import without_manual_towbar
from plan_retention_source import without_plan_retention

ROOT = Path(__file__).resolve().parents[1]
PIN = "d88e575e2389f1c071cc455a21ba4704b4309d13"
PROJECTIONS = json.loads(
    (Path(__file__).with_suffix(".json")).read_text(encoding="utf-8"))
CONTRIBUTOR_NOTICE = "\n/* P5 include/diagnostic adaptation by wahltho (2026). */\n"


def reverse_p5(relative_path, source):
    # Historical P5 and pre-P5 comparisons must exclude the subsequent,
    # separately tested manual towbar patch before undoing P5's changes.
    source = without_manual_towbar(relative_path, source)
    path = Path(relative_path)
    if path.is_absolute():
        path = path.relative_to(ROOT)
    key = path.as_posix()
    if key not in PROJECTIONS and not key.startswith("src/"):
        key = "src/" + key
    if key in PROJECTIONS and source.endswith(CONTRIBUTOR_NOTICE):
        source = source[:-len(CONTRIBUTOR_NOTICE)]
    for edit in PROJECTIONS.get(key, []):
        if source.count(edit["after"]) != 1:
            raise AssertionError(f"{key}: P5 projection is not an exact unique match")
        source = source.replace(edit["after"], edit["before"], 1)
    return source


def verify():
    import subprocess
    for path in sorted(PROJECTIONS):
        current = (ROOT / path).read_text(encoding="utf-8")
        assert current.endswith(CONTRIBUTOR_NOTICE), path
        # The MinGW writer fix came after the migration, independently of P5.
        reference = "521f3831667febef37a3adff3d4454526e00e2ae" if path == "src/trace.cpp" else PIN
        original = subprocess.check_output(
            ["git", "-C", str(ROOT), "show", f"{reference}:{path}"]
        ).decode("utf-8")
        assert reverse_p5(path, without_plan_retention(path, current)) == original, path
    print(f"P5 mechanical product projection: {len(PROJECTIONS)} files byte-identical")


if __name__ == "__main__":
    verify()
