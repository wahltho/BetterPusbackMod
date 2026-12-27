#!/usr/bin/env python3
"""Compare movement against frozen code with four explicit steering fixes."""
import filecmp
import os
import re
import subprocess
import tempfile
import sys
from functools import partial
from pathlib import Path
from trace_source import without_trace, without_gear_trace
from legacy_route_source import with_legacy_pose_limits
from upstream_reload_source import with_ground_check_reload_fix
from route_projection_source import without_route_projection
from route_feasibility_source import without_route_feasibility
from towbar_source import without_towbar
from p5_product_projection import reverse_p5
from native_panel_source import without_native_panel

repo = Path(__file__).resolve().parents[1]
deps = Path(os.environ.get("BPB_DEPS_ROOT", Path.home() / "dev/BPB/deps"))
support = repo / "src/support"
platform_flags = [f"-DAPL={int(sys.platform == 'darwin')}", "-DIBM=0",
                  f"-DLIN={int(sys.platform != 'darwin')}"]
controller_ref = "72a329537104c93b432859cc1600136f653aa187"
driving_ref = "c202b4377869a1fe370ab1ac9760709f911621ce"
reviewed_ref = "6f6e14ebe22d870282fe81e837f642b8abf4b03f"


def steering_reference_bp(src):
    """Apply only the four approved steering corrections to a frozen oracle."""
    changes = {
        "turn_nosewheel": [("if (speed < bp_ls.tug->pos.spd)",
                            "if (fabs(speed) < fabs(bp_ls.tug->pos.spd))")],
        "tug_speed": [("vect2_t u = hdg2dir(dr_getf(&drs.tire_steer_cmd));",
                       "double steer;\n"
                       "    VERIFY3S(dr_getvf(&drs.tire_steer_cmd, &steer, bp.acf.nw_i, 1), ==, 1);\n"
                       "    vect2_t u = hdg2dir(steer);")],
        "nearing_end": [("nearing_end(void)",
                        "nearing_end(const vehicle_pos_t *pos)"),
                       ("end2acf = vect2_sub(bp.cur_pos.pos, seg->end_pos);",
                        "/* Match the fixed-axle position used for route segment completion. */\n"
                        "    vect2_t fixed_pos = bp.veh.use_rear_pos ? vect2_add(pos->pos,\n"
                        "        vect2_scmul(hdg2dir(pos->hdg), bp.veh.fixed_z_off)) : pos->pos;\n"
                        "    end2acf = vect2_sub(fixed_pos, seg->end_pos);")],
        "bp_run_push": [("nearing_end()", "nearing_end(&corr_pos)")],
    }
    for name, replacements in changes.items():
        old = body = function(src, name)
        for before, after in replacements:
            assert body.count(before) == 1, (name, before)
            body = body.replace(before, after)
        src = src.replace(old, body)
    return src


def steering_reference_driving(src):
    old = "rel_hdg(next->start_hdg, next->end_hdg),"
    assert src.count(old) == 1
    return src.replace(old, "fabs(rel_hdg(next->start_hdg, next->end_hdg)),")


def source(file, ref=None, traced=False, historical=False):
    if ref is None:
        text = (repo / "src" / file).read_text()
        if historical:
            text = reverse_p5(file, text)
        else:
            text = without_native_panel(file, text)
            if not traced:
                text = without_gear_trace(file, text)
        text = without_towbar(without_route_feasibility(file, text))
        return text if traced else without_trace(text)
    return subprocess.check_output(["git", "show", f"{ref}:src/{file}"],
                                   cwd=repo, text=True)


def function(src, name):
    match = re.search(r"^(?:static\s+)?(?:inline\s+)?\w+\s+" +
                      re.escape(name) + r"\([^;{}]*\)\s*\{", src, re.M)
    assert match, name
    depth = 1
    for t in re.finditer(r'/\*.*?\*/|//[^\n]*|"(?:\\.|[^"\\])*"|[{}]',
                         src[match.end():], re.S):
        depth += (t.group() == "{") - (t.group() == "}")
        if not depth:
            return src[match.start():match.end() + t.end()]
    raise AssertionError(name)


def definitions(src, names):
    bodies = [function(src, n) for n in names]
    return "\n".join([s[:s.index("{")].strip() + ";" for s in bodies] + bodies)


def struct(src, name):
    return re.search(r"^static struct \{[^{}]*\} " + name +
                     r"(?: = \{0\})?;", src, re.M).group()


def constants(src, names):
    return "\n".join(re.search(r"^#define\s+" + n + r"\s+[^\n]+", src,
                               re.M).group() for n in names.split())


def protection():
    historical_source = partial(source, historical=True)

    now = historical_source("bp.c")
    base = with_ground_check_reload_fix(source("bp.c", controller_ref))
    # Explicit movement owners may change. All other original core functions
    # stay protected, including the entire STOPPED-to-release sequence.
    changed = set("""automatic_push_speed_limits bp_gather bp_start bp_run
        bp_fini bp_stop bp_complete bp_state_init recon_handler bp_run_push
        bp_request_pause bp_request_resume pb_step_pushing pb_step_stopping
        turn_nosewheel push_at_speed tug_pos_update draw_tugs telemetry_record
        telemetry_begin_frame telemetry_start_impl telemetry_refresh_speed_limits
        nearing_end tug_speed""".split())
    for name in re.findall(r"^(?:static\s+)?(?:void|bool_t|double|float|int|"
                           r"vect2_t|vehicle_pos_t)\s+(\w+)\([^;{}]*\)\s*\{",
                           base, re.M):
        if name not in changed:
            assert function(now, name) == function(base, name), name
    for path in ("fast_brake_handoff.h", "bp_cam.c"):
        assert historical_source(path) == source(path, controller_ref), path
    corrected = steering_reference_bp(base)
    for name in ("nearing_end", "tug_speed"):
        assert function(now, name) == function(corrected, name), name
    # Keep the production change allowlist exact, including all brake owners
    # and both heading-integration owners. Do not move the frozen baseline.
    assert now == with_ground_check_reload_fix(
        steering_reference_bp(source("bp.c", reviewed_ref)))
    assert without_route_projection(historical_source("driving.c")) == with_legacy_pose_limits(
        steering_reference_driving(source("driving.c", reviewed_ref)))
    old_helper = source("pushback_motion_force.h", reviewed_ref)
    assert historical_source("pushback_motion_force.h") == old_helper.replace(
        "/* Preserve the original signed comparison, including its reverse asymmetry. */",
        "/* Compare magnitudes so reverse motion receives the same steering damping. */").replace(
        "return (limited < speed_ref ? steer * (limited / speed_ref) : steer);",
        "return (fabs(limited) < fabs(speed_ref) ?\n"
        "        steer * (limited / speed_ref) : steer);")
    writer = r"\b(?:brakes_set|bp_fast_brake_handoff_reset|dr_set\w*)\s*\([^;]*;"
    for name in ("bp_run", "pb_step_stopping", "recon_handler", "bp_complete"):
        protected = lambda s: [x for x in re.findall(writer, function(s, name))
                               if re.search(r"brakes_set|brake_handoff|drs\.(?:lbrake|rbrake|pbrake)", x)]
        assert protected(now) == protected(base), name
    save = "SettingsWindow::SaveConfig"
    old_save = function(source("cfg.cpp", controller_ref), save)
    new_save = function(historical_source("cfg.cpp"), save)
    assert new_save == old_save.replace('"pushback_speed_factor"', '"pushback_time_factor"')
    assert historical_source("cfg.cpp").count('conf_set_d(bp_conf, "pushback_time_factor"') == 1
    for name in ("BRAKE_PEDAL_THRESH", "STATE_TRANS_DELAY"):
        assert constants(now, name) == constants(base, name)
    for name in ("bp_run_push", "motion_factor"):
        assert not re.search(r"bp_(?:fast_ground_handling|interface_mode)", function(now, name))
    vehicle = r"typedef struct \{\s+double wheelbase;.*?\} vehicle_t;"
    assert re.search(vehicle, historical_source("driving.h"), re.S).group() == re.search(
        vehicle, source("driving.h", driving_ref), re.S).group()


def prepare(temp, ref, seeded, steering_fixed=True, traced=False):
    bp, bh, tug, th, drv = (source(n, ref if steering_fixed else reviewed_ref, traced) for n in
                             ("bp.c", "bp.h", "tug.c", "tug.h", "driving.c"))
    if seeded:
        # Only this uninitialized caller local is seeded in the separate
        # full-trace oracle. Both frozen driving producers stay pristine.
        body = function(bp, "bp_run_push")
        assert ref == controller_ref and body.count("bool_t decel;") == 1
        bp = bp.replace(body, body.replace("bool_t decel;", "bool_t decel = B_FALSE;"))
    if ref and steering_fixed:
        bp = steering_reference_bp(bp)
        drv = steering_reference_driving(drv)
    for header in ("driving.h", "pushback_speed.h", "telemetry.h"):
        text = source(header, ref)
        # Frozen headers retain their declarations, using the shipped adapters.
        for old, new in (("avl", "avl"), ("list", "list"), ("geom", "geom"), ("types", "base")):
            text = text.replace(f"#include <acfutils/{old}.h>", f'#include "support/{new}.h"')
        (temp / header).write_text(text)
    (temp / "telemetry.c").write_text(source("telemetry.c", ref))
    names = """veh_pos2fixed_pos drive_on_line next_seg_speed straight_run_speed
        turn_run_speed turn_run drive_segs ang_vel_speed_limit""".split()
    historical_source = source("driving.c", driving_ref)
    if steering_fixed:
        historical_source = steering_reference_driving(historical_source)
    historical = definitions(historical_source, names)
    historical = re.sub(r"\b(" + "|".join(names) + r")\b",
                        lambda m: "reference_" + m.group(), historical)
    # Include the real helper closure, including route lookahead, not a
    # simplified test implementation. Geometry & persistence are separate.
    pattern = r"^(?:static\s+)?(?:inline\s+)?\w+\s+(\w+)\([^;{}]*\)\s*\{"
    available = set(re.findall(pattern, drv, re.M))
    current = set(names)
    current.update(available & {"drive_route_envelope", "drive_segs_with_speed_limits"})
    while True:
        called = set(re.findall(r"\b(\w+)\s*\(", definitions(drv, sorted(current))))
        extra = (called & available) - current
        if not extra:
            break
        current.update(extra)
    (temp / "speed_driving.inc").write_text(definitions(drv, sorted(current)) + "\n" + historical)
    fixture = [bh[bh.index("typedef struct"):bh.index("} bp_state_t;") + len("} bp_state_t;")],
               bh[bh.index("typedef struct {", bh.index("} bp_long_state_t;")):bh.index("} push_manual_t;") + len("} push_manual_t;")],
               th[th.index("typedef enum"):th.index("} tug_t;") + len("} tug_t;")],
               struct(bp, "drs").replace("dr_t ", "double "), struct(bp, "bp_telem")]
    if not ref:
        fixture += ['#include "pushback_motion_force.h"', '#include "motion_envelope.h"', struct(bp, "motion")]
    (temp / "speed_fixture.inc").write_text("\n".join(fixture))
    (temp / "speed_constants.inc").write_text(constants(bp, """
        BRAKE_PEDAL_THRESH STATE_TRANS_DELAY FORCE_PER_TON BREAKAWAY_THRESH
        MAX_SPEED_MED_FRICTION MAX_SPEED_POOR_FRICTION SPEED_COMPLETE_THRESH
        MIN_STEP_TIME PB_CRADLE_DELAY PB_START_DELAY MAX_DRIVING_AWAY_DELAY
        NEARING_END_THRESHOLD TOW_COMPLETE_TUG_STEER_THRESH TOW_COMPLETE_ACF_STEER_THRESH""")
        + "\n" + constants(tug, "TUG_MAX_ACCEL TUG_STEER_RATE TUG_FAST_STEER_RATE"))
    roots = """bp_run bp_start bp_stop bp_delete_all_segs bp_run_push
        turn_nosewheel push_at_speed tug_speed tug_pos_update tug_rear2acf_nw reorient_aircraft
        bp_gather draw_tugs pb_step_pushing pb_step_stopping bp_request_pause
        bp_request_resume recon_handler corr_acf_pos nearing_end telemetry_begin_frame
        telemetry_start telemetry_start_impl telemetry_sanitize_name telemetry_refresh_speed_limits""".split()
    if ref:
        roots += ["automatic_push_speed_limits"]
    else:
        roots += ["stopping_alignment"]
        if steering_fixed:
            roots += ["fast_brake_handoff_active", "fast_brake_handoff_ready",
                      "pb_step_stopped"]
        if traced:
            roots += ["trace_read_gear_contact"]
        roots += [n for n in re.findall(pattern, bp, re.M) if n.startswith(
            ("motion_", "bp_motion_", "turn_nosewheel_fast", "push_at_speed_fast"))]
    tug_names = "tug_run tug_set_pos tug_set_steering tug_lift_wall_off tug_is_stopped".split()
    if not ref:
        tug_names += ["tug_run_attached", "tug_run_impl"]
    (temp / "speed_controller.inc").write_text("\n".join((
        function(source("cfg.cpp", ref), "bp_pushback_speed_factor"),
        definitions(tug, tug_names), definitions(bp, roots))))
    if not steering_fixed:
        (temp / "pushback_motion_force.h").write_text(source("pushback_motion_force.h", reviewed_ref))


def run():
    protection()
    with tempfile.TemporaryDirectory(prefix="bpb-motion-") as tmp:
        traces = []
        prefixes = []
        action_traces = []
        baseline = Path(tmp) / "accepted-curves.txt"
        for label, ref, seeded, fixed, observed in (
                ("6f6e14e-unmodified", None, False, False, False),
                ("72a3295-raw", controller_ref, False, True, False),
                ("72a3295-crawl-defined", controller_ref, True, True, False),
                ("candidate", None, False, True, False),
                ("trace-off", None, False, True, True),
                ("trace-on", None, False, True, True)):
            temp = Path(tmp) / label
            temp.mkdir()
            prepare(temp, ref, seeded, fixed, observed)
            binary, trace = temp / "controller", temp / "f1.trace"
            extra_sources = []
            if observed:
                trace_object = temp / "trace.o"
                subprocess.run([os.environ.get("CXX", "c++"), "-std=c++11", "-pthread",
                    *platform_flags, f"-I{repo / 'src'}", "-c",
                    str(repo / "src/trace.cpp"), "-o", str(trace_object)], check=True)
                extra_sources += [str(trace_object), "-pthread", "-lc++" if sys.platform == "darwin" else "-lstdc++"]
            if not ref:
                # Exercise the owner's optional route-list tests against the
                # same production lookahead and list library as the controller.
                route_test = temp / "route_envelope_cases.c"
                route_test.write_text('#define BP_TEST_ROUTE_ENVELOPE\n'
                    '#define main route_envelope_cases\n'
                    '#include "motion_envelope_test.c"\n')
                extra_sources.append(str(route_test))
            subprocess.run([os.environ.get("CC", "cc"), "-std=c99", "-Wall", "-Wextra",
                "-Werror", "-DDEBUG", "-D_GNU_SOURCE", *platform_flags,
                "-DXPLM200=1", "-DXPLM300=1", "-DXPLM400=1", "-DBP_ENABLE_RUNTIME_TELEMETRY=1",
                f"-DFROZEN={int(bool(ref))}", f"-I{temp}", f"-I{repo / 'src'}",
                f"-DSTEERING_FIXED={int(fixed)}",
                f"-DBP_TEST_TRACE_HOOKS={int(observed)}",
                f"-I{deps / 'sdk/4.1.1/CHeaders/XPLM'}",
                str(repo / "tests/pushback_speed_test.c"), str(support / "list.c"),
                str(support / "geom.c"), str(support / "math_support.c"),
                str(support / "strings.c"),
                str(temp / "telemetry.c"), f"-I{repo / 'tests'}", *extra_sources,
                "-lm", "-o", str(binary)], check=True)
            prefix = temp / "defined-prefix.trace"
            env = dict(os.environ, BP_STEERING_BASELINE=str(baseline))
            if observed:
                actions = temp / "actions.trace"
                env.update(BP_TRACE_ACTIONS=str(actions), BP_TRACE_SWITCH=str(int(label == "trace-on")))
            subprocess.run([str(binary), str(temp), str(trace), str(prefix)], check=True, env=env)
            if observed:
                action_traces.append(actions)
            if fixed:
                prefixes.append(prefix)
            if fixed and label != "72a3295-raw":
                traces.append(trace.read_bytes())
        assert prefixes[0].stat().st_size and all(filecmp.cmp(prefixes[0], p, shallow=False)
            for p in prefixes[1:]), (
            "1x differs on defined prefixes from untouched 72a3295")
        assert traces[0] and traces[1]
        assert action_traces[0].stat().st_size and filecmp.cmp(*action_traces, shallow=False), \
            "Controller action traces differ with runtime tracing off/on"
        print("Runtime tracing off/on: identical production controller action traces")
        if traces[0] != traces[1]:
            rows = [t.decode().splitlines() for t in traces]
            for i, (original, candidate) in enumerate(zip(*rows), 1):
                assert original == candidate, (
                    f"1x differs from 72a3295 at sample {i}:\n{original}\n{candidate}")
            raise AssertionError("1x trace length differs from 72a3295")


if __name__ == "__main__":
    run()
