"""Exact reversal of the manual-only patch and later shutdown fix for frozen oracles."""
import json
from pathlib import Path
from native_panel_source import without_native_panel
from trace_source import without_gear_trace
from terminal_crawl_source import without_terminal_crawl

DELTA = json.loads(Path(__file__).with_name("manual_towbar_delta.json").read_text())
PLANNER_SHUTDOWN = {
    "src/bp_cam.c": "void\nbp_cam_cancel_for_disable(void)\n{\n"
                    "    (void)bp_cam_close(B_FALSE);\n}\n\n",
    "src/bp_cam.h": "void bp_cam_cancel_for_disable(void);\n",
    "src/xplane.c": "    /* Release planner callbacks and weather before destroying their owner.\n"
                    "     * An interrupted planner must not persist a route. */\n"
                    "    bp_cam_cancel_for_disable();\n",
}


def without_manual_towbar(path, source):
    source = without_terminal_crawl(path, source)
    source = without_gear_trace(path, source)
    source = without_native_panel(path, source)
    key = "src/" + Path(path).name
    if key in PLANNER_SHUTDOWN:
        added = PLANNER_SHUTDOWN[key]
        assert source.count(added) == 1, key
        source = source.replace(added, "", 1)
    for before, after in reversed(DELTA.get(key, [])):
        assert source.count(after) == 1, (key, after[:120])
        source = source.replace(after, before, 1)
    return source
