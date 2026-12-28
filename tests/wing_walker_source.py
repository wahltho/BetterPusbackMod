"""Undo only the enumerated visual hooks for earlier frozen source oracles."""
from pathlib import Path


def without_wing_walker(path, source):
    name = Path(path).name
    # Older projections can be nested (plan retention -> manual -> crawl).
    markers = {"bp.c": "wing_walker_depart(", "xplane.c": "wing_walker_gesture_dr",
               "wing_walker.h": "WING_WALKER_GESTURE_DATAREF",
               "wing_walker.c": "walker_departure_tick"}
    if name not in markers or markers[name] not in source:
        return source
    edits = {
        "bp.c": [
            ("    wing_walker_cancel_departure();\n", 2),
            ("    wing_walker_depart(&bp_ls.wing_walker, bp_ls.tug, tug_clear_is_right());\n", 1),
            ("            wing_walker_cancel_departure();\n", 1),
            ("                if (!returned)\n                    wing_walker_cancel_departure();\n", 1),
        ],
        "xplane.c": [
            ("static dr_t wing_walker_gesture_dr, wing_walker_turn_dr, wing_walker_stride_dr;\n", 1),
            ("static float wing_walker_gesture_value, wing_walker_turn_value, wing_walker_stride_value;\n", 1),
            ("""    dr_create_f(&wing_walker_gesture_dr, &wing_walker_gesture_value, B_FALSE,
                WING_WALKER_GESTURE_DATAREF);
    dr_create_f(&wing_walker_turn_dr, &wing_walker_turn_value, B_FALSE,
                WING_WALKER_TURN_DATAREF);
    dr_create_f(&wing_walker_stride_dr, &wing_walker_stride_value, B_FALSE,
                WING_WALKER_STRIDE_DATAREF);
    wing_walker_init();
""", 1),
            ("""    wing_walker_shutdown();
    dr_delete(&wing_walker_stride_dr);
    dr_delete(&wing_walker_turn_dr);
    dr_delete(&wing_walker_gesture_dr);
""", 1),
            ("""    if (msg == XPLM_MSG_PLANE_UNLOADED || msg == XPLM_MSG_PLANE_CRASHED ||
        msg == XPLM_MSG_SCENERY_LOADED || msg == XPLM_MSG_AIRPORT_LOADED ||
        msg == XPLM_MSG_PLANE_LOADED) {
        wing_walker_cancel_departure();
        wing_walker_free(bp_ls.wing_walker);
        bp_ls.wing_walker = NULL;
    }
""", 1),
            ("    wing_walker_cancel_departure();\n", 1),
        ],
        "wing_walker.h": [
            ('#include "tug.h"\n', 1),
            ("""#define WING_WALKER_GESTURE_DATAREF "bp/anim/wing_walker_gesture"
#define WING_WALKER_TURN_DATAREF "bp/anim/wing_walker_turn"
#define WING_WALKER_STRIDE_DATAREF "bp/anim/wing_walker_stride"

void wing_walker_init(void);
void wing_walker_shutdown(void);
void wing_walker_cancel_departure(void);
void wing_walker_depart(wing_walker_t **owner, const tug_t *tug,
    bool_t tug_right);
""", 1),
        ],
    }
    for block, count in edits.get(name, []):
        if block.count("\n") == 1:
            assert source.splitlines(keepends=True).count(block) == count, (name, block)
            source = "".join(line for line in source.splitlines(keepends=True) if line != block)
        else:
            assert source.count(block) == count, (name, block)
            source = source.replace(block, "")
    if name == "bp.c":
        after = "            const bool_t returned = tug_is_stopped(bp_ls.tug);\n            if (returned ||"
        assert source.count(after) == 1
        source = source.replace(after, "            if (tug_is_stopped(bp_ls.tug) ||")
    if name == "wing_walker.c":
        import subprocess
        from hashlib import sha256
        # Pin the complete visual implementation, not just its includes.
        assert sha256(source.encode()).hexdigest() == "0f08524c929f1cad648999306fb7cb73d1954c828dfdb93a833dfa5657ce2e3c"
        return subprocess.check_output(
            ["git", "show", "52e3e75:src/wing_walker.c"],
            cwd=Path(__file__).resolve().parents[1], text=True)
    return source
