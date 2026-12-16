"""Apply only upstream 503e9b4's approved reload fix to frozen source oracles."""


def with_ground_check_reload_fix(source):
    helper = '''/*
 * main_intf() runs from the status_check timer and calls
 * acf_on_gnd_stopped() whether or not bp_init() has run. Normally the
 * PLANE_LOADED message triggers bp_init() first, but after a plugin
 * reload (e.g. DataRefTool's "Reload plugins") no such message arrives,
 * and reading the zeroed drs entries tripped a libacfutils assertion.
 * Look up the datarefs used here on demand; bp_init() clears and
 * re-finds them as before.
 */
static void
gnd_stopped_drs_find(void) {
    if (drs.onground_any.dr != NULL)
        return;
    fdr_find(&drs.onground_any, "sim/flightmodel/failures/onground_any");
    fdr_find(&drs.local_vx, "sim/flightmodel/position/local_vx");
    fdr_find(&drs.local_vy, "sim/flightmodel/position/local_vy");
    fdr_find(&drs.local_vz, "sim/flightmodel/position/local_vz");
    fdr_find(&drs.gear_deploy, "sim/aircraft/parts/acf_gear_deploy");
}

'''
    anchor = 'static bool_t\nacf_on_gnd_stopped(const char **reason) {'
    attribution = ' * Copyright 2024 Robert Wellinger. All rights reserved.'
    assert source.count(anchor) == 1 and source.count(attribution) == 1
    return source.replace(anchor, helper + anchor +
                          '\n    gnd_stopped_drs_find();').replace(
        attribution, attribution +
        '\n * Portions Copyright 2026 xpxop. All rights reserved.')
