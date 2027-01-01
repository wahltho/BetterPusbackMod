#!/bin/sh
set -eu

test_dir=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
deps_dir=${BPB_DEPS_ROOT:-"$HOME/dev/BPB/deps"}

# P5-specific exact source gate against the pinned pre-cutover product.
python3 "$test_dir/p5_product_projection.py"
python3 "$test_dir/run_aircraft_file_tests.py"
python3 "$test_dir/run_support_bounds_tests.py" --deps "$deps_dir"
python3 "$test_dir/run_support_golden_tests.py" --deps "$deps_dir"

python3 "$test_dir/run_reload_safety_tests.py"
python3 "$test_dir/run_install_xplane_tests.py"
python3 "$test_dir/run_aircraft_visibility_tests.py"
python3 "$test_dir/run_upstream_compat_tests.py"
python3 "$test_dir/run_runtime_trace_tests.py"
python3 "$test_dir/run_pushback_speed_tests.py"
python3 "$test_dir/run_attached_motion_tests.py"
python3 "$test_dir/run_towbar_tests.py"
python3 "$test_dir/run_manual_towbar_tests.py"
python3 "$test_dir/run_route_feasibility_tests.py"

for runner in \
    run_airport_cache_manifest_tests.sh \
    run_emergency_tow_tests.sh \
    run_gate_route_math_tests.sh \
    run_gate_route_slots_tests.sh \
    run_ground_ops_data_tests.sh \
    run_ground_ops_state_tests.sh \
    run_ground_ops_text_fit_tests.sh \
    run_interface_mode_tests.sh \
    run_release_version_tests.sh \
    run_translation_catalog_tests.sh \
    run_ui_click_sound_tests.sh \
    run_ground_ops_window_state_tests.sh \
    run_planner_cache_tests.sh \
    run_vehicle_physics_tests.sh \
    run_wing_walker_logic_tests.sh
do
    printf 'Running %s\n' "$runner"
    sh "$test_dir/$runner"
done

printf 'Running wing_walker_asset_test.py\n'
python3 "$test_dir/wing_walker_asset_test.py"

printf 'Running Fast parking-brake controller integration tests\n'
python3 "$test_dir/run_fast_brake_controller_tests.py"

printf 'Running nosewheel animation producer contract tests\n'
python3 "$test_dir/run_nosewheel_status_tests.py"

printf 'Running optional legacy route recall/save regression tests\n'
python3 "$test_dir/run_classic_route_tests.py"
python3 "$test_dir/run_tug_failure_plan_tests.py"

printf 'Running feature integration and preference migration tests\n'
python3 "$test_dir/run_feature_integration_tests.py"

printf 'Running Stage B airport catalog tests\n'
python3 "$test_dir/run_airport_catalog_parser_tests.py"
python3 "$test_dir/run_airport_catalog_cache_tests.py"
python3 "$test_dir/run_airport_cache_shell_tests.py"
python3 "$test_dir/run_airport_cache_activation_tests.py"
if [ -n "${BPB_TEST_LIBACFUTILS:-}" ]; then
    python3 "$test_dir/run_airport_cache_integration_tests.py"
else
    printf 'Pinned-library airport differential: set BPB_TEST_LIBACFUTILS to enable.\n'
fi

python3 "$test_dir/run_airport_catalog_inprocess_tests.py"

printf 'Running runtime telemetry disabled test\n'
repo_dir=$(CDPATH= cd -- "$test_dir/.." && pwd)
telemetry_test_dir=$(mktemp -d)
platform="-DAPL=0 -DIBM=0 -DLIN=1"
if [ "$(uname)" = Darwin ]; then
    platform="-DAPL=1 -DIBM=0 -DLIN=0"
fi
trap 'rm -rf "$telemetry_test_dir"' EXIT HUP INT TERM
for test in motion_force_test motion_envelope_test; do
    printf 'Running %s\n' "$test"
    "${CC:-cc}" -std=c99 -Wall -Wextra -Werror -I"$repo_dir/src" \
        "$test_dir/$test.c" -lm -o "$telemetry_test_dir/$test"
    "$telemetry_test_dir/$test"
done
cc -std=c99 -Wall -Wextra -Werror $platform \
    -I"$repo_dir/src" \
    "$repo_dir/src/telemetry.c" "$test_dir/telemetry_disabled_test.c" \
    -lm -o "$telemetry_test_dir/telemetry_disabled_test"
"$telemetry_test_dir/telemetry_disabled_test" \
    "$telemetry_test_dir/must_not_exist.csv"

if [ -n "${BPB_TEST_LIBACFUTILS:-}" ]; then
    printf 'Running pinned support and controller differential tests\n'
    python3 "$test_dir/run_support_differential_tests.py" \
        --oracle "$BPB_TEST_LIBACFUTILS" --sdk "$deps_dir/sdk/4.1.1"
    python3 "$test_dir/run_support_differential_tests.py" \
        --oracle "$BPB_TEST_LIBACFUTILS" --sdk "$deps_dir/sdk/4.1.1" --release
    python3 "$test_dir/run_support_controller_differential.py" \
        --oracle "$BPB_TEST_LIBACFUTILS" --deps "$deps_dir"
    python3 "$test_dir/run_support_p4_tests.py" \
        --oracle "$BPB_TEST_LIBACFUTILS" --deps "$deps_dir" \
        --codec-fixtures "${BPB_TEST_CODEC_FIXTURES:-$test_dir/support_p4/fixtures}"
else
    printf 'Running production support controller integration (no oracle)\n'
    python3 "$test_dir/run_support_controller_differential.py" \
        --support-only --deps "$deps_dir"
    printf 'Support/controller differential: set BPB_TEST_LIBACFUTILS to enable (P4 fixtures: BPB_TEST_CODEC_FIXTURES).\n'
fi

printf 'All BetterPushback regression tests passed.\n'
