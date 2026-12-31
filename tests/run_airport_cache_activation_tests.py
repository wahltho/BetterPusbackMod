#!/usr/bin/env python3
"""Exercise the actual Stage B shell/core lifecycle against a strict fake SDK."""
import os
from pathlib import Path
import subprocess
import sys
import tempfile

sys.dont_write_bytecode = True
from route_projection_source import function

repo = Path(__file__).resolve().parents[1]
source = (repo / "src/xplane.c").read_text().replace("PLUGIN_API ", "")
camera = (repo / "src/bp_cam.c").read_text()
controller = (repo / "src/bp.c").read_text()

# The fake core does not run the controller. Check the real idle teardown
# chain that clears pending requests without a planner cancel notification.
assert "bp_complete();" in function(controller, "bp_fini")
complete = function(controller, "bp_complete")
idle = complete[complete.index("if (!bp_started)"):complete.index("bp_started = B_FALSE;")]
assert "late_plan_requested = B_FALSE;" in idle and "bp_done_notify();" in idle
assert "start_after_cam = B_FALSE;" in function(source, "bp_done_notify")
assert "void bp_cam_cancel_for_disable(void);" in (repo / "src/bp_cam.h").read_text()

functions = (
    "bp_get_lang", "xlate_init", "set_xp11_tug_hidden", "init_core_state", "get_pref_widget_status",
    "enable_menu_items", "set_pref_widget_status", "coupled_state_change",
    "cache_slave_write", "cache_operation_write", "XPluginReceiveMessage",
    "cache_menu_show", "cache_menu_hide", "cache_report", "cache_hide_native_tug",
    "cache_spawn", "cache_retire_active", "cache_finish_retirement",
    "airport_cache_poll", "bp_priv_enable", "bp_priv_activate", "bp_priv_disable",
    "bp_do_reload", "bp_sched_reload", "XPluginEnable", "XPluginDisable",
)
cases = (
    "early-hit", "early-built",
    "pending-disable", "ready-disable", "ready-then-pending-disable", "ready-reload",
    "known-master", "known-slave", "busy-retry",
    "latest-explicit-role", "classic", "ui-fallback", "tug-failure-retry",
    "aircraft-unload-reload", "retiring-disable", "ready-retirement",
    "xp11-owned", "xp11-unowned", "config-failure-retry",
    "shell-menu-failure", "core-menu-failure",
    "planner-reenable", "classic-planner-reenable",
)

with tempfile.TemporaryDirectory(prefix="bpb-activation-") as directory:
    work = Path(directory)
    (work / "planner_close.inc").write_text("\n".join(
        function(camera, name) for name in ("bp_cam_close",
            "bp_cam_cancel_for_disable", "bp_cam_cancel")))
    blocks = []
    for name in functions:
        if name == "bp_get_lang":
            # The shared extractor accepts one-word return types.
            body = "const " + function(source.replace("const char *\nbp_get_lang(",
                "char *\nbp_get_lang("), name)
        else:
            body = function(source, name)
        line = source[:source.index(body)].count("\n") + 1
        blocks.append(f'#line {line} "src/xplane.c"\n{body}\n')
    (work / "airport_cache_activation.inc").write_text("\n".join(blocks))
    binary = work / "activation-test"
    subprocess.run([os.environ.get("CC", "cc"), "-std=c99", "-Wall", "-Wextra",
        "-Werror", "-UNDEBUG", f"-I{work}", f"-I{repo / 'src'}",
        str(repo / "tests/airport_cache_activation_test.c"),
        str(repo / "src/interface_mode.c"), "-o", str(binary)], check=True)
    failed = []
    for case in cases:
        scratch = work / case
        scratch.mkdir()
        result = subprocess.run([str(binary), case, str(scratch)], cwd=scratch,
            stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        print(result.stdout, end="", flush=True)
        if result.returncode:
            failed.append(case)
    if failed:
        raise SystemExit("Activation fixture failed: " + ", ".join(failed))
    print(f"Airport cache activation: {len(cases)} cases passed")
