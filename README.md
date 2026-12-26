# Gran Turismo 2 PC, VR & Browser

A native C++ port with Arcade and Simulation, cockpit driving, desktop and VR
support. The browser compiles the same game code to WebAssembly and renders with
WebGL2. Gameplay fixes belong to the shared C++ code and reach each platform when
it is rebuilt.

## In-game settings

Launch GT2, choose your disc, then press <kbd>F10</kbd> in a game menu or during a race. You can change settings without leaving the game. A short press of **Start** during a race opens the original PlayStation pause screen.

| Platform | Open the settings menu |
| --- | --- |
| Desktop keyboard | <kbd>F10</kbd> |
| Gamepad | Hold **Start** for one second, or press **Start + Select** together. |
| Quest / PCVR | Click both sticks together (**L3 + R3**), or hold both grips and press **Menu**. On Quest you can also hold the left **Menu** button for one second. |
| Browser | <kbd>Shift</kbd> + <kbd>Q</kbd> |

<p align="center">
  <a href="docs/images/settings-home.png"><img src="docs/images/settings-home.png" width="640" alt="GT2 settings home with eight tiles, a preview of the current race and the red Resume button"></a>
</p>

Use the **arrow keys** to navigate, **Enter** to select and **Esc** to go back. In VR, use the stick to navigate, **A** to select, **B** to go back and the triggers to change values. Choose **Resume** to return to the game.

| Show the speedometer | Customize a race |
| --- | --- |
| [![HUD with Speed / RPM / gear switched on](docs/images/settings-hud.png)](docs/images/settings-hud.png) | [![Race settings with grid size, career options, physics, AI and audio](docs/images/settings-race.png)](docs/images/settings-race.png) |
| **HUD → Speed / RPM / gear → ON** shows the instruments. New profiles start with them on. Change **Speed units** to switch between km/h and mph. | **Race settings** lets you race up to 16 cars in supported events, adjust career laps and tyre wear, and set CPU Handicap. Import [GT4 data](#gran-turismo-4) to choose physics and AI, engine sound and music. |

Since 1.3.0, visual car damage and flat-screen bloom start enabled. CPU Skill stays on Original and Car sound stays on Original unless you change them.

- **Race settings > CPU Skill > Advanced** varies braking, cornering and pace for offline GT2 opponents. It also gives half of the opponents with weaker tyres on both axles the player's tyre compound.
- **Graphics and performance > Visual car damage** is on by default. It adds cosmetic dents, smoke and debris from the next race. Pit repairs clear dents.
- **Race settings > Car sound > Gain** makes your car louder in live races. Replays keep the original mix.
- **Graphics > Distance Fade** blends distant objects into the sky when you set a draw distance in metres. Flat views also offer **Edge Smoothing** and **Bloom**. Bloom starts on in flat mode. Vanilla and Low Spec turn it off. **Depth of Field** is available in the desktop flat view.

| Menu | What you can change |
| --- | --- |
| **Graphics** | Set resolution, draw distance, texture filtering and static course caching. Turn on the FPS profiler or set separate Quest AppSW rates for GT2 and GT4 tracks. |
| **Options** | Enable unlocks or turn on **Expanded garage** for up to 4,096 cars in Simulation. |
| **Content** | Switch discs, toggle HD textures and GT4 car models, or skip the PlayStation intro. |
| **Controls** | Remap inputs and adjust steering and vibration. |
| **Cockpit** | Adjust the seat, wheel and mirrors, or turn on clear glass. |
| **Campaign** | In Simulation GT Mode, start a new campaign or restore the previous one from backup. |

## Experimental headlights and visual damage

![Renault Clio V6 with both headlights on during a night race](docs/images/headlights-clio-night.png)

On Vulkan, press **H** to toggle the road beams on any player car in a single-screen race.
Headlights start off. Open **F10 → Controls** to rebind **Headlights** on the keyboard or choose **Controller buttons → Headlights** to assign a gamepad button. The gamepad binding starts unassigned.
Wheel and VR controller bindings are also available in their respective controls menus.

**F10 → Graphics and performance → Headlights** controls the following effects. Glow, beams and car shadows start off.

| Option | Effect |
| --- | --- |
| Headlight glow | Lights up the lenses and adds a warm halo. Hold **V** in chase view to see the front. |
| Volumetric beams | Makes the light cones visible in the air. |
| Beam quality | With volumetric beams enabled, switch between Standard (default), High and Ultra while driving. Higher levels smooth the edges and fade the light more gradually with distance. |
| Headlight car shadows | Cars in the beams cast soft shadows on the course. Uses simplified silhouettes for up to four nearby cars. |
| Breakable headlights | A deep dent around a headlight can break that lamp and cut its beam until repair. Light contact leaves it working. Enabled by default. Requires **Graphics and performance → Visual car damage**. Set both before the race. |

For lower GPU load, try disabling volumetric beams and car shadows first. Lens placement is estimated on models without separate lamp geometry.

### Inspecting damage

Turn on **F10 → Graphics and performance → Visual car damage** before starting a race. Impacts can dent the body, and each headlight can fail independently if the surrounding bodywork crumples. Pit repairs restore both the body and the lights. These effects do not change how the car handles.

![Dodge Viper with a damaged front corner and one headlight still working](docs/images/headlights-viper-damage.png)

Hold **V** in chase view to check the front of your car. During a single-player replay, press **O** or **Square** from the trackside view to switch to the camera ahead of the car.

## Gran Turismo 4

**In development — GT4 career mode.** This is our next major project. Version 1.3.1 still uses the GT2 career for Simulation Mode.

Race GT2 and GT4 cars together on **81 GT4 layouts** with up to **16 cars**.
You can keep GT2 handling and use GT4 engine sounds, or try the experimental GT4 physics and AI on tracks from either game.

![A 16-car race on the Champs-Élysées at night in George V Paris](docs/images/gt4-paris-grid.png)

### Export GT4 data

1. Extract the complete Windows package containing **EXPORT-GT4-DATA.bat**. Run it and choose Quest, PC / PCVR, or save the bundle for later.
2. Select your **GT4 USA v1.01** ISO and **GT2 USA Simulation v1.2** data. Include the Arcade disc for Arcade races. If you have an older bundle, choose **N** when asked to reuse it so the exporter reads the new data from your ISO.
3. Follow the [installation guide](docs/GT4-CARS.md) for your platform. The browser does not load GT4 packs.

The retail export adds **722 cars** to the Arcade garage and GT Mode’s GT4 Showroom.
You can also enable **388 model replacements** in **F10 → Content and media**. Switching them off keeps the added cars available.
**Spec II v1.10** adds **744 cars** and supports replacements, but only exports car data.

### Where to find GT4 circuits

1. Start the **GT2 Arcade disc** and enter a single-player race.
2. Choose your car and transmission. Stay on the original **Course Selection** screen shown below.
3. Look for **GT4 CIRCUITS** at the bottom. Press **Square** on a gamepad, **Delete** on the keyboard or **X** on the left Quest controller to open the GT4 track list.

![Arcade Course Selection with a red arrow pointing to the GT4 CIRCUITS shortcut below Fastest Lap](docs/images/gt4-circuits-shortcut.png)

If the shortcut is missing, check that you started the **Arcade** disc in single-player mode and installed the [GT4 track data](#export-gt4-data). A cars-only pack does not unlock the track list.

Use **L1 / R1** to switch categories, **Up / Down** to pick a course and **Left / Right** to choose a layout.
Press **R2** for grid size, **Select** for race mode and **Cross / Enter** to start.

![Circuit de Paris selected in Arcade, with the circuit map, surface and grid size](docs/images/gt4-course-selection.png)

### Replay camera

During a single-player replay, press **O** (letter O) or **Square** from the trackside view to see the car head-on. The camera travels ahead of the selected car so you can inspect the bonnet, headlights and front bumper. Press the same button again to cycle through the other onboard views.

Use **Up / Down** to follow another car in a race. Press **C** (default camera key) to return to the trackside view.

### Race settings

Open **F10 > Race settings** during an offline race. Physics, engine sound and music default to **GT2**.

| Mode | Physics & AI (experimental) | Engine sound |
| --- | --- | --- |
| GT2 | Original GT2 handling and opponents | Original GT2 audio |
| GT4 | Apply the GT4 adapter to every car | Use GT4 intake and exhaust recordings wherever available |
| Hybrid | Apply the adapter to imported cars and active replacements | Use GT4 recordings for imported cars and active replacements |

The game saves your sound preference independently. Each new event starts with GT2 physics.
Cars without matching recordings keep GT2 audio. Tyres and impacts stay unchanged.

**Music** switches between **GT2** and **GT4** independently of engine sound. GT4 plays the 65-song racing playlist in races and menus. Short event cues keep their original timing. If your bundle predates music support, run **EXPORT-GT4-DATA.bat** again and choose **N** to rebuild it. Until then, GT2 music plays.
On tracks without a usable racing line, opponents use GT2 AI. See [how physics and AI work](docs/GT4-GT2-PHYSICS.md#switching-physics).

## Up to 16 cars on the grid

Race against **15 opponents** in offline Arcade races and **Simulation (GT Mode)
road races and championships**. Open **F10 > Race settings** and choose **6, 8, 12
or 16 cars on grid** before entering the next race or championship. A championship
keeps its starting roster throughout the series.

In Arcade, choose **GT2 only**, **GT4 only** or **Mixed** opponents. GT Mode keeps
the event's opponent selection and rules. GT4 cars require the optional
[GT4 data export](#gran-turismo-4).

**GT2 physics is the default for all cars**, including imported GT4 cars. Online multiplayer still supports 2–6 players.
Rally ghost events, licences and solo tests retain their original formats.
Championship points and prizes keep the original top-six awards; places 7–16
receive no points or finishing prize.

![A 16-car Arcade race on Seattle](docs/images/arcade-16-cars-seattle.png)

## Cross-platform multiplayer

Race together across Windows desktop/PCVR, Steam Deck/Linux and standalone Quest.
Open **Arcade Mode > Multiplayer** to find a room or create your own; players do
not need to enter IP addresses or copy invitation files. Use matching game versions
and compatible disc datasets; see [multiplayer compatibility and controls](docs/MULTIPLAYER.md).

- Rooms support **2–6 real players**. At least two humans must join and mark Ready
  before the host can start. Optional bots fill empty places; choose Easy, Normal
  or Hard, or turn bots off.
- Give your room a name and an optional password for friends. Set your nickname,
  choose a track, supported day/night and reverse layouts, laps and car rules.
  The host can require the same car or an Arcade class; players choose their car
  in the garage. Rally tracks use rally cars.
- Everyone loads before the shared race start. Player names appear above cars
  and in results, and the emote wheel lets you react during a race.
- The first human finisher starts a visible **30-second countdown** for everyone
  still racing; the race ends earlier if all human players finish.
- The host can remove players in the room or during a race. After results,
  **Return to room** on each device to race again: the room stays open, readiness
  resets, and the host can choose another track while players choose cars again.

Browser builds do not support online multiplayer. For connection issues, include the game version and platform of each player in your report.

![Cross-platform race with player names and emotes](docs/images/multiplayer-1.0.0.png)

## HD textures

**Windows, PCVR and standalone Quest** (1.3.0 and later)

1. Start the game with your disc. Open **F10** or the VR menu and go to **Content and media > HD texture pack > Download HD packs**.
2. Choose **Arcade**, **Simulation** (also for A-Spec), or **both**. Keep the game open until installation finishes. Allow 4.6 GB of free space for one pack or 7.6 GB for both.
3. Go back, switch **HD texture pack** on and restart the game.

The installer checks each download against its SHA-256 digest before unpacking it. It uses your active game data folder, including custom installations. Existing non-empty pack folders are preserved. If a pack is incomplete, back it up and move it out of the texture folder before retrying.

**Manual installation** (all platforms and earlier releases)

Download the HD textures for your disc from release 1.0.0. If you play both modes, download both packs.

| Disc | Download |
|---|---|
| Arcade | [Arcade HD textures (1.32 GB)](https://github.com/dubrovskiy-yevhen-stakelogic/gt-2-pc/releases/download/v1.0.0/GT2-HD-textures-arcade-1.0.0.zip) |
| Simulation | [Simulation HD textures (1.32 GB)](https://github.com/dubrovskiy-yevhen-stakelogic/gt-2-pc/releases/download/v1.0.0/GT2-HD-textures-simulation-1.0.0.zip) |

**Windows game data**

If you just extracted the ZIP, run `INSTALL-PC.bat` first. Choose a data folder and import your GT2 disc.
Copy `textures` into that folder beside `PLAY.bat` and `gt2game.exe`. Disc folders such as
`arcade` and `simulation` may have a suffix for modified discs.

Already playing? Open `install-location.txt` beside `GT2.bat` to find your data folder.
You can also start GT2, press **Ctrl+Shift+Esc**, open **Details**, right-click
`gt2game.exe` and choose **Open file location**. Some installations use
`%LOCALAPPDATA%\GT2-VR\runtime`. If it's missing, don't create it manually.

Restart the game and open **F10 → Content and media → HD texture pack**. Switch the first row **ON**. Blue rows marked **>** open submenus. **HD menus and movies** controls a separate set of assets.

**Project A-Spec 1.2.1** uses the Simulation pack. Keep the files in `textures/simulation/` under the same game data folder that contains `simulation-aspec/`.
See the [texture pack guide](docs/TEXTURE-PACKS.md) for folder examples, Steam Deck and Quest instructions.

**The supplied HD pictures are AI-generated, not the work of an artist.** Expect
occasional mistakes, nonsensical details and strange-looking surfaces. The pack
is optional: replace individual PNGs with your own pictures, keeping their names,
dimensions and alpha channels, or delete any images you dislike. Missing
replacements use the original game textures. Restart after editing pack files;
no rebuilding or repacking is needed.

Seattle, the same race-start frame and camera with only the HD texture setting changed:

| Original textures | HD texture pack |
|---|---|
| ![Seattle with original textures](docs/images/seattle-original-1.0.0.png) | ![Seattle with HD textures](docs/images/seattle-hd-1.0.0.png) |

## 3D cockpit

Authored 3D interiors currently cover **12 Nissan Skyline GT-R/R32 catalogue
models and variants**. More cars are planned. Other cars keep the existing
fitted cockpit; an authored interior is not yet available for every car.
The new steering wheel and fabric gloves are included in the source kit and
embedded in the player. The supported interior family is included when preparing
GT4 models; see [cockpit installation and supported cars](docs/TEXTURE-PACKS.md#r32-cockpits).

The interior and steering wheel are adapted from **Marc Ed's
[1970 Nissan Skyline High Poly Interior](https://sketchfab.com/3d-models/1970-nissan-skyline-high-poly-interior-b00cbb09d26449d3ae89f0ec3f534bfe)**,
under **CC BY 4.0**. The adaptation includes fitting, mesh simplification,
material baking and extracting the moving wheel. See the bundled
[attribution and modification record](assets/cockpits/r32/nr32n/attribution.json).
The technical gloves are from **VRMADA's UltimateXR**, under the **MIT License**;
[source details](third_party/vrhands/SOURCE.md) and the
[license](third_party/vrhands/ULTIMATEXR_LICENSE.txt) are included.

![Authored Skyline cockpit with the new wheel and gloves](docs/images/cockpit-1.0.0.png)

**Restored GT4 cockpits** cover 66 models across 89 catalogue entries
(40 profile-based entries in a Spec II pack). These preserve their authored
dashboard, seats and controls. The **ORIGINAL INTERIOR** badge identifies them
in car selection. Other cars use cockpits
generated by an algorithm that fits the interior to the car body. **With more
than a thousand cars now available, generated cockpits may still look poor on
many models, with gaps, clipping or incorrectly fitted panels. Work to improve
the generation algorithm is ongoing.** The full catalogue has not been checked
manually; automated geometry and rendering tests do not replace checking every
car in motion and in VR.

<details>
<summary>All 66 cars with restored GT4 cockpits</summary>

- AC Cars 427 S/C '66
- Alfa Romeo Spider 1600 Duetto '66
- Alfa Romeo Spider 3.0i V6 24V '01
- Audi R8 Race Car '01
- Auto Union V16 Type C Streamline '37
- BMW V12 LMR Race Car '99
- BMW Z4 '03
- Caterham Seven Fire Blade '02
- Chaparral 2J Race Car '70
- Chevrolet Corvette Convertible (C1) '54
- Chevrolet SSR '03
- Chrysler Prowler '02
- Daihatsu Copen Active Top '02
- Fiat Barchetta Giovane Due '00
- Ford Model T Tourer '15
- Formula Gran Turismo '04
- Honda BEAT '91
- Honda BEAT Version F '92
- Honda BEAT Version Z '93
- Honda S2000 '01
- Honda S2000 '04
- Honda S2000 '99
- Honda S2000 Type V '00
- Honda S2000 Type V '01
- Honda S2000 Type V '03
- Honda S500 '63
- Honda S600 '64
- Honda S800 '66
- Jay Leno Tank Car '03
- Lexus SC430 '01
- Lotus Elan S1 '62
- MG TF160 '03
- MGF '97
- Mazda MX-5 Miata (NA) '89
- Mazda MX-5 Miata 1.8 RS (NB, J) '98
- Mazda MX-5 Miata 1600 NR-A (NB, J) '04
- Mazda MX-5 Miata 1800 RS (NB, J) '00
- Mazda MX-5 Miata 1800 RS (NB, J) '04
- Mazda MX-5 Miata J-Limited (NA, J) '91
- Mazda MX-5 Miata J-Limited II (NA, J) '93
- Mazda MX-5 Miata S-Special Type I (NA, J) '95
- Mazda MX-5 Miata SR-Limited (NA, J) '97
- Mazda MX-5 Miata V-Special Type II (NA, J) '93
- Mazda MX-5 Miata VR-Limited (NA, J) '95
- Mercedes-Benz Benz Patent Motor Wagen '86
- Mercedes-Benz Daimler Motor Carriage '86
- Mercedes-Benz SL 500 (R230) '02
- Mercedes-Benz SL 55 AMG (R230) '02
- Mercedes-Benz SL 600 (R230) '04
- Mercedes-Benz SL 65 AMG (R230) '04
- Mercedes-Benz SLK 230 Kompressor '98
- NIKE One 2022
- Nissan 350Z Roadster (Z33) '03
- Nissan Fairlady 2000 (SR311) '68
- Pescarolo Courage C60/Peugeot Race Car '03
- Peugeot 206cc '01
- PlayStation Pescarolo C60/Judd Race Car '04
- Shelby Cobra 427 '67
- Suzuki GSX-R/4 '01
- TVR Griffith 500 '94
- TVR Tamora '02
- Toyota 7 Race Car '70
- Toyota MR2 Spyder '99
- Toyota MR2 Spyder (6-speed sequential manual transmission) '02
- Toyota Motor Triathlon Race Car '04
- Toyota SERA '92

</details>

## Downloads

**[Play the browser version](https://ydubr-gt2.surge.sh/)** — select your own BIN disc image to start.

**Download the file for your platform from the [latest release](https://github.com/dubrovskiy-yevhen-stakelogic/gt-2-pc/releases).** Each packaged build contains the game, disc importer and media tools; no compiler, SDK or toolchain is needed. The tagged source archive on GitHub still contains the full source and platform scripts for builders.

| Platform | Easiest install | Where the game runs |
|---|---|---|
| Windows desktop | `GT2-<version>-windows-x64.msi` | Windows PC |
| Windows PCVR / OpenXR | same MSI, then `PLAY-PCVR-*.bat` in the data folder | PC with a connected headset |
| Quest standalone | `GT2-VR-<version>.apk` over USB/ADB or a headset installer | On the headset |
| macOS | `GT2-<version>-macos-<arch>.dmg` | Mac, flat screen |
| Steam Deck / desktop Linux | `GT2-<version>-linux-x86_64.flatpak` | Linux, flat screen |
| Linux x86_64 / arm64 binary | `GT2-<version>-linux-<arch>.zip` | Linux, flat screen |
| Browser | `GT2-Web-<version>.zip`, or serve `web/` from a source kit | Browser, flat screen |

The Windows, Linux and macOS ZIPs carry `recomplauncher.json`: RecompLauncher
asks for your disc's `.cue`, extracts it into the game's `recompdata` folder and
starts the game, and after an update it reuses that extract instead of asking
for the disc again. The Windows ZIP is also the portable alternative to the MSI.

`INSTALL-STEAMDECK.sh` adds the Steam Deck desktop shortcut. The Linux ZIP has no
installer: extract it and run `bin/gt2launcher`; it uses the SDL2, GTK 3 and
Vulkan libraries from your distribution, listed in the included `README.txt`.
Source kits build with `INSTALL.bat`,
`INSTALL-MACOS.command` or `INSTALL-STEAMDECK.sh` and are only needed for
development or unsupported architectures.

The Windows MSI and portable ZIP use precompiled tools; the macOS DMG, Linux ZIPs
and Linux Flatpak are precompiled packages. Source kits build with `INSTALL.bat`,
`INSTALL-MACOS.command` or `INSTALL-STEAMDECK.sh` and are only needed for
development or unsupported architectures. Native applications retain their
platform-specific VR, controller and graphics features; the browser runs in
flat-screen mode.

Supply your own supported disc images. Game data, BIOS and saves are not included.
A-Spec and GT2+ disc images load directly; see [modified disc images](docs/MOD-SUPPORT.md).
The screenshots illustrate gameplay. Release history is in
[CHANGELOG.md](CHANGELOG.md); the feature list below describes the current project.

## Version and bug reports

Open the custom **GT2 settings menu** (F10 on desktop, the settings/menu button
in VR) and read the version in its title, for example **v1.3.1**. Include that
version, your platform and the steps to reproduce when reporting a bug. Older
builds without a version label should be updated before comparing results.

The sections above describe the 1.3.1 source kit. Check the version of your
installed build; older releases do not include all of these features. See
[the changelog](CHANGELOG.md) for release history.

## Features

- A fitted cockpit for live single-player Driver view, with moving steering wheel and hands, speed/RPM needles, seat adjustments and a central rear-view mirror. See [replay controls](#replay-camera) for external views. See [cockpit controls](docs/COCKPIT.md).
- Native PC/Quest startup and a saved disc preference. Arcade and Simulation share graphics, HUD and control preferences while keeping separate memory cards. Desktop settings include HD media, intro visibility, all HUD switches, a profiler, gamepad bindings, keyboard bindings, DualSense pedals and both Arcade/Simulation cheats.
- **Expanded garage** in Options and Cheats raises the Simulation garage to **4,096 cars**. Switching it off never removes owned cars; it only restores the 100-car purchase limit. **Add all cars to garage** works in both Arcade and Simulation and skips cars already owned. Existing saves load without conversion. Expanded saves keep additional cars in a checked native extension in the same file, with a backup before the first expanded write; keep that backup for older builds or PS1 tools.
  Keyboard bindings keep Escape, Enter, Backspace, F5, F8, F10 and G reserved for existing menu/save/reset/ghost commands; rejected assignments leave the previous binding intact.
- Windows PCVR through OpenXR, with theatre menus/movies, stereo races, tracked head movement and Touch controls. See [PCVR setup](docs/PCVR.md).
- USB save transfer in both directions between PC and Quest, with card validation, backups and verified copying. Desktop and PCVR share PC saves. See [save transfer](docs/SAVE-TRANSFER.md).
- Arcade and Simulation discs, with a startup disc picker on PC and Quest, shared preferences and separate saves for each mode. Silent's combined disc installs once and appears as both modes in the picker; the browser's mode selection works with it too. Modified disc images install beside the original and keep their own memory card, so A-Spec, GT2+ and retail careers do not overwrite each other ([modified disc images](docs/MOD-SUPPORT.md)).
- Arcade races, rally/time trials, opponent AI, ghost/replay sessions; Simulation career, licences, dealerships, garage, tuning and events.
- Original fixed-step vehicle simulation, animated steering/suspension/wheels, car reflections, track scenery, particles and night lighting.
- Native audio: engine, tyres, road effects, music and movies. Race pause stops timers and the entire race audio mixer. VR/system suspension does not advance the race.
- Disc publisher/warning screens and Arcade intro, course previews and ending movies; button skipping. Optional playback of a locally prepared PlayStation startup; BIOS and captured startup media are **not bundled or required to play**.
- Saved graphics and control settings, graphics overlay, configurable draw distance including the entire course and distant scenery, MSAA and texture filtering.
- Original-resolution assets with higher-resolution rendering. PC supports fixed **720p, 1080p, 1440p and 4K**, or 50–200% of window size; configurable FPS cap/VSync and interpolated presentation. Physics stays at 30 Hz.
- Keyboard, XInput controllers and **native DualSense / DualSense Edge support on PC**, over USB or Bluetooth: buttons, sticks, trigger pedals, adjustable vibration and adaptive accelerator/brake resistance. Adaptive effects do not require Steam Input. Touch controllers have vibration, not adaptive triggers.
- Quest theatre-screen menus/movies and head-tracked stereo driving/replays. The HUD is projected per eye; the cockpit mirror sits on a physical surface inside the cabin.
- Three VR driving modes on PCVR and Quest: **Stick, Virtual wheel and Motion**. One/two-handed wheel grabbing with animated hands; all fingers stay closed while holding the wheel. Motion uses wrist rotation around the forearm, with grip-held steering and independent trigger pedals.
- VR Controls submenu: driving bindings, steering sensitivity/dead zone, hold/toggle wheel grip, selected steering stick/motion hand, wheel position/size and height-only adjustment of the original starting flythrough. VR steering and native replays retain 12-bit precision. Automatic brake-to-reverse is available.
- VR Graphics submenu: 50–200% eye resolution (100% by default), available headset refresh rates, MSAA, distance, textures, foveation and vibration. On Quest, change **Eye resolution** or **AppSW** in Graphics without restarting. Quest uses **AppSW GT2** (45 → 90 Hz by default) for GT2 tracks and **AppSW GT4** (36 → 72 Hz by default) for imported GT4 tracks. Each setting saves separately. Choose **Off**, **36 → 72 Hz** or **45 → 90 Hz** where supported. **Native refresh** sets the display rate when AppSW is off. The track selects the profile regardless of car model or physics. Existing installations with a single AppSW setting start with these two defaults. PC VR eye resolution still requires a restart. Static course caching defaults to on. Existing profiles keep their saved choice.
- Saved km/h / mph selection in the VR HUD menu, with km/h as the default on both discs. Speed, RPM and gear are on by default for new profiles. To turn them on in an existing profile, open **HUD → Speed / RPM / gear**. Saved HUD visibility controls for map, lap/times, records, gauges, turbo, tyres, mirror, countdown, warnings, messages and replay caption. The original accelerator / brake / steering input display (Replay Info level 2) can be enforced during a race for trail-braking and input practice; it is off by default.
- FPS profiler: application FPS, frame time, GPU time, 1% low, peak frame interval, texture-cache coverage and frustum-culling counts.
- Arcade cheats: unlock all course selections and the car roster as reversible overrides. Simulation VR cheats: gold licences, 99,999,999 credits, event unlocks and a car catalogue for adding cars to the garage. Enable **Expanded garage** to raise the purchase limit from 100 to 4,096 cars. Career cheat writes are checked and backed up before replacing a save.
- VR performance features: multiview stereo, both-eye frustum culling, decoded texture caching, staged uploads, direct MSAA rendering to compatible XR images, fixed peripheral foveation and CPU/GPU performance requests.
- Trees use position-based cylindrical billboards in VR: head rotation alone does not rotate them.
- Developer tools for car/track export, JSON modifications, captures and reference comparisons. Arbitrary new-track geometry compilation is not implemented.

- Native macOS support through SDL2 and Vulkan/MoltenVK, with disc import.
- Steam Deck / Linux support through SDL2 and Vulkan, with a graphical disc importer and Desktop Mode installer.
- Browser play through WebAssembly/WebGL2, local BIN selection, keyboard/gamepad input, audio, persistent saves and save backup import/export.
- Desktop render scale from 50% to 200% in 5% steps, plus fixed output resolutions.
- Automatic brake-to-reverse for keyboard and supported controller bindings: hold Down to stop and then reverse; Up brakes reverse motion before driving forward.

## Install and play

Download the file for your platform from the
[latest release](https://github.com/dubrovskiy-yevhen-stakelogic/gt-2-pc/releases).
The packaged builds need no compiler or dependency installation. No game images
are downloaded; choose your own when the installer prompts. Existing data and
saves are preserved by the normal update path.

- **Quiver Launcher:** find **Gran Turismo 2 PC, VR & Browser** in the [Quiver catalog](https://quiverlauncher.com/apps/gran-turismo-2-gran-turismo-2-pc-vr-browser) and press **Get**. Quiver downloads the release file for your platform and keeps the game updated.
- **Windows / PCVR:** run `GT2-<version>-windows-x64.msi`, choose the program folder, then open **GT2**. The first run asks where to keep discs, saves and HD media. `GT2-<version>-windows-x64.zip` is the portable alternative. To move an existing data folder, see [player installation](docs/PLAYER-INSTALL.md#moving-the-data-folder-later). Open settings with F10. See [PCVR setup](docs/PCVR.md).
- **macOS:** open `GT2-<version>-macos-<arch>.dmg` and drag **GT2** to Applications. See [macOS setup](docs/MACOS.md).
- **Linux / Steam Deck:** `flatpak install --user GT2-<version>-linux-x86_64.flatpak`, then open **GT2**. On a Steam Deck use Desktop Mode or add the shortcut to Steam; the same x86_64 bundle runs on other Flatpak-enabled desktops. Without Flatpak, extract `GT2-<version>-linux-<arch>.zip` and run `bin/gt2launcher`. See [Steam Deck setup](docs/STEAMDECK.md).
- **Quest:** install `GT2-VR-<version>.apk`, then use the installer scripts to prepare your disc data over ADB; see [Quest instructions](docs/QUEST.md). `INSTALL-LINUX.sh` is the separate Linux-to-Quest installer, not the Steam Deck desktop game installer.
- **Browser:** download the web ZIP, or run `python web/serve-web.py --directory web --port 8080` from a source kit, then open `http://127.0.0.1:8080/`. For deployment, upload the contents of `web/` to a static HTTPS host. Keep `index.html`, `launcher.js`, `gt2.js` and `gt2.wasm` together; serve Wasm as `application/wasm`. Opening the HTML through `file://` does not work. See [browser build and hosting](docs/WEB.md).

Supported disc revisions and image requirements are listed in
[European disc support](docs/EUROPEAN-DISCS.md) and [player installation](docs/PLAYER-INSTALL.md).
Use complete 2352-byte-sector BIN/CUE images. The browser accepts a single full
BIN directly; native importers also support the formats documented for their
platform. A 2048-byte ISO omits XA audio/video sectors.

## Controls and saves

### Tuning shortcuts

In **Change Parts**, press **L1** to open **Part Settings**. Press **R1** to return.

| PS1 button | Touch controllers | Keyboard |
| --- | --- | --- |
| L1 | Hold the left Grip, then press Y | Q or Page Up |
| R1 | Y with the left Grip released | W or Page Down |
| Select | Click the left stick | Tab |
| Start | Left Menu | S |

Page Up and Page Down are extra shortcuts on the tuning screens. Select only has an effect in menus that use it.

### Touch controllers

![Touch controllers with race controls and the left Grip and Y highlighted for tuning](docs/images/controls-touch.svg)

Use the left stick to navigate game menus, **A** to confirm and **B** to go back.
In a race, **Y** changes the camera and clicking the left stick looks back.
The right trigger accelerates and the left trigger brakes. Use **A** to shift up and **X** to shift down.

PCVR and Quest offer stick, virtual-wheel and motion steering. Open VR settings
with both grips plus Menu. On Quest you can also click both sticks together.
See [Quest controls](docs/QUEST.md), [cockpit adjustments](docs/COCKPIT.md) and [wheel setup](docs/WHEELS.md).

### Keyboard

![Keyboard with Tab, Q, W, Page Up and Page Down highlighted and a legend for menus and driving](docs/images/controls-keyboard.svg)

In menus, use the arrow keys to move, **Enter** (Cross) to confirm and **Backspace** (Triangle) to go back.
**Space** sends Circle and **Delete** sends Square. **F10** opens PC settings. In the browser use **Shift+Q**.

In a race, steer with **Left/Right**, accelerate with **Up** and brake with **Down**.
Use **Space** for the handbrake, **R** for reverse, **Q/A** to shift up/down,
**C** to change camera, **V** to look back and **Esc** to pause.
With automatic transmission, holding the brake after stopping engages reverse unless disabled in Controls.
Desktop graphics settings offer 5% scale steps.

Windows supports native DualSense controls and adaptive pedal resistance.
Physical wheels use the native Windows input backend; browser force feedback is
not available. Browser gamepads rumble where the browser exposes the Gamepad
vibration actuator (Chrome and Edge, plus Safari on macOS); Firefox exposes none.

Native desktop/PCVR saves share the installed save directory. Use the supplied
transfer scripts for [PC/Quest save exchange](docs/SAVE-TRANSFER.md). Browser saves
use IndexedDB for the current site origin; Export saves creates a backup and
Import saves restores it before starting. Export before clearing browser data or
moving to a different address. Disc contents stay local and are never uploaded.

## Graphics and optional media

Cockpit seating and mirrors, draw distance, texture filtering, MSAA, HUD visibility
and the frame profiler are configurable. VR additionally offers eye resolution,
headset refresh selection and supported foveation. Higher settings increase GPU
load; use the profiler to choose settings appropriate for the device.

The installer uses original disc media and preserves existing HD files.
An optional locally supplied BIOS can
prepare the PlayStation startup sequence; a BIOS is not required for normal play.
No firmware, extracted models or generated HD asset packs are distributed.

## Requirements and limits

The desktop game needs a Vulkan 1.1 or newer driver. Vulkan 1.3 GPUs use dynamic
rendering; Vulkan 1.1/1.2 GPUs use an equivalent render-pass path. Run
`gt2game --diagnose` to print the loader, the GPUs, their limits and the path
this machine gets. `GT2_VK_RENDERPASS=1` forces the render-pass path.

Browser play requires WebGL2, an 8192-pixel texture limit and at least 512 array
texture layers. The complete BIN is held in memory. One disc is available per
page session; reload after graphics-context loss. Browser VR and physical-wheel
force feedback are not supported. See [browser setup](docs/WEB.md) and
[platform compatibility](docs/VALIDATION.md).

## Build from source

The release contains the same C++ source used by all targets. Platform adapters
handle windows, graphics APIs, devices and file storage.

```powershell
cmd /c build.cmd build_local
ctest --test-dir build_local --output-on-failure
./scripts/build-web.ps1 -Emsdk C:/path/to/emsdk
```

macOS uses `BUILD-MACOS.command`; Linux uses `BUILD-STEAMDECK.sh` or
`scripts/build-linux.sh`. Android instructions are in [QUEST.md](docs/QUEST.md).
Browser build instructions and the pinned toolchain are documented in [WEB.md](docs/WEB.md).
Run `scripts/audit-source.ps1 -FileSystem` before packaging a source snapshot.
Retail data, private research notes, credentials and build directories are excluded.

## License and credits

Project code is available under the [MIT License](LICENSE). Retain its copyright
and permission notice when redistributing. Credit: **Gran Turismo 2 PC & VR contributors**.
The license does not grant rights to game data, firmware, trademarks or extracted assets.

- **Khronos Group:** OpenXR headers/loaders, Apache-2.0; bundled JsonCpp retains its own license.
- **VRMADA / UltimateXR:** driving glove meshes, finger poses and fabric texture, MIT.
- **Sean Barrett and stb contributors:** image decoding/encoding, MIT.
- **Hyllian:** xBR contour processing, MIT.
- **Emscripten and SDL contributors:** browser toolchain and platform support; notices are included.
- **RetroArch team:** libretro API header for optional offline boot capture, MIT.

Optional offline media tools include Real-ESRGAN (BSD-3-Clause) and Beetle PSX
libretro (GPL-2.0); these are separate tools and are not linked into the game.
See [THIRD_PARTY.md](THIRD_PARTY.md) for full provenance and license locations.
