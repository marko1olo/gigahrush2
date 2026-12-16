---
name: local-dev
---

# local-dev — gigahrush2 sandbox onboarding record

Captured 2026-12-16 from the onboarding run that produced the sandbox
snapshot `9osu3oji956r3sn1o8iw:default` (2026-12-16T00:39:43.650Z, repo at
main, snapshot base commit `026d8c282aab1b89bc88c1abcdef83ae15053796`).

## Environment (Debian 13, GCC 14.2, CMake 3.31.6, 8 cores / 7 GB)

```bash
sudo apt-get install -y libvulkan-dev glslc libsdl3-dev mesa-vulkan-drivers xvfb
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j 8        # ~5 min; FetchContent pulls EnTT, imgui, KTX (needs network)
```

No GPU in the sandbox: rendering goes through lavapipe (software Vulkan ICD
installed by `mesa-vulkan-drivers`) under Xvfb.

## Headless verification (primary flow)

```bash
VK_ICD_FILENAMES=/usr/share/vulkan/icd.d/lvp_icd.json \
  xvfb-run -a -s "-screen 0 1280x720x24" \
  build/gigahrush2 --shot /tmp/shot.png --frames 3 --floor 0
```

- Exit 0 + a 1280x720 PNG means: Vulkan device created, floor generated,
  sim ticked, frames rendered and read back.
- Default `--frames` is 600; at ~1 fps on lavapipe a default run exceeds the
  5-minute command cap — always pass `--frames 3` here. Full app start (floor
  gen ~600 ms, awaken ~380 ms) plus 3 frames fits well under a minute.
- Audio is disabled in shot mode by design (`--sound` re-enables).

## Tests

```bash
ctest --test-dir build --output-on-failure --no-tests=error -E "medium_test|verlet_test"
```

- Runtime on 8 cores: world_test 18s, wired 282s, game_test ~282s, rest <90s.
- Expect `game_test` red on Linux: 7/84066 failures (samosbor, saveload,
  barter suites) with the pin expecting "84024 checks, 0 failures".
- Expect `source_rules`/`tables_fresh` red from dialogue-table drift
  (dialogue_nodes.csv 1053 vs 1041; dialogue_answers.csv 226 vs 223).
- These are pre-existing at the snapshot commit; CI treats ctest as
  continue-on-error. Do not "fix" counts by hand — regenerate via `tools/`.

## Gotchas

- `find_package(Vulkan)` and `glslc` are hard CMake requirements — without
  `libvulkan-dev` + `glslc` configure fails, not build.
- On Linux GCC, `uint64_t` is `unsigned long`, so mixing `4ull` literals with
  `uint64_t` breaks `std::min` deduction (fixed compile-only in
  `src/game/samosbor.cpp` during onboarding; may recur elsewhere).
- `*.png` is gitignored on purpose (screenshot tool output) — do not `git add -A`
  screenshots into the tree.
- Never commit `shaders/*.spv`, `/build/`, `*.sav`, or `appDataDir/`.
- `xvfb-run -a` picks a free display; safe to run repeatedly.
