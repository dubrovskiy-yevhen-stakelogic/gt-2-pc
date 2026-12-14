# European disc support

The native loaders recognize the supported European Arcade (SCES_023.80) and Simulation (SCES_123.80) revisions by executable identity. The runtime keeps its existing fixed 30 Hz simulation and English UI. This is data compatibility for the native port, not a claim that every PAL timing or language option is reproduced.

The main profiles map reference US Simulation addresses onto the European resident executable and overlays. Arcade UI code uses US Arcade addresses, so it has its own mapping. UI copies relocate overlay-local pointers and RAM text/state pointers; resident EXE words are not indiscriminately treated as pointers because packed palette values can resemble addresses. Gameplay loaders retain the original images and profile identity.

European Arcade's race overlay differs from European Simulation in only four words near the entry/exit routing (0x80011F88, 0x80012030, 0x80012034, 0x80012260). Both retain the Simulation-style wheel-effects tail and pad-slot logic. Their race text file is identical to the US Simulation text file; using the shorter US Arcade language stride breaks HUD strings.

Additional regional differences handled by the loaders:

- Publisher and warning images use `logo-scee.tim` and `notice_eu.tim`.
- Embedded text members are located by their gzip member names.
- European Arcade English menu/global text has different string offsets and block sizes. The offset-only maps in `arcade_eu_text.inc` and the UI profile contain no text payload. Course dimensions use the European metric format.
- GT menu resources use `gtmenu/eng` when `gtmenu/usa` is absent.
- GT-mode car data uses the English set (`.carinfoe`, `carparam/eng_gtmode_data.dat`, `eng_gtmode_race.dat`,
  `eng_unistrdb.dat`, `.usedcar`) when the volume ships `gtmenu/eng`; the US set otherwise. Car names, region
  masks and spec tables differ between the two (e.g. the European `Daihatsu Cuore` / `Sirion` are `Mira` /
  `Storia` in the US tables, and the European `Nissan Primera '98` is not in `usa_gtmode_data.dat`).
- Arcade and licence data use `carparam/eng_arcade_data.dat` / `eng_license_data.dat` on the same discs. A new
  career stores language 2 (English), so the used-car and event region masks use the European bits; a US build
  keeps language 1 (USA). Careers created before this change keep the saved byte.
- GT Mode rally races and replays use the European disc's own 30 Hz opponent recordings
  (`dirt/a<letter>_<course>`) with the corresponding US opponent setup from the same volume.
  The player keeps the European car setup. The original PAL `dirt/e` recordings run at 25 Hz.
  To check every opponent, run `python tests/check_rally_opponents.py <gt2game> <disc> <test-save>`
  with a retail Simulation disc and a matching career save with a slow car selected.
- The European music table has 21 entries. Its final marker extends two padding sectors beyond the ISO file length; playback is bounded by the actual file size.
- Movie/preview VLC tables have explicit mapped bases, checked for equality and through actual frame decoding. Invalid zero-length VLC entries are rejected instead of looping indefinitely.
- Attract playback loads the European demo resource by name.

Regenerate address tables after editing the YAML facts:

```powershell
.\build\gt2tool.exe gen-profile --build ArcadeUs11=db/arcade_us11_symbols.yaml --build SimEu=db/sim_eu_symbols.yaml --build ArcadeEu=db/arcade_eu_symbols.yaml --out src/gt2formats/exe_profiles.inc
.\build\gt2tool.exe gen-profile --build ArcadeEuUi=db/arcade_eu_ui_symbols.yaml --out src/gt2formats/arcade_eu_ui.inc
```

The menu/global string offset maps match the English blocks of the exact supported revisions. Each range stores reference offset, European offset and byte count; it copies the local disc data at runtime. Changing to another revision requires reviewing these offsets and the address profiles, then rerunning disc-specific `gt2checks`, course/physics checks and UI/movie tests.