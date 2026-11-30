# Pushback Steering Corrections

## Scope

The 2026-11-30 patch corrects four inherited steering defects. It does not
change the parking-brake detector, brake writers, handoff controller, state
transitions, steering thresholds, tug configurations or physics writers.

- Compare speed magnitudes when damping tug steering. Both normal and
  accelerated pushback now damp reverse steering as well as forward steering.
- Use the magnitude of the next turn's heading change for speed lookahead.
  A negative heading change must not become a negative remaining distance.
- Use the route controller's corrected fixed-axle position for final-straight
  steering neutralization, not the aircraft origin. The one-metre threshold
  and the existing final-segment and 2x-terminal-steering gates are unchanged.
- Project tug speed using the detected nosegear's steering array element,
  rather than implicitly reading element zero.

Production changes are restricted to `src/bp.c`, `src/driving.c` and
`src/pushback_motion_force.h`. An exact-source test checks these changes
against commit `6f6e14ebe22d870282fe81e837f642b8abf4b03f`, including preservation
of the brake owners and both heading integrations.

## Dry Validation

`tests/run_pushback_speed_tests.py` runs the actual extracted controller and
driving functions, not replacement implementations of these owners.

- 212 focused cases: 24 mirrored damping cases across all speed factors and
  asymmetric angular limits; 64 lookahead cases including north crossing and
  180-degree boundaries; 64 endpoint-reference cases; 60 selected-gear speed
  projections across all ten gear indices and three speed factors.
- Historical 5,040-case route comparisons and exact 1x movement traces use
  frozen sources with only the four explicit corrections applied. Replacement
  counts and the production source allowlist are checked independently.
- A separate unchanged `6f6e14e` controller executable runs the original 45
  KSEA N16, BGTL and KBNA route/cadence/factor cases. Every corrected endpoint
  error must be no larger than its corresponding original result, within
  numerical precision (`1e-9`). The original additional `old 1x + 0.5 m`
  faster-motion allowance remains unchanged.
- The original STOPPING, Fast brake handoff, Classic route, nosewheel producer,
  preferences and other regression suites remain part of `run_all_tests.sh`.

The separate original baseline matters: KBNA at 20 fps improves from about
1.97 m to 1.02 m at 1x, while its 2x result remains about 2.16 m. Comparing
only against the improved 1x result would misidentify the unchanged 2x result
as a new regression. This is not proof of exact endpoint positioning.

Independent review accepted the production scope and strengthened acceptance
checks without blocking findings. The complete macOS and Linux/GCC dry suites
passed on 2026-11-30. Logs and build/deployment evidence live
outside the source checkout in `/Users/wahltho/dev/BPB/steering-review-20261130`.
Dry-model results and installed-file parity do not establish simulator
acceptance or prove that every reported unusual curve has been eliminated.

## Duplicate Heading Advancement: Analysis Only

On the attached master path, `bp_run()` first calls `tug_run()` or
`tug_run_attached()`. Its implementation persistently advances `tug->pos.hdg`.
The subsequent `tug_pos_update(..., B_FALSE)` adds another increment before
reanchoring the tug position to the nosegear. Neither update is a discarded
predictor or a half-time step. Their speeds can differ, so the total is not
necessarily exactly twice a single increment.

This behavior predates the speed feature and was deliberately preserved for
compatibility. At 1.5x/2x the first contribution uses normalized previous speed
and scaled local time; the second uses measured physical speed and simulator
time. In slave mode, the second update instead overwrites heading with
aircraft heading plus nosewheel steering. Position-only rendering does not
advance heading. `turn_nosewheel()` additionally predicts relative angle
locally and writes the nosewheel command and aircraft quaternion correction;
it does not perform a third persistent tug-heading increment.

No heading-integration change is included. A future correction would need
one explicit attached-master heading owner and separate validation of free
driving, slave tracking, articulation stops, quaternion correction, attachment
transitions and all speed factors. Simply deleting one update is not covered
by this review or authorization.
