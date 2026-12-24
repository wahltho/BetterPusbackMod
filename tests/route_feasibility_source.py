"""Remove only reviewed unrelated changes for historical source guards."""
import json
from pathlib import Path
from plan_retention_source import without_plan_retention

DELTA = json.loads(Path(__file__).with_name('route_feasibility_delta.json').read_text())
AIRPORT_CACHE_DELTA = json.loads(Path(__file__).with_name('airport_cache_stage_a_delta.json').read_text())
AIRPORT_CACHE_B_DELTA = json.loads(Path(__file__).with_name('airport_cache_stage_b_delta.json').read_text())


def without_route_feasibility(name, source):
    source = without_plan_retention(name, source)
    basename = Path(name).name
    for before, after in reversed(DELTA.get(basename, []) +
            AIRPORT_CACHE_DELTA.get(basename, []) + AIRPORT_CACHE_B_DELTA.get(basename, [])):
        assert source.count(after) == 1, (name, after[:120])
        source = source.replace(after, before, 1)
    return source
