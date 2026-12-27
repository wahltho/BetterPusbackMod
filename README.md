# About BetterPushback Mod

This fork uses X-Plane native panel graphics exclusively. Its minimum is
**X-Plane 12.4.4r2** (XPLMGetVersions: 12440, internal version: 124419).
Later builds and versions are accepted when they provide XPLM 440 or newer
and all eight native panel functions. Older hosts or missing version data
fail initialization before any window or command is created.
There is no OpenGL, GLEW or XPWidgets fallback. This requirement applies to
this fork, not to the upstream binaries linked below.

The planner, Classic controls, cab hints, Ground Operations and Preferences
use the same native renderer. See [native graphics](src/ImgWindow/README.native.md)
for standalone tests, the SDK contract and dependency provenance.
It provides an overhead view to plan a pushback route and
accomplishes a fully automated "hands-off" pushback, letting the user
focus on aircraft startup and other pilot duties during pushback. It can
of course also tow you forward, or perform any arbitrarily complicated
pushback operation. To increase immersion, it speaks to you in a variety
of languages and accents, simulating ground staff at various places
around the world.

In this fork, the planner and live tug use BetterPushback's original route
construction, segment steering, turn tracking, stopping, and approach
geometry. The planner's blue line therefore describes the legacy planned path.
A smooth, uniformly shaded magenta band marks a wingspan-wide visual-clearance
area around it, but does not perform automatic collision detection.

Development of the compact ground-operations experience is governed by the
tracked [UI design](GROUND_OPS_UI_DESIGN.md) and the fork's complete
[implementation roadmap](ROADMAP.md). These documents define the approved
five-stage compact rail, live workflow panel, performance guardrails,
phased delivery, and acceptance gates. Active crew audio prompts are mirrored
as panel captions. Build and simulator evidence for every phase is retained in the
[verification record](PHASE_TESTING.md).

The Ground Operations workflow first displays the parsed departure-airport
identifier and an amber **Call tug** action. There is no artificial timer or
automatic dispatch: connection begins only when the pilot presses the button.
The ground crew then performs approach and nose-gear capture automatically.
Capture ends at an amber **Plan push** gate with no lift performed; lift starts
only after the pilot opens the planner and accepts the push route.

The planner opens for manual route placement and does not generate a route from
wind or runway data. When the live nosewheel uniquely matches a published
`apt.dat` start within 1 metre and 1 degree, an accepted route can be stored by
airport, gate or stand, and compatible aircraft profile. Each matching profile
has two independent saved-route slots with explicit selection and replacement.
Saved-situation, arbitrary-position, off-anchor, and Emergency Tow routes remain
session-only and cannot load, replace, or save persistent routes.
BetterPushback validates its derived airport database against the active scenery
order and every contributing `apt.dat` file at startup. Adding, removing, or
updating custom scenery automatically rebuilds that airport database without
deleting the separately stored push-route slots.

Ground Operations can be shown as a compact five-orb stage rail, expanded into
the complete status and action panel, or popped out as a native X-Plane window
and moved to another monitor. It opens automatically in the compact
presentation when BetterPushback connects to the simulator, regardless of its
last presentation. The pilot can expand, show, or hide it normally. Outside an
active operation it automatically hides while the aircraft is taxiing and
returns when the aircraft stops on the ground. An explicit pilot Show command
can keep it visible while moving. During an automatic push,
**Pause/Resume** retains
the accepted route and steering state, while **End operation** stops safely and
continues through the normal disconnect sequence at the current position.
The Preferences window offers Standard, Large, and Extra-large interface sizes;
each selection scales the full layout and its controls together with the text.
The global **Auto-expand for pilot actions** preference lets the pilot leave
Ground Operations compact: a newly required action expands the panel, except
for **Call tug** and **Call tow back**. An automatic one-second delay collapses
only that automatically opened panel after the action is complete. While this
preference is enabled, completing a pilot action collapses an expanded panel
regardless of whether the plugin or the pilot expanded it. Hidden windows are
not changed.
The checkbox takes effect immediately; Save preferences keeps it for later
simulator starts.
The per-aircraft **Auto disconnect when done** preference can complete the
post-push disconnect and final clear-signal acknowledgement without another
pilot input after the requested parking brake has been set. The normal tug
lowering, separation, side-clear movement, audio, and signal timing are retained.

After a completed normal operation, **Call tow back** starts a guarded one-time
Emergency Tow. The tug returns and connects, the manual planner opens at the live aircraft
position, and the plugin returns to its normal start state after towing and
disconnect are complete. Emergency Tow does not use the saved-route cache or
render the wing walker. Normal pushbacks retain the accepted STOP, STANDBY, and
CLEAR wing-walker sequence when the global **Display marshaller** preference is
enabled. The marshaller faces the aircraft and is anchored to his initial world
position so early aircraft movement cannot make him follow the aircraft.

### About this Fork and Copyright

Better Pushback is developed by "Saso Kiselkov". So if you see this project or else, just contact me.
I just did it, to "keep it a life on X-Plane 12". I will always respect that this is your code,
and you are the father of this application. Hope you accept this as there was no answer from your side.

There is no idea to steal it from you. If you don't like this effort. Just say and I will stop it, no question.

Thanks

## Downloading BetterPushback

You can get the last binary release from here:

https://forums.x-plane.org/files/file/90556-better-pushback-for-x-plane-1112

Some Beta / Pre-Releases can be found here:

https://github.com/olivierbutler/BetterPusbackMod/releases

(Please be aware that pre-releases maybe still has some issues inside and maybe is not final tested.)


## Building BetterPushback

Build prerequisites and the reviewed toolchain are documented in
[README-docker.md](README-docker.md). The Mac version is built natively with
Xcode/AppleClang; Windows and Linux are built with the pinned Ubuntu 22.04
amd64 Docker image. The build uses a verified, independent dependency prefix
specified by `BPB_DEPS_ROOT` (default `~/dev/BPB/deps`), rather than a sibling
libacfutils checkout. See [deps/README.md](deps/README.md).

>Note: __on macOS only__ , by using the option ```-f```, the script will build also the linux and windows versions. see ```README-docker.md```. Use ```-m``` on a development build to emulate the enlarged macOS Ground Operations layout on Windows or Linux.

Use `-t` for development telemetry and `BPB_DRY_RUN=1` to inspect the build
plan without compiling. The build host requirements do not imply a particular
minimum supported simulator or macOS version.

### Operational interface selection

The global **Pushback interface** preference selects either the Ground
Operations panel or the original BetterPushback **Legacy magic squares**.
The choice is remembered across simulator starts and the two interfaces are
mutually exclusive. Both use the same planner, commands, tug controller,
physics, route cache, and automatic-completion option.
When legacy mode is selected, the original per-aircraft **Magic squares
position** slider is available in Preferences and moves the complete stack
vertically between 20% and 80% of the selected monitor.

Ground Operations presents disconnect/reconnect and clear-signal actions in
the panel. Legacy mode restores the original shortcut windows and its original
disconnect/reconnect buttons. Enabling **Auto disconnect when done** for the aircraft
preference completes the post-push actions automatically in either mode.

### Optional legacy routes and Fast Ground Handling

**Legacy route recall** is a separate, default-off preference for both
interfaces. It recalls and saves routes using the original position/heading
cache without the newer gate-slot dialogs. Existing in-session plans are
retained when calling the tug. Emergency Tow remains session-only, and the
newer gate-route slots are not changed by this option.

**Fast Ground Handling** independently skips artificial waits and timed handling
animations, not tug travel, towing or required pilot acknowledgements. Its
parking-brake handoff stops BPB's own pedal-brake writes after confirmation,
then waits for both pedal-request readbacks to fall below the existing threshold
while the parking brake remains set. It never writes a synthetic release zero
on the successful handoff path. After verification, renewed pedal presses do
not block lowering or disconnect; losing the parking brake restores BPB's hold.
While waiting, the status asks the pilot to release the pedals or abort.

**Pushback speed** is an independent global preference below Fast Ground
Handling: Normal (1x), 1.5x or 2x, with Normal as the default. Save preferences
to retain the selection; it is captured when the next operation starts.
It speeds up automatic towing and pushback, including curves, acceleration
and deceleration. X-Plane's simulation speed and parking-brake checks do
not change. Manual towing, tug approach/departure and handling animations
are not sped up. After upgrading from the old cruise-limit option, select
the desired speed again; the new option defaults to Normal.

The old **Classic Mode** preset is retired. Existing enabled Classic settings
are migrated once to Legacy magic squares, automatic completion, marshaller
off and Legacy route recall on; existing explicit values of the new settings
are retained. The Fast setting is retained independently. Fast and Legacy route
recall remain global and are saved through Preferences. Auto disconnect follows
the upstream per-aircraft setting, falling back to the previous global value
when no aircraft-specific value exists.

The global build script is located here and is called '```build_release```'.
Once you have the pre-requisite build packages installed, simply run:
***
```
$ ./build_release [-f]
```
On macOS this verifies the pre-provisioned dependencies, builds all three
platforms, audits the linked binaries and creates the local plugin directory
and versioned ZIP. It does not rebuild the third-party dependencies or deploy
to X-Plane. Public distribution is separately blocked pending complete
source, license, attribution and static relink review.
***
```
$ ./build_xpl.sh [-f]
```
This builds the requested `.xpl` files. All requested artifacts must pass the
link contract before the output XPLs and their local package copies are
promoted together; failures leave the previous qualified outputs intact.
***
```
$ ./install_xplane.sh --both --dry-run
$ ./install_xplane.sh --both --apply
```
The installer requires Python 3 and rsync. It previews the local installation by
default. Select `--local`, `--remote` or `--both` and explicitly pass `--apply`
to update the three XPLs and USER_GUIDE, TELEMETRY and THIRD_PARTY_NOTICES.
It reads the package in `$BPB_LOCAL_WORKSPACE/BetterPusbackMod-main/BetterPushback`
(default workspace: `~/dev/BPB`). Use `--package`, `--local-root`, `--remote-root`
and `--backup-root` to override paths. Targets must already be installed.
Changed files are backed up under the local workspace's `install-backups` before
copying with `rsync -a --checksum`. SHA-256 verification covers both backups and
installed files. No deletion, quarantine changes, asset or preference updates.
If a copy fails, inspect the reported backup before retrying. Restart X-Plane
to load new binaries.
***

For details on how to add tug liveries, see
`objects/tugs/LIVERIES_HOWTO.txt`.

To add a voice set, see `data/msgs/README.txt` for the information.

## Running the regression tests

The focused regression matrix requires a POSIX shell, C/C++ toolchain, Python 3,
and the same verified independent `BPB_DEPS_ROOT` used by the plugin build.
Run all current suites with:

```
$ ./tests/run_all_tests.sh
```

## User guide

See [USER_GUIDE.md](USER_GUIDE.md) for installation, the Ground Operations
color language, the normal pushback workflow, saved routes, Pause/Resume,
Emergency Tow, recovery controls, and the current/future roadmap.

## Commands

BetterPushback registers these X-Plane commands:

- `BetterPushback/start`: Start pushback (or reopen the planner as **Change
  plan** during the connected parking-brake hold).
- `BetterPushback/pause_resume`: Pause or resume automatic pushback
  without discarding the accepted route.
- `BetterPushback/stop`: End pushback and disconnect. This retains the legacy
  command path for compatibility but is presented distinctly from Pause.
- `BetterPushback/start_planner`: Open the pushback planner.
- `BetterPushback/stop_planner`: Close the pushback planner.
- `BetterPushback/connect_first`: Connect the tug before planning/pushback.
- `BetterPushback/call_emergency_tow`: Call the tug back after a completed
  operation for a one-time Emergency Tow.
- `BetterPushback/ground_ops_show_hide`: Show or hide Ground Operations.
- `BetterPushback/ground_ops_expand_collapse`: Expand or collapse Ground
  Operations.
- `BetterPushback/disconnect`: Internal compatibility command used by the
  automatic physical-disconnect sequence.
- `BetterPushback/cab_camera`: View from the tug cab.
- `BetterPushback/recreate_scenery_routes`: Recreate scenery routes from WED files.
- `BetterPushback/preference`: Open the preference window.
- `BetterPushback/reload`: Reload BetterPushback (disabled if pushback is running,
  the planner is open, or the preferences window is active).
- `BetterPushback/abort_push`: Abort pushback during coupled push.
- `BetterPushback/manual_push_left`: Turn the tug left (manual push).
- `BetterPushback/manual_push_right`: Turn the tug right (manual push).
- `BetterPushback/manual_push_toggle`: Toggle manual push direction.
- `BetterPushback/manual_push_start`: Start/pause manual push (yoke used).
- `BetterPushback/manual_push_start_no_yoke`: Start/pause manual push (no yoke).

Note: For coupling add-ons, only `BetterPushback/start` is intended to be
mirrored to the slave. Other commands remain local.

The Ground Operations **Call tug** button dispatches
`BetterPushback/connect_first` through the normal command handler.

### Independent dependencies

The required platform-specific SDK and static third-party libraries are
defined in [deps/manifest](deps/manifest), with versions, provenance and
artifact hashes. Follow [deps/README.md](deps/README.md) to provision and
verify the independent prefix. BPB-owned support code retains its applicable
CDDL and source notices; the historical libacfutils project remains a
provenance reference, not a required linked library or build checkout.

### CREDIT

Original version by skiselkov: https://github.com/skiselkov/BetterPushbackC

### DISCLAIMER

BetterPushback is *NOT* meant for flight training or use in real avionics. Its
performance can seriously deviate from the real world system, so *DO NOT*
rely on it for anything critical. It was created solely for entertainment
use. This project has *no* ties to Honeywell or Laminar Research.
