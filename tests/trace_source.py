"""Remove explicitly delimited observation-only additions for frozen oracles."""
import json
import re
from pathlib import Path
from plugin_exclusion_source import without_plugin_exclusion


def reverse_delta(path, source, filename):
    changes = json.loads(Path(__file__).with_name(filename).read_text())
    for before, after in reversed(changes.get(Path(path).name, [])):
        assert source.count(after) == 1, (path, after[:90])
        source = source.replace(after, before, 1)
    return source


def without_runtime_optimizations(path, source):
    if Path(path).name == "cfg.cpp" and "automatic_update_check" in source:
        source = reverse_delta(path, source, "automatic_update_check_delta.json")
    source = without_plugin_exclusion(path, source)
    return reverse_delta(path, source, "runtime_optimization_delta.json")


def without_gear_trace(path, source):
    """Undo only the reviewed changes for the older exact oracles."""
    source = without_runtime_optimizations(path, source)
    return reverse_delta(path, source, "gear_trace_delta.json")


def without_trace(source):
    if "trace_read_gear_contact(" in source:
        source = without_gear_trace("bp.c", source)
    return re.sub(r"/\* BP_TRACE_BEGIN \*/\n.*?/\* BP_TRACE_END \*/\n", "", source,
                  flags=re.S)
