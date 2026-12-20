# GD-Engine

A game engine I'm building from scratch in modern C++, and **CourseMaker** — a
visual shooting-course authoring tool built on top of it.

The idea: a custom engine plus a no-code editor where you create, configure,
save, share and play your own first-person shooting courses.

## Verified runs and auto-par: what this engine does that general engines don't

Two features that come from owning every layer of the simulation:

**1. A score you can prove.** Every course run is recorded as the inputs it
consumed, one tiny frame per 120 Hz tick (about 2 bytes per tick). A separate
process can re-simulate the run headless and either reproduce every claimed
number exactly, or reject it and name the first half-second where it
diverged. Edited files, inflated scores and nudged inputs are all rejected.
Inputs that are valid but inhuman (70 ms reactions) are flagged for review.
Unity's Recorder captures video and animation, and Unreal's replay system
records replicated network state. Neither ships a verifier that accepts or
rejects a result by re-deriving it from inputs.
→ [Verified runs](docs/VERIFIED_RUNS.md)

**2. Difficulty before anyone plays.** CourseMaker's **Analyze drill** runs a
simulated human shooter through the drill 2000 times. The shooter has a
reaction time, Fitts'-law flicks, Gaussian aim error that grows with weapon
spread and target motion, visual search, magazines and reloads. You get a
1–10 difficulty, the time distribution, a recommended par time, the costliest
targets, and warnings when a drill can't be finished.
→ [Creator guide](docs/CREATOR_GUIDE.md#check-difficulty-before-anyone-plays-auto-par)

![Auto-par panel](docs/evidence/auto-par-panel.png)

### In 60 seconds

```bash
cmake -S . -B build && cmake --build build --config Release
cd build
Release/GameDevelopmentProject --bot-record run.gdrun                  # a bot plays the course; run recorded
Release/GameDevelopmentProject --verify run.gdrun                      # RUN VERIFIED, plus a REVIEW flag: it's a bot
Release/GameDevelopmentProject --verify run.gdrun --tamper input       # RUN REJECTED: diverged at checkpoint tick 2520
Release/GameDevelopmentProject --verify run.gdrun --tamper claims      # RUN REJECTED: score: claimed 25066, simulated 24566
Release/CourseMaker                                                    # Course panel → Analyze drill
```

### Measured

| | |
|---|---|
| Example course, bot run | 4,987 ticks (41.6 s) → **13.8 KB** run file (2.07 bytes per tick of input) |
| Headless verification, Release | **2.74 s** per run, including about 1.8 s of start-up; re-simulation runs at about **44× real time** |
| Tampered input (6 px aim nudge for 0.25 s) | rejected **27 ticks** after the edit |
| Auto-par, 2000 simulated runs of one drill | **4.5–17.6 ms** (Release) |
| Debug ↔ Release | runs verify across build configurations; the bot's recordings are byte-identical |
| Auto-par on the bundled drills (Regular shooter) | median 1.95 s / 9.2 s / 11.3 s, against authored pars of 25 / 45 / 75 s |

### Architecture

```mermaid
flowchart TB
    subgraph Apps
        CM["CourseMaker<br/>(ImGui editor)"]
        GP["GameDevelopmentProject<br/>play · --verify · --replay · --bot-record"]
    end
    subgraph Analysis["source/analysis"]
        DA["DrillAnalyzer<br/>Monte-Carlo human model"]
        AT["AimTracker<br/>aim report"]
        PL["Plausibility<br/>review flags"]
    end
    subgraph Replay["source/replay"]
        RF["RunFile<br/>.gdrun format, hashing"]
        RR["RunRuntime<br/>course fingerprint, state hash, input bot"]
    end
    subgraph Runtime["source: course runtime"]
        CD["CourseDirector · DrillRunner · Objectives"]
        WP["Weapons · Targets · Player"]
        PR["CourseProject<br/>(shared document model)"]
    end
    subgraph Engine["engine/source"]
        LOOP["Fixed-step loop (120 Hz)"]
        IN["InputManager<br/>ActionFrame capture / inject"]
        PH["PhysicsManager<br/>(Bullet, fresh world per run)"]
        RQ["RenderQueue · OpenGL 3.3"]
        JS["JobSystem · SpatialIndex · Navigation · Netcode"]
    end
    CM --> DA
    CM --> PR
    GP --> RR
    GP --> AT
    GP --> PL
    RR --> RF
    RR --> CD
    AT --> CD
    DA --> PR
    CD --> WP
    WP --> PH
    LOOP --> IN
    LOOP --> PH
    LOOP --> RQ
    CD --> LOOP
```

### Decisions and tradeoffs

- **Inputs, not snapshots.** An input log is tiny and re-derives everything,
  so it can *prove* a result. The price is total determinism. Every clock,
  random number, physics step and input edge had to be pinned down (the list
  is in [Verified runs](docs/VERIFIED_RUNS.md#how-it-works)). State snapshots
  would tolerate nondeterminism, but they are large and prove nothing.
- **A fresh physics world per run.** Bullet's broadphase pair order depends
  on the world's history, so a reused world can't reproduce a run. Rebuilding
  costs a few milliseconds at run start.
- **Actions, not keys.** Frames record `Fire` and `MoveForward`, not `Mouse1`
  and `W`, so a run replays the same with different bindings. Adding an
  action changes the table, and older runs are then refused explicitly
  rather than misread.
- **Fixed 120 Hz, no render interpolation yet.** That gives deterministic
  physics and consistent feel. On monitors faster than 120 Hz some rendered
  frames repeat a tick. Interpolation is a rendering-only change for later.
- **Checksum, not signature.** FNV-1a catches corruption. Trust comes from
  re-simulating on the verifier's side, so the client holds no secret to steal.
- **Same-build guarantee.** Floating point is bit-exact per binary and
  machine. Cross-compiler verification would need a portable math layer;
  that's documented as a limit, not hidden.
- **An analytic human model for auto-par, not a learned agent.** Fitts' law,
  a Rayleigh hit model and Monte Carlo are explainable, tunable per skill
  level and fast. The model doesn't see walls, so it assumes clear sight
  lines and straight walks, and says so in its notes.
- **Conservative plausibility flags.** They catch blatant automation (bot
  reaction times) with few false positives. They are review signals, not bans.

---

## Project C: performance, concurrency and netcode

The v2 preview adds a work-stealing job system, background image previews,
BVH-accelerated editor selection, editable A* navigation targets, and a real UDP
loopback lab with prediction, interpolation, acknowledgements and packet-loss
simulation. Optional Tracy instrumentation and Google Benchmark targets make
the implementation measurable. Windows/Linux CI and sanitizer workflows are
included; recorded results distinguish local Windows, Linux CI and hardware checks.

See [Project C implementation, experiments and limitations](docs/PROJECT_C.md).
Download the [Windows and Linux preview builds](https://github.com/DivyanshuKumarSharma/GD-Engine-Proper/releases/tag/v2.0.0-project-c-preview.1).
The release's [CI run](https://github.com/DivyanshuKumarSharma/GD-Engine-Proper/actions/runs/45915230921)
passed both desktop builds, ASan, TSan (including ten stress repetitions), and
Google Benchmark. A [four-minute demonstration guide](docs/DEMO_WALKTHROUGH.md)
connects the implementation to the recorded evidence.
The Windows Release build passes six CTest suites, including the real editor
workflow. The systems suite alone performs 15,314 checks. Recorded experiments
use an Intel x64 machine with 16 logical processors and MSVC 19.44; these are
workload-specific results, not universal FPS claims.

![BVH query and rebuild measurements](docs/evidence/algorithm-comparison.png)
![Mean and p99 frame timings](docs/evidence/frame-comparison.png)

Raw CSVs, Google Benchmark JSON, and Tracy captures live in
[`docs/evidence/`](docs/evidence/). Worker physics remains opt-in because
scheduling a small simulation does not guarantee faster frames.

---

## Two applications

| | |
|---|---|
| **CourseMaker** | The editor. A dockable desktop tool — 3D viewport, scene hierarchy, inspector, asset browser, course/drill organizer — for building courses without writing code: place targets, configure movement and weapons, playtest, save, reopen. |
| **Course player** (`GameDevelopmentProject`) | The standalone runtime that plays a course project through the same simulation code the editor authors. Ships with an example course (Target Practice → Speed Course → Final Test). |

See [`docs/CREATOR_GUIDE.md`](docs/CREATOR_GUIDE.md) for a walkthrough and
[`docs/SHOOTING_COURSE_MAKER.md`](docs/SHOOTING_COURSE_MAKER.md) for the full
design, current status and roadmap.

---

## The engine

Written from the ground up — no engine framework underneath.

- **Rendering** — OpenGL 3.3 core, a render queue, custom shaders, an offscreen
  render target the editor draws the scene into.
- **Scene** — component-based game objects, JSON serialization, prefabs, stable
  object ids.
- **Physics** — Bullet: kinematic character controller, rigid bodies, raycasts,
  trigger volumes.
- **Audio** — miniaudio.
- **Text / UI** — FreeType glyph atlas, an in-engine canvas/button system.
- **Assets** — glTF/GLB model loading (cgltf), PNG/JPEG images (stb_image),
  portable project folders that resolve every reference relative to the project.
- **Editor layer** — Dear ImGui (docking) + ImGuizmo, compiled separately and
  linked only into CourseMaker; the runtime has no dependency on it.

---

## Tech stack

| | |
|---|---|
| Language | C++17 |
| Build | CMake (≥ 3.16) |
| Graphics | OpenGL, GLFW, GLEW, GLM |
| Physics | Bullet 3.25 |
| Audio | miniaudio |
| Text | FreeType |
| Data | nlohmann/json |
| Editor UI | Dear ImGui (docking) + ImGuizmo |

All third-party libraries are vendored under `engine/thirdparty/` — no package
manager required. Full matrix in
[`docs/FORMATS_AND_DEPENDENCIES.md`](docs/FORMATS_AND_DEPENDENCIES.md).

---

## Build

```bash
cmake -S . -B build
cmake --build build --config Debug
ctest --test-dir build -C Debug --output-on-failure
```

Then:

```bash
build/Debug/CourseMaker.exe                  # the editor (opens the example project)
build/Debug/CourseMaker.exe path/to/project  # open a specific project folder
build/Debug/GameDevelopmentProject.exe       # play the example course
build/Debug/GameDevelopmentProject.exe path/to/project   # play any CourseMaker project
```

On Windows, `gen_proj_vs2022.bat` generates a Visual Studio 2022 solution.
Details and headless/CI flags in [`docs/BUILD.md`](docs/BUILD.md).

**Platforms:** developed and verified on Windows 11. Linux desktop builds and
sanitizer runs are covered by the Project C CI. macOS code paths exist but are
unverified.

---

## Repository layout

| Path | |
|---|---|
| `engine/source/` | engine — rendering, scene, physics, audio, text, IO |
| `engine/thirdparty/` | vendored dependencies |
| `source/` | game runtime — course lifecycle, drills, objectives, targets, weapons, player, HUD |
| `source/editor/` | CourseMaker — the editor application |
| `source/project/` | project / course document model (shared by editor and runtime) |
| `source/replay/` | run files, state hashing, course fingerprint, input bot (verified runs) |
| `source/analysis/` | aim tracker, drill difficulty analyzer (auto-par), plausibility flags |
| `assets/` | the bundled example project |
| `tests/` | unit suites (`course_tests`, `editor_tests`, `gameplay_tests`, `replay_tests`, `analysis_tests`, `systems_tests`) |
| `docs/` | design, creator guide, build, format matrix |

---

## Status

The engine is functional and the editor is a working prototype covered by 13
`ctest` entries. Unit suites cover systems/concurrency, impaired UDP loopback,
course logic, project/persistence/movement, gameplay logic (weapon fire timing,
magazines, paths, bindings), run files and input frames, and the aim model and
difficulty analyzer. Five end-to-end tests record a bot run of the real game,
verify it in a fresh process, flag it as automated, and reject two tampered
copies. A last workflow test drives the real editor — open a project, place targets, undo/redo,
save, **enter Play, let a real `CourseDirector` run intro → countdown → drill →
completion → results**, switch weapons and hold the trigger through the real
weapon logic, watch a moving target travel its path, pause/resume the drill's
music, stop, and confirm the authored scene came back untouched.

Working end to end today:
- Author an environment + any number of drills, each with its own targets,
  objectives, music, movement override and allowed weapons.
- **Weapons**: every drill spawns the player with its loadout — pistol, SMG,
  automatic rifle, sniper — each with its own fire mode (semi / auto / 3-round
  burst), cadence, magazine and reload, spread that blooms under sustained fire,
  recoil, sniper aim zoom, damage, model and sounds. Switch with 1–9 or the
  mouse wheel, reload with R (all rebindable, press-to-bind in the editor), with
  an ammo/weapon HUD and a crosshair that opens with the real spread.
- **Targets**: circle / square / triangle / image / model / knock / reach /
  armored (multi-hit health) targets; moving targets on multi-waypoint paths
  (presets, ping-pong / loop / once, easing, start delay, constant travel speed)
  with a live path preview in the viewport.
- **Audio**: per-drill music that starts at GO, pauses and resumes with the game
  and stops on completion; overlapping weapon sounds (voice pooling);
  master / music / effects mix.
- Playtest one drill or the whole course inside the editor, or play the project
  standalone: `GameDevelopmentProject <project-folder>` runs the same setup.
- New projects are playable immediately — spawned player, default key bindings
  and default assets are seeded automatically.
- Save, close, reopen, and move the whole project folder elsewhere.
- **Verified runs**: every standalone run is recorded to `<project>/runs/` and
  can be verified (`--verify`) or watched (`--replay`). See
  [Verified runs](docs/VERIFIED_RUNS.md).
- **Auto-par**: estimate a drill's difficulty and par time in the editor before
  anyone plays it.

Still in progress (tracked in `docs/SHOOTING_COURSE_MAKER.md`): the asset
**import** pipeline (drag-drop placement of project assets works; copying an
external file into the project with validation and relinking doesn't yet),
Blender import, per-pixel (alpha-tested) hits on image targets, and per-drill
weapon/movement overrides in a *standalone* whole-course run (the editor's drill
playtests honour them; the standalone player uses the project defaults).
