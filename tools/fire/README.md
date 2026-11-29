# Fire work tooling

Scripts used while developing the `fire-improvements` changes. Paths are for the
author's machine (WSL, `~/dev/openxcom`); adjust the variables at the top.

| Script | What it does |
| --- | --- |
| `build-oxce-win64.sh` | Cross-compiles a static 64-bit Windows `openxcom.exe` with MXE and stages it with `common/` and `standard/`. |
| `deploy-oxce-dev.sh` | Copies that build and every mod from the mods repo into the Windows test install. |
| `run-firetests.sh` | Builds the native Linux binary and runs `-fireTest` and `-fireShow` headless for Fire_Overhaul and stock settings; prints pass/fail and screenshot paths. |

MXE notes: build `sdl sdl_image sdl_gfx sdl_mixer zlib` for `x86_64-w64-mingw32.static`;
`src/sdl_image-test-CMakeLists.txt` needs `cmake_minimum_required(VERSION 3.5)` with CMake 4,
and OXCE must be configured with `-DDEPS_DIR=/nonexistent` so CMake uses pkg-config.
