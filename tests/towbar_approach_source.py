"""Reverse only the three long-approach additions for frozen comparisons."""
from pathlib import Path

ADDITIONS = (
    "static double\ntowbar_long_approach(void)\n{\n    const double wheelbase = bp_ls.tug->veh.wheelbase;\n    /* The 90-degree reverse turn uses the two-wheelbase lateral offset.\n     * Leave three more wheelbases to straighten before the final approach. */\n    const double turn_radius = 2 * wheelbase;\n    const double alignment_run = 3 * wheelbase;\n    return fmax(TUG_APPCH_LONG_DIST,\n        bp_ls.tug->info->apch_dist + turn_radius + alignment_run);\n}\n\n",
    "/* BP_TOWBAR_BEGIN */\n            if (is_towbar())\n                p_start = vect2_add(bp.cur_pos.pos, vect2_scmul(dir,\n                    -bp.acf.nw_z + towbar_long_approach()));\n/* BP_TOWBAR_END */\n",
    "/* BP_TOWBAR_BEGIN */\n            if (is_towbar())\n                left_off = vect2_add(bp.cur_pos.pos, vect2_scmul(dir,\n                    -bp.acf.nw_z + towbar_long_approach()));\n/* BP_TOWBAR_END */\n",
)


def without_long_approach(path, source):
    if Path(path).name == "bp.c":
        for block in ADDITIONS:
            assert source.count(block) == 1, (path, block[:80])
            source = source.replace(block, "", 1)
    return source
