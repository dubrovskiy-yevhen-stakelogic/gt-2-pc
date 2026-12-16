# GT4 data export

The optional pack adds 722 cars from retail GT4 or 744 from Spec II to the GT2
catalogue and provides 388 replacement models for existing GT2 entries. GT2 and
GT4 cars can participate in the same race.
The [README](../README.md#gt4-cars) has the tested image revision, a gameplay
screenshot and the full list of 66 models with restored original interiors.

## Required data and tools

- Your **Gran Turismo 4 USA v1.01 (SCUS-97328)** or **Gran Turismo 4 Spec II
  v1.10 (SCUS-97436)** ISO. The importer verifies its table-of-contents
  fingerprint before conversion. Other revisions are rejected.
- Your prepared **GT2 USA Simulation v1.2** disc directory, and optionally
  **USA Arcade v1.1** for a second catalogue overlay. A complete BIN is also accepted.
- On Windows, the launcher automatically prepares Python, Pillow, NumPy and
  the .NET 8 SDK when needed. No manual Python installation or administrator
  access is required. Tools are cached under `%LOCALAPPDATA%/GT2-VR/Tools`;
  Windows app aliases, system PATH and long-path settings do not need to be changed.
- Direct Python commands on other platforms require Python 3.11 or later with
  Pillow and NumPy, and the .NET 8 SDK.
- The complete release's `tools` directory contains the Windows native
  exporters. Building from source instead requires CMake 3.22+, a C++20 compiler
  and the `gt4-import-tools` and `gt2tool` targets.

The first conversion builds pinned GTPS2ModelTool/PDTools source and the bundled
catalogue reader. It needs GitHub and NuGet access. Source archives are checked
against pinned hashes before building. No game images or preconverted cars are
downloaded. For offline conversion, supply previously built model/catalogue tools
with `--model-tool`, `--catalog-tool` and `--offline`.

## Prepare the complete pack

On Windows, double-click **EXPORT-GT4-DATA.bat** in the extracted complete
release and choose **Quest** (the default) or **PC / PCVR**. For Quest, connect
one headset with GT2 already installed and allow USB debugging. Select the
**GT4 ISO** in the first file picker. **Simulation means
GT2 Simulation**, not another GT4 image: an installed Simulation disc is detected
automatically, or the next picker asks for its BIN. The optional final picker
accepts GT2 Arcade; cancel it for Simulation only.

The launcher finds the bundled native exporters, prepares missing tools and
creates the verified `gt4-models.tar` bundle when conversion finishes. The first
run requires internet access for tools and their dependencies; later runs reuse
the cache. All downloaded tool archives are checked against pinned hashes.

A fresh **GT4 USA v1.01** export includes cars, music, engine sounds, 81 circuit layouts, physics and AI.
The installer keeps the circuits under `modelsets/gt4/gt4-tracks` and their native
driving data under `modelsets/gt4/physics`. Select **F10 > Race settings > Physics & AI**
on a GT2 or GT4 circuit to try [GT4 or Hybrid](GT4-GT2-PHYSICS.md#switching-physics).
Spec II exports contain cars only. Older bundles still work.
Choose a fresh conversion to add the new data. Keep your bundle private.

After conversion, the importer installs the data on the selected destination.
For Quest it automatically transfers and extracts the bundle, then verifies
every installed file and application read access. No manual copying or terminal
commands are needed. This car update retains the installed APK, discs, saves
and settings. The game is stopped for the update and is not launched afterwards.

If a prepared bundle is found, the importer offers to install it without another
conversion. An interrupted transfer can be retried the same way. The window
stays open with the result, also saved as `INSTALL-GT4.txt` beside the bundle.
Each run saves a console log under `work/import-logs`, including failures.
Choose **keep bundle for later** only when installation is not wanted yet.

For explicit paths, run:

```powershell
./EXPORT-GT4-DATA.bat -Iso "D:/Games/GT4-USA-1.01.iso" -Simulation "runtime/simulation" -Arcade "runtime/arcade" -Output "work/gt4-090"
```

Use your actual image and runtime paths. `EXPORT-GT4-DATA.bat` wraps the same
pipeline with PowerShell parameters `-Iso`, `-Simulation`, `-Arcade`, `-Output`
and `-Build`. Use `-Target Quest` or `-Target PC` to select installation explicitly;
`-Target BundleOnly` only prepares the bundle. `-Bundle` installs an existing
bundle without conversion. The bundled `tools` directory is selected automatically.

The output must be a new directory under this checkout's `work/`. Preparation
keeps intermediate assets in a `.preparing` directory and only renames it after
all stages succeed. Conversion itself does not modify an installed game; the
following installation step updates only GT4 assets and retains saves. Conversion
processes the full catalogue and can take a while; progress and stage logs are
kept beside the generated files.

The final directory contains:

- `modelsets/gt4`, including `native-v16`: body models, paints, materials,
  authored interior choices and recovered wheel poses.
- `expansions/simulation` and, when requested, `expansions/arcade`: separate
  catalogue overlays for the two discs.
- `READY.json`: counts and source identity. A complete retail 1.01 result has
  1,110 model mappings, 722 added catalogue entries and 89 authored-interior
  mappings; Spec II 1.10 has 1,132 mappings, 744 entries and 40 profile-based
  authored interiors.

`--models` is a developer diagnostic option. A subset does not produce an
activation-ready catalogue and must not be installed as the complete expansion.

## Install on desktop

Choose **PC / PCVR** in the importer for automatic installation. For an explicit
runtime directory, close the game and run:

```powershell
./scripts/install-gt4-pack.ps1 -Bundle "work/gt4-090/gt4-models.tar" -Runtime "C:/Games/GT2/runtime"
```

Use the runtime directory containing `arcade/` and `simulation/`. If preparing
only Simulation, cancel the optional Arcade picker. Python is prepared
automatically. The installer checks every bundle file before replacing model and
catalogue directories. Existing GT4 assets are retained under `gt4-backups/`;
disc data, saves and settings are preserved. Close the game before installing.

Start the usual desktop or PCVR launcher. Enable **GT4 models** in Graphics if
that setting was previously disabled. The replacement toggle affects existing
GT2 entries; added GT4 catalogue cars still use their required models.

## Install on Quest

Choose **Quest** in the importer to transfer, unpack and verify the cars
automatically. If the bundle already exists, accept its reuse when prompted.
For a full game installation that also includes a prepared bundle, the normal
release installer additionally accepts:

```powershell
./native/scripts/install-player.ps1 -Target Quest -Gt4Bundle work/gt4-090/gt4-models.tar -InstallDir "C:/Games/GT2/runtime" -Serial YOUR_QUEST_SERIAL
```

The installer updates the APK and transfers the prepared discs and GT4 bundle.
It also prepares Python automatically when a GT4 bundle is selected.
Use the same APK signing identity as the installed release. Do not uninstall to
work around a signature mismatch. Back up saves before changing installations;
see [save transfer](SAVE-TRANSFER.md).

## Limits

GT2 physics is the default for every car. **F10 > Race settings > Engine sound** switches independently between GT2 (default), GT4 and Hybrid.
**F10 > Race settings > Music** selects GT2 (default) or GT4. The exporter reads the 65 racing songs
listed in `bgm/us/ads.inf` and stores them in `modelsets/gt4/music`. A fresh export is required for older bundles.
The export stores stock intake and exhaust banks in `modelsets/gt4/audio`. GT4 uses all available matches.
Hybrid uses them for imported cars and active replacements. Missing banks fall back to GT2.
Generated cabins can have fitting
or clipping errors; the full catalogue has not been checked manually. Saved cars
from the expansion require its catalogue and mandatory models to remain installed.
The browser version does not load the native GT4 pack.

Spec II has no separate verified CORE image, so its pack has no recovered
showroom wheel poses. The runtime fits GT2 donor wheels to the imported arches
instead; retail 1.01 keeps the recovered native wheel geometry. Spec II's
open-car models also differ from the hash-bound retail sources, so the 49
reviewed open-top cabin decisions are not applied; those cars use generated
cockpits. The 40 profile-based authored interiors are retained.

The pack exports only the paint colours the matching GT2 car can select, and
never more than 32. GT2 stores a car's paint count in five bits, so further GT4
colours cannot be reached. Paint images are stored as small deltas against the
base texture — a palette remap, a changed rectangle or a sparse pixel list — not
as a full copy of every texture for every colour. Cars with one paint export one
colour, not the full GT4 set, and the native loader applies the delta when that
paint is selected.

## Build the native exporters

```powershell
cmake -S tools/gt4import -B build_gt4import
cmake --build build_gt4import --config Release --target gt4-import-tools
```

With a multi-configuration generator, executables are under `build_gt4import/Release`.
The main project also builds these targets alongside `gt2tool`. All required
CAR4/MDLS/Tex1, SpecDB and showroom-pose source is included; a separate GT4
development checkout is not required.
