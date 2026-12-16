# Codebase Map — gigahrush2 (depth 2)

| Path | What it is |
|---|---|
| `src/core/` | Dependency-free foundation: `math.h`, `po2.h` (power-of-two containers), `rng.h`, `tick.h`, `wrap.h` (torus wrap), `calendar.h`, `row_law.h`, `table_guard.h` |
| `src/ecs/` | EnTT registry wrapper and ECS components (`components.h`) |
| `src/world/` | Macro-world layers: floor awakening, destructibility, clearance, fields |
| `src/sim/` | Physics (`physics`, `rigid`), anchors/camera/controller, `diffusion` (fluids), presence |
| `src/game/` | Gameplay systems: RPG/attributes, inventory/craft/equip, needs, samosbor waves, floor modules in `src/game/floors/`, programs in `src/game/programs/`, generated content tables (`*_table.{h,cpp}`) |
| `src/render/` | Vulkan backend (`vk_device`, `vk_renderer`, `vk_swapchain`), passes (cull, raymarch, verlet, medium, light grid), CRT-style UI, `screenshot.{h,cpp}` (`--shot` capture) |
| `src/app/` | SDL3 shell: `main.cpp` (monolith, locked), CLI parsing (`app_cli`), console, save slots, UI screens (HUD, inventory, craft, journal, settings) |
| `src/input/` | Input pult (keys/mouse/gamepad → Steer requests) |
| `src/audio/` | SoundField: world cues, speed-of-sound delay, dB attenuation (line under construction, ЗВ1) |
| `data/` | Single source of content truth: ~45 CSV tables (`items`, `mobs`, `materials`, `transitions`, `dialogue_*`, `sounds`, …), `textures/` (KTX2), `sounds/` (WAV/OGG) |
| `tools/` | Python table generators (`gen_*_table.py`), cmake rule gates (`check_source_rules.cmake`, `check_wired.cmake`, …), `code_map.py` (live include-graph map), `core_boundary.txt` / `core_lock.txt` / `module_words.txt` |
| `tests/` | ctest suites: `world_test.cpp`, `game_test.cpp` (+ ~60 `suite_*.inl`), benches (`sim_bench`, `medium_test`, …) |
| `shaders/` | GLSL sources (`.vert/.frag/.comp/.glsl`); compiled SPIR-V goes to `build/shaders/`, never committed |
| `assets/` | Fonts, `.glb` prop/weapon/humanoid models, lore boards, app icons |
| `Docs/` | Master plans, visual QA protocol, asset pipeline skill (notes, not canon) |
| `markoaudit/` | Live plan trackers: `plans/core-closure.md` (core queue), `plans/ladder.md`, `problems.md` registry |
| `cmake/` | Packaging rules (`GigaPackaging.cmake`) |
| `.github/workflows/` | CI: `mac-build.yml`, `win-build.yml`, `source-rules.yml`, `stale.yml` |
