# GT4 vehicle physics on GT2 courses

**GT2 is the default for every car.** GT4 and Hybrid are experimental offline modes.

## Ownership

GT4 vehicle dynamics, drivetrain and tyre routines run against a converted GT2
collision surface. The conversion uses collision-grid polygons, including the
integer-centroid triangle fan used for non-planar GT2 quads. It does not use the
render mesh or substitute a similar GT4 course.

GT2 retains the race shell, laps, results and shared
car/wall contacts. Hybrid assigns native GT4 dynamics to imported catalogue cars
and active GT4 replacements. Replacements resolve the old GT2 ID through the
model-pack manifest and GT4 catalogue model code. Other cars keep GT2 dynamics.

The native solver runs at 60 Hz: two steps per 30 Hz host tick, one per 60 Hz host
tick. Countdown holds do not advance native dynamics. Other host frequencies are
rejected. Native and host contact response are synchronized before the GT2 ground
pass, then the native pose and wheel suspension are restored for rendering.

## Switching physics

The solver is compiled into the game. Its C++ routines read initialization tables
from the US v1.01 `CORE.GT4` image and vehicle and tyre parameters from SpecDB.
The [GT4 data exporter](GT4-CARS.md) installs these files under
`runtime/modelsets/gt4/physics/` when converting GT4 USA v1.01. Older bundles
and Spec II imports lack this data. Run a fresh USA v1.01 ISO conversion to
enable GT4 and Hybrid on GT2 tracks.

For development, `GT2_GT4_NATIVE_DATA` overrides the installed pack.
The legacy `runtime/gt4-native/` directory is still supported as a fallback.
Both use the following layout.

- `CORE.GT4` from GT4 US v1.01 (SHA-1 `30031137ce494323816bb707b90d3ec0d07937d2`)
- `vol/specdb/GT4_US2560/` with the database and label files from that disc
- `COMPONENTS.json` containing `{"format":"gt4-native-source-data","version":3,"components":["physics"]}`

The full export also includes `ai` in the components list and installs the original
`vol/crs/*.ad`, `surfaces/*.rnw4` and `environments/*.env0` files. On both GT2 and GT4 tracks,
**Physics & AI** assigns the same engine to driving decisions and dynamics for each
opponent. On original GT2 courses the adapter converts the racing lines, corner
radii, elevations and grip classes at race setup. Both the driver and its targets
use GT2 lap distances. The driver can use alternate lines where the course has
them. Single-line rally courses keep their original route. A missing or invalid
main line leaves driving decisions with GT2 and the menu shows **AI: GT2**.

Open **F10 > Race settings > Physics & AI** during an offline race. Use left, right or Enter
to switch modes without restarting. The player label shows the active physics engine.

- **GT2** uses GT2 physics for every car, including imported cars.
- **GT4 (experimental)** uses GT4 physics for every car. Cars without a GT4 mapping use converted GT2 parameters.
- **Hybrid (experimental)** uses GT4 physics for imported cars and active GT4 replacements. Other cars keep GT2 physics.

Retries keep your selection. New events start in GT2 unless a custom launcher
explicitly sets `GT2_EXPERIMENTAL_PHYSICS` to `hybrid` or `gt4`.

Switching transfers pose, velocity, engine speed, gear and wheel motion.
Tyre and solver histories restart. Network races and replays lock the selector.
In-session replays can reproduce physics changes. Using an experimental mode
disables legacy replay and ghost recording for the rest of that event, even
after switching back to GT2. Existing ghost files remain intact.

## Regression checks

The surface check takes a local GT2 disc directory and optional course name
(or `--all`). The vehicle, race and attachment checks take the GT2 disc directory
and native data directory:

- `gt4gt2surfacechecks`: course collision conversion and native height queries.
- `gt4gt2vehiclechecks`: native surface-table initialization, sand resistance,
  acceleration, braking, landing, missing-road contacts and re-placement.
- `gt4gt2racechecks`: player controls, countdown, equal-time 30/60 Hz motion,
  finished-player input isolation, mixed/native collisions and wheel animation.
  Extra arguments `seattle 7800 varied` enable a bounded two-lap mixed-field run
  with eight different GT4 cars and eight GT2 cars.
- `gt4gt2attachchecks`: production Hybrid attachment and repeated race setup in
  Arcade/GT Mode, at both host frequencies; repeated live switching, preserved
  race/car state, motion continuity, failed-switch rollback and GT2-only fallback.
  Requires the imported R32 fixture.
- `gt4gt2modechecks`: all three modes, active/inactive replacement packs, both
  Corolla rally IDs, original GT2 cars and an imported car at 30/60 Hz. Checks
  live state preservation, converted parameter units and acceleration on Seattle
  or Tahiti Dirt (`disc native-data course`).
- `gt4gt2careerchecks`: a driven full lap with a mixed 16-car field, player finish
  time/position, career statistics/prize accounting and stable cooldown results.
- `gt4gt2catalogchecks`: every distinct model in the installed GT4 catalogue,
  including a longer acceleration window for the earliest low-power vehicles.
- `gt4_gt2_driver_checks.py <gt2game> <GT2 Arcade disc> <GT4 physics directory>` checks lap completion on Seattle, Tahiti Dirt in both directions, Laguna Seca Reverse and Super Speedway Reverse. It also checks braking off the oval and position changes on Seattle.
- `gt4_gt2_live_switch_checks.py`: hidden production menu switching through all three
  values, actual player solver labels, and replay exclusion after returning
  to GT2. Takes executable, disc, native data and a fresh output directory.
- `gt4_gt2_arcade_rally_checks.py`: enters Arcade Rally through its menus using
  Corolla, drives, exits through session results and checks that no incompatible
  GT2 replay is started. Takes executable, Arcade disc, native data, saves and a
  fresh output directory. Copies saves for the run.
- `gt4_gt2_render_checks.py`: hidden production runs with and without a legacy
  replay-output request. Native telemetry must match and GT2 recording must work.

Run dynamic checks against both Arcade and Simulation disc data. The frequency
check compares three seconds of acceleration, not an equal number of frames.
Its old fixed-two-step implementation fails with different speed and position.
The finished-player check injects the terminal race state and compares conflicting
inputs; it does not replace an end-to-end career finish/award test.

Configure `GT2_NATIVE_TEST_DISC` and `GT2_NATIVE_TEST_DATA`, build the
executables above, then run `ctest -L native-gt2 --output-on-failure`. These tests
require owned data; ordinary builds do not need those paths.

## Scope

Native race settings initialize the rolling-resistance and surface-wave tables
from CORE, as well as the tyre parameters. GT2 classes 0..5 retain their indices;
class 6 follows GT2's class-5 fallback. GT2 keeps its own off-course bookkeeping.
Missing native contact queries retain the last wheel ground height, as the ported
GT4 routine does. The adapter does not invent a teleport on GT2 resetState.

Imported cars and GT4 replacements use stock GT4 catalogue entries. Translating
GT2 career tuning parts into GT4 parts for these cars is a separate feature.
Original GT2 cars forced into GT4 mode transfer configured geometry, mass, engine,
transmission, brakes and suspension into native parameters. GT4 tyre curves and
solver-only defaults come from the native four-wheel template. Native replay/network
serialization is also outside this offline adapter. The tests cover race-shell
and career-result accounting; physical driving feel and headset performance still
require playing the candidate and are not established by host tests.


### Player steering and camera regression checks

Player stick input uses GT4's DualShock 2 analog steering (mode 2) and keyboard/D-pad input uses its pressure D-pad steering (mode 3, full press), as GT4's input mapper reports them; both include native speed-dependent limits. GT2 already applies the same DualShock stick deadzone, so the stick value passes through linearly. On tarmac mode 2 reaches the steering target faster than mode 3; on dirt GT4 uses the same rates for both. Physical wheel input and the host AI angle request retain direct mode 6. The camera follows the final external solver attitude; its spring state advances once per host tick, without retaining the discarded GT2 suspension attitude.

`gt4gt2modechecks` also exercises Corolla Rally keyboard, stick and wheel steering at 30/60 Hz. It checks camera pitch-offset consistency, steering response at the first input tick and preservation of direct wheel range. An optional fourth argument writes per-step handling telemetry as CSV (rate, input kind, tick, pitch, camera pitch, camera pitch offset, mismatch, wheel angle, speed).

The previous adapter fails this test with a 455-unit first-step steering jump and a 9-unit camera mismatch; the corrected adapter measures 13 and 0 on Tahiti Dirt and Seattle. Hidden production-menu checks cover Rally entry and results. These checks do not replace subjective driving/comfort acceptance.

### Engine sound

GT2's car sound and exhaust effects read the engine load, turbo spool, blow-off
and flame state produced by its drivetrain step. That step is discarded for
native cars, so the adapter advances the same GT2 turbo/load model from the
native throttle and engine speed once per host tick. Without it the engine load
stayed at its start value of 0 and the exhaust volume at a quarter of full throttle.

### Dirt race setup

Host dirt courses select the car's front/rear tyre category 11 from the GT4
catalogue and conductor race kind 2 before placement. Native placement then
applies GT4's dirt steering setup and disables the road stability/traction aids.
Tarmac setup remains unchanged; a car with no catalogue dirt tyres retains its
existing tyre entry.

`native_gt2_dirt_handling` checks Corolla's tyre identity, disabled dirt assists,
and left/right circles at 30% and full throttle on a flat dirt surface. It checks
that steering does not request brake/handbrake and that the car completes a circle
without a sustained stop. Full-lock power slides can briefly reverse the body's
forward velocity, so the stop check uses planar speed and duration.

The Controls menu also offers `Right stick: Throttle / brake`: up accelerates,
down brakes, with a centre deadzone and analog travel. The setting is independent
of the custom button layout, takes effect on resume, and preserves stronger
button/trigger input. It is off by default and stored as `pc_right_stick_pedals`.
