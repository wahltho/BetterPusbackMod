"""Exact reversal of the plan-retention patch (#90) for frozen source oracles."""
import json
from pathlib import Path
from towbar_approach_source import without_long_approach
from wing_walker_source import without_wing_walker

DELTA = json.loads(Path(__file__).with_name("plan_retention_delta.json").read_text())


def without_plan_retention(path, source):
    source = without_wing_walker(path, source)
    source = without_long_approach(path, source)
    for before, after in reversed(DELTA.get(Path(path).name, [])):
        assert source.count(after) == 1, (path, after[:120])
        source = source.replace(after, before, 1)
    return source
