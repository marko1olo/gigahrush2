# gigahrush2 — Agent Guidance

Universal 3D voxel core engine ("3D-Noita" simulator, GigaHrush 2). Monolithic
C++23 engine: 128³ toroidal macro world, 1024³ sub-voxel atoms, Vulkan renderer,
SDL3 shell, EnTT ECS, data-driven content in `data/*.csv`.

## Stack

- **Language:** C++23 (no first-party C; C enabled only for libktx).
- **Build:** CMake ≥ 3.21 (Makefiles by default; no preset).
- **Render:** Vulkan via `find_package(Vulkan REQUIRED)`; shaders compiled by
  `glslc` (hard CMake dependency). Software rendering works via lavapipe.
- **Window/input:** SDL3 (system package if present, else pinned FetchContent).
- **Pinned via FetchContent:** EnTT v3.14.0, Dear ImGui v1.91.5, KTX-Software v4.4.0.
- **Tooling:** Python 3 for `tools/gen_*_table.py` content generators; ctest for tests.
- **Platforms:** macOS (MoltenVK) and Windows (MSVC) are the shipping targets;
  Linux is NOT a CI target but compiles with GCC 14 (see Sandbox setup).

## Commands (Linux sandbox)

```bash
# One-time apt deps (Debian 13): sudo apt-get install -y libvulkan-dev glslc libsdl3-dev mesa-vulkan-drivers xvfb
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release   # configure (FetchContent downloads EnTT/imgui/ktx)
cmake --build build -j 8                          # build (~5 min on 8 cores)
ctest --test-dir build --output-on-failure --no-tests=error -E "medium_test|verlet_test"
```

## Run & verify (headless)

The app is a windowed game; the built-in screenshot tool doubles as the
headless verification path (same pattern as the repo's own visual QA):

```bash
VK_ICD_FILENAMES=/usr/share/vulkan/icd.d/lvp_icd.json \
  xvfb-run -a -s "-screen 0 1280x720x24" \
  build/gigahrush2 --shot /tmp/shot.png --frames 3 --floor 0
```

Writes a real 1280x720 PNG once the floor has generated and frames rendered.
Default `--frames` is 600 — pass `--frames 3` on software Vulkan (~1 fps).
Other useful flags: `--floor N`, `--ride N`, `--lift N`, `--sound` (off by default in shot mode).

## ctest suites

`world_test`, `game_test` (CPU suites), plus rule gates `source_rules`,
`wired`, `tables_fresh`, `csv_columns`, `row_law`, `ladder`, `core_lock`.
`medium_test`/`verlet_test` are excluded (same as CI mac-build).
CI (`mac-build.yml`) runs ctest with `continue-on-error: true` — a red ctest
does not block artifact packaging; red suites on main are a known accepted state.

## Known pre-existing failures at snapshot (not caused by onboarding)

- `game_test`: 84066 checks, 7 failures (suite_samosbor, suite_saveload,
  suite_barter, suite_samosbor2) — Linux/GCC-only run; pin in `CMakeLists.txt`
  expects "84024 checks, 0 failures".
- `source_rules` + `tables_fresh`: dialogue-table drift —
  `data/dialogue_nodes.csv` has 1053 rows vs 1041 declared in
  `src/game/dialogue_table.h`; `data/dialogue_answers.csv` 226 vs 223.
  Fix per repo rules: re-run the generator in `tools/`, never hand-edit.

## Sandbox setup notes

- Vulkan headers + `glslc` + SDL3 come from apt; there is no GPU — install
  `mesa-vulkan-drivers` (lavapipe software ICD) and run under `xvfb-run`.
- One compile-only fix was required for Linux GCC in `src/game/samosbor.cpp`
  (`s0 + 4ull` → `s0 + std::uint64_t{4}`; on Linux `uint64_t` is `unsigned
  long`, so the literal `4ull` broke template deduction). No semantic change.

## Hard repo rules (AGENTS.md — read before editing)

- `AGENTS.md` → `CANON.md` → live code map (`python3 tools/code_map.py`) is the
  authority order. The architecture is an acyclic "Ladder" of layers (CANON S33):
  a layer may only know itself and below; ctest `ladder` and `core_lock` enforce
  file-class walls (`tools/core_boundary.txt`, `tools/core_lock.txt`).
- All content is data-driven: add content as rows in `data/*.csv` or as floor
  modules in `src/game/floors/` written only in core words
  (`tools/module_words.txt`). References between tables are by row name.
- Generated `src/game/*_table.{h,cpp}` must never be hand-edited — re-run the
  `tools/gen_*_table.py` generator.
- Green ctest of the same tree is required in the same commit for code changes.

## Local Verification Summary

- Build: PASS (`cmake --build build -j 8`, zero first-party errors after the
  one-line compile fix above; full log in evidence `build.log`).
- Tests: 6/9 ctest suites PASS (`world_test`, `wired`, `csv_columns`,
  `row_law`, `ladder`, `core_lock`); 3 red suites pre-existing at HEAD — see
  "Known pre-existing failures" above (log: `ctest.log`).
- Primary flow: PASS — `gigahrush2 --shot` generated floor 0, simulated ~10
  ticks of NPC life (needs/AI/effects logs) and captured a valid
  1280x720 PNG on lavapipe/Xvfb (`shot-floor0.png`, `shot-run.log`).
- Snapshot: `9osu3oji956r3sn1o8iw:default` @ 2026-12-16T00:39:43.650Z
  (dev_stack_healthy: true).

## Codebase map

See [codebase-map.md](codebase-map.md). Depth-2 folder overview; the live
include-graph map is `python3 tools/code_map.py` (never stored, never stale).
