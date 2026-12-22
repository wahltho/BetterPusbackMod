# Articulated towbar tug

## Model and geometry

The TEVY Aircraft Pushback Tug v1 LOD0 asset is licensed CC0 1.0, as
recorded on the [asset page](https://tevy.dev/models/pushback-tug) and in
the original GLB metadata. Original SHA-256:
`ca034992e2af9fdf42e79cc40c11f4796b338cb52b8b53337ce0ecc17ea28d09`.
The converted OBJ8 and texture are in `objects/tugs/TEVY-Towbar.tug/`.
The editable Blender source, conversion tools, previews and clearance report
are retained in `~/dev/BPB/towbar-model-evaluation/animated/`.

Wheel recesses and axle/knuckle geometry were corrected, with a 26.1 mm
ground datum correction. The wheelbase is 3.40 m and wheel radius 0.5961 m.
Readback validated 514 conservative continuous wheel-roll envelopes, 1728
sampled wheel poses, 3267 sampled towbar poses and 32 light combinations.
The towbar is 4.485331 m pin-to-pin. Its pivot is 3.30 m behind the tractor
origin at 0.58610 m above level ground; the aft pin vector is
`(0, -0.220037629, 4.479930830)` in OBJ8 coordinates.
The yaw range is +/-60 degrees, pitch -1 to +12 degrees, carry +6 degrees.
At a pin height of 0.30 m the bar clears a level surface by only 7.8 mm;
at carry pitch the clearance is about 160 mm. No terrain sweep or actual
aircraft tow-fitting collision check is implied.

## Integration boundary

- `LIFT_TOWBAR` models participate in the normal randomized selection using
  the same model, aircraft and airport filters as grab and winch tugs, plus
  the towbar pitch and articulation limits. The aircraft-specific Tug model
  preference can request any installed model by name without bypassing the
  compatibility checks; Automatic is the default for each ACF filename.
  The former global selection is not inherited. Towbar models are excluded
  from emergency and shared-cockpit selection, which always use Automatic.
- `bp_bar_state_t` owns the two joints. The tractor pose follows the two
  pin closures; the existing flight-loop owns motion and the drawing path
  only follows the resulting pose. The aircraft nose gear remains grounded.
- The model reuses wheel, Ackermann steering, lighting and engine animation
  interfaces. Two appended instance channels, `bp/anim/towbar_yaw_deg` and
  `bp/anim/towbar_pitch_deg`, drive the new bar animation.
- The seated driver, left/right clearance poses and their pin, flag and
  illuminated night baton reuse the original AST-3F artwork and the existing
  `bp/anim/driver_orientation` and `bp/anim/clear_signal` channels. The TEVY
  seat swivels with the seated driver; its cabin glazing is translucent.
  The cab camera is positioned inside the cabin beside the exterior HVAC
  unit. See `objects/src/TEVY Towbar/README.md` for the asset generation
  and offline verification procedure. No controller changes are needed.
- Reverse travel follows the existing aircraft route guidance via bounded
  inverse kinematics. Forward travel instead uses a preview of the route,
  projected to the tractor rear axle, to avoid the initial inverse-response
  amplification of reactive aircraft steering. The inverse solver enforces
  both joints and tractor steering bounds using measured nose-pin motion.
- At 1.5x and 2x, automatic route following also limits the aircraft speed
  using the attained nosewheel angle and the configured tractor towing
  speed. The tractor/aircraft travel ratio uses the same flight-loop pose
  interval at the two axles, not two differently timed speed samples.
  The cap tightens immediately and releases at the existing acceleration
  rate, including sub-millimetre crawl samples accumulated across frames.
  Automatic stopping alignment uses the same cap when requesting movement;
  its stop criteria, the 1x controller, manual operation and the articulation
  fault limits are unchanged.
- Parking-brake checks, brake handoff and legacy tug steering logic are not
  changed. The towbar goes through the same operation gates, but never
  writes leg extension or takes custody of the nosewheel rotation signal.

## Verification and release gate

`tests/run_towbar_tests.py` verifies the baseline source projection and
asset references, 24 automatic and 15 explicit model selection cases using
the production selector and AVL comparator, 360 individual articulation cases plus transition cases,
and 96 integrated route-guidance cases on an ideal bicycle aircraft plant
at 1x, 1.5x and 2x, including direction changes. The maximum measured
cross-track error in those cases is 0.77 m, with endpoint errors below
0.25 m and 1 degree. An additional 64 trace-shaped dynamic first-arc cases
cover 21.81 m and 29.11 m radii, 1.5x and 2x, mirrored turns, initial
offsets and irregular sample intervals; the uncapped comparison has 14
failures in the model. A relative-pose replay checks the cap across the
cadence discontinuity. The brake and nosewheel producer fixtures exercise
the new type with Fast enabled and disabled, including failed reconnect
without an extra pedal-brake release or leg write.
These are host-side tests, not X-Plane physics acceptance.

The host regression suite passed with temporary compiler wrappers demoting
existing Apple Clang warnings in vendored ImGui and libacfutils; no vendor
source or established build-chain changes were necessary. Complete logs are
retained at `~/dev/BPB/towbar-test-results/`.

Before distribution: check actual nose fitting height, full-lock clearance
on representative aircraft, nonlevel terrain, attachment/reconnect and
abort, pilot brake priority, both interfaces, Fast handling, 1x/1.5x/2x
movement, and day/night visuals in X-Plane. Shared cockpit and emergency
towing are intentionally not supported by this model.
