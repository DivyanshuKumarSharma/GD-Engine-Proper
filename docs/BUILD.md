# Building GD-Engine / CourseMaker

## Requirements

| | |
|---|---|
| Compiler | C++17 (MSVC 2022 verified; Clang/GCC should work, unverified) |
| Build system | CMake ≥ 3.10 (CMake 4 works; a policy floor is set for vendored deps) |
| Platform | **Windows 11 — verified.** macOS / Linux: code paths exist, **unverified**. |
| GPU | OpenGL 3.3 core |

Default-build dependencies are vendored under `engine/thirdparty/` — no package
manager needed.

## Configure & build

```bash
cmake -S . -B build
cmake --build build --config Debug        # or Release
```

On Windows this uses the Visual Studio 2022 generator by default
(`gen_proj_vs2022.bat` does the same). Open `build/GameDevelopmentProject.sln`
in Visual Studio if you prefer.

### Targets

| Target | Output | What it is |
|---|---|---|
| `CourseMaker` | `build/<cfg>/CourseMaker.exe` | the visual editor |
| `GameDevelopmentProject` | `build/<cfg>/GameDevelopmentProject.exe` | standalone course player — plays a CourseMaker project folder, or the bundled example |
| `course_tests` | `build/<cfg>/course_tests.exe` | pure-logic course/objective/score tests |
| `editor_tests` | `build/<cfg>/editor_tests.exe` | project persistence / undo-redo / movement-model tests |
| `gameplay_tests` | `build/<cfg>/gameplay_tests.exe` | weapon fire timing / magazines / reload / spread, moving-target paths, key-binding and mouse-wheel input tests |
| `replay_tests` | `build/<cfg>/replay_tests.exe` | `.gdrun` format (round trip, corruption, malformed frames), claim diffs, state hashing, input-frame capture/injection, simulation-time stopwatch |
| `analysis_tests` | `build/<cfg>/analysis_tests.exe` | aim math, drill difficulty analyzer (model building, monotonicity, determinism, bundled drills), Fitts fit, plausibility flags |
| `Engine` / `imgui` | static libs | engine + editor UI |

The `assets/` folder is copied to the build directory at configure time. Reconfigure after changing assets. Packaged builds place assets beside the executables.

## Run

```bash
build/Debug/CourseMaker.exe                 # opens the bundled example project
build/Debug/CourseMaker.exe path/to/project # opens a specific project folder
build/Debug/GameDevelopmentProject.exe      # play the bundled example course
build/Debug/GameDevelopmentProject.exe path/to/project  # play a CourseMaker project
```

Every completed run is recorded to `<project>/runs/<UTC>_<score>.gdrun`
(the bundled example writes to `build/<cfg>/assets/runs/`). Run files are
covered in [Verified runs](VERIFIED_RUNS.md):

```bash
GameDevelopmentProject [project] --verify run.gdrun   # headless re-simulation: exit 0 verified,
                                                      # 2 rejected, 3 verified but flagged for review
GameDevelopmentProject [project] --replay run.gdrun   # watch it in a window
GameDevelopmentProject [project] --bot-record out.gdrun [--bot-seconds 70]
GameDevelopmentProject --verify run.gdrun --tamper claims|input   # self-check: must be rejected
```

### Headless / CI

```bash
ctest --test-dir build -C Debug --output-on-failure
```

Thirteen entries:

* unit suites — `systems_tests`, `netcode_loopback`, `course_tests`,
  `editor_tests`, `gameplay_tests`, `replay_tests`, `analysis_tests`;
* verified runs, end to end with the real game in hidden windows —
  `run_bot_record` (an input-only bot plays the bundled course and records it),
  `run_verify` (a fresh process re-simulates it: `RUN VERIFIED`),
  `run_flag_automated_inputs` (the same run is flagged for inhuman reaction
  times), `run_reject_tampered_claims` and `run_reject_tampered_input` (an
  inflated score and a 6-pixel aim nudge must both be `RUN REJECTED`, the
  latter at the first checkpoint after the edit);
* `editor_workflow` — a scripted end-to-end editor run: open → add targets →
  undo/redo → save → play → switch weapon and fire → pause/resume music →
  complete → stop → verify the authored scene is restored → run the difficulty
  analyzer on the edited drill.

The `run_*` and `editor_workflow` entries need an OpenGL context; music checks
are skipped (not failed) when no audio device is available.

Extra CourseMaker flags:

* `--demo` — run the scripted workflow, print `DEMO WORKFLOW PASSED/FAILED`, quit.
* `--shots <dir> [--frames N]` — run N frames, save PNG screenshots, quit.

`GameDevelopmentProject --selftest` runs a bot playthrough of all three
drills of the bundled example (loaded from its `project.json`); `--shots <dir>`
adds per-state screenshots. Any argument not starting with `-` is a project
folder to play.

## Notes

* First launch writes `coursemaker_layout.ini` next to the executable (the dock
  layout). Delete it to get the default layout back.
* `highscores.json` is written next to `GameDevelopmentProject.exe`; delete it
  before re-running `--selftest` (the harness expects a clean slate for the
  "first run sets a high score" check).

## Project C systems and profiling

See [Project C](PROJECT_C.md) for the headless systems build, Tracy and Google
Benchmark options, frame captures, UDP experiment, Linux sanitizer script and ZIP
packaging. Default builds now include `systems_tests`, `netcode_demo` and
`systems_bench`. Optional profiler/benchmark dependencies
require an initial download. The default build still uses vendored dependencies.
