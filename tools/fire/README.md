# Fire work tooling

Scripts used while developing the `fire-improvements` changes. Paths are for the
author's machine (WSL, `~/dev/openxcom`); adjust the variables at the top.

| Script | What it does |
| --- | --- |
| `build-oxce-win64.sh` | Cross-compiles a static 64-bit Windows `openxcom.exe` with MXE and stages it with `common/` and `standard/`. |
| `deploy-oxce-dev.sh` | Copies that build and every mod from the mods repo into the Windows test install. |
| `run-firetests.sh` | Builds the native Linux binary and runs `-fireTest` and `-fireShow` headless for Fire_Overhaul and stock settings; prints pass/fail and screenshot paths. |
| `run-firetests.sh spread [TERRAIN...]` | Spread study (`-fireSpread <terrain>`): 12 incendiary throws per vegetation group (dense / patchy / open) on each terrain (default CULTA FOREST JUNGLE), map restored between throws. Reports how long the blast stays lit, peak fire size, tiles burnt by round 5/10/20 and reach. `SPREAD_MODES=overhaul` limits it to one mode. |
| `run-firetests.sh support [CASE...]` | Building support scan (`-fireSupport <terrain>`, groundwork for building collapse): on intact maps, counts the tiles above ground that a simple support rule would leave hanging, for span limits 0 to 15. CASE is `TERRAIN`, `TERRAIN:UFO` or `TERRAIN:none:MISSION` (default: all outdoor terrains, a terror mission and five UFO types); `SUPPORT_SEEDS` maps per case (default 5). `SUPPORT_DUMP=1` on a single run prints the parts around the first hanging tile. |
| (standard run) `-fireCollapse 1 -fireSeed 2` | Building collapse (Building_Collapse mod in overhaul mode): nothing falls on the intact map; knocking out the ground-floor walls under a building brings its upper floor down, drops and hurts the Sectoid upstairs, hurts the one below and raises dust (stock: the floor hovers); plus an informational HE blast in a second building. |
| `-fireLook <TERRAIN> [-fireShade 0-15] [-fireUfo none -fireMission <type>]` | Screenshots of a generated map (fog of war lifted) at five spots, by day or night: for checking imported terrain such as the TFTD terror maps. `-fireUfo none -fireMission <type>` also works with `-fireSupport` and `-fireSpread`. |
| `-fireBreach 1 [-fireUfo <type>]` | UFO_Interior_Breach on a landed UFO (default abductor): a high explosive pack on an interior wall (armour 80+) and on a hull wall, and the chance a heavy laser or heavy plasma shot breaks an armour 80 wall. With the mod the interior wall goes, the hull stays, the heavy laser breaks walls like stock heavy plasma and heavy plasma at least twice as often without reaching the hull; stock, both walls stand. |
| `-fireMakeSave <file>` | Not a test: writes a new-game save (base "Terror Test" in Britain, Skyranger and 8 soldiers, game not yet started) with a port, island, cargo ship, cruise liner and city terror site all within range, then quits. Sites whose deployment the active mods lack are left out. Copy `<user>/xcom1/<file>` to your game's `user/xcom1`. |

MXE notes: build `sdl sdl_image sdl_gfx sdl_mixer zlib` for `x86_64-w64-mingw32.static`;
`src/sdl_image-test-CMakeLists.txt` needs `cmake_minimum_required(VERSION 3.5)` with CMake 4,
and OXCE must be configured with `-DDEPS_DIR=/nonexistent` so CMake uses pkg-config.
