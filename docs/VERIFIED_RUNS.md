# Verified runs

GD-Engine can **prove a score**. Every run of a course is recorded as the
inputs it consumed, one small frame per simulation tick. Anyone with the same
build and the same course can re-simulate the run headless and get one of
three answers:

* **verified**: every claimed number comes out exactly the same;
* **rejected**: the claims or the simulation differ, with the first divergent
  tick named;
* **verified but flagged**: the inputs are genuine, but the aim statistics look
  automated.

```
GameDevelopmentProject [project] --verify run.gdrun   # exit 0 verified, 2 rejected, 3 flagged for review
GameDevelopmentProject [project] --replay run.gdrun   # watch it
```

## Why this is unusual

General-purpose engines don't give you a run you can check after the fact.
Unity and Unreal can be made deterministic with effort and offer replay or
recording tools, but they give you no input log that an independent process
replays from a clean start to accept or reject a claimed result. Unreal's
replay system records replicated network state for playback. It does not
re-derive the outcome from inputs, and its physics doesn't promise run-to-run
determinism by default. Unity ships no replay verifier at all. Building one on
top means owning the simulation loop, the physics stepping, every clock and
every random number, and that is the level this engine works at.

What it enables:

* **Leaderboards that can't be faked by editing a file.** A server, or anyone
  else, re-runs the inputs. The claimed score is never trusted.
* **Exact replays.** A 40-second run is about 14 KB, small enough to attach to
  a score.
* **Desync forensics.** Checkpoint hashes name the first half-second in which a
  re-simulation drifted. That's useful far beyond anti-cheat, for example after
  changing physics code.

## How it works

```mermaid
flowchart LR
    subgraph Record["Recording (play or bot)"]
        D[Keyboard / mouse] -->|CaptureFrame| F[ActionFrame per tick]
        B[Input bot] --> F
        F -->|InjectFrame| S1[Fixed-step simulation]
        S1 -->|every 60 ticks| H1[State hash]
    end
    F --> R[(".gdrun<br/>inputs + claims + hashes")]
    H1 --> R
    S1 -->|final result| R
    subgraph Verify["Verification (fresh process, headless)"]
        R -->|frames| S2[Same simulation,<br/>fresh physics world, same seed]
        S2 --> H2[State hash]
        H2 -->|compare| V{all match?}
        S2 -->|claims| V
    end
    V -->|yes| OK[RUN VERIFIED]
    V -->|no| NO[RUN REJECTED + first divergent tick]
```

**One input path.** The simulation never reads devices during a run. Each
tick, the live keyboard and mouse are reduced to an `ActionFrame`: bitmasks
over the course's sorted action table (held, pressed, released), plus mouse
look in pixels and wheel scroll. That frame is then *injected* back into the
input system, and every gameplay query answers from it. Raw key queries report
nothing while a frame is injected. A live run, a bot run and a verification
therefore consume frames through exactly the same code. Frames name actions,
not keys, so a run replays the same on a machine with different bindings.

**A fixed-step clock.** The engine runs the simulation at 120 Hz with an
accumulator. Each tick consumes one frame, steps physics by exactly 1/120 s
with no substeps, updates gameplay and clears input edges. Rendering shows the
latest tick. In verify mode, up to 480 ticks run per rendered frame.

**Everything that could differ was removed.** Each item was a real source of
divergence, found and fixed while building this:

| Source of divergence | Fix |
|---|---|
| Run and drill timers read the wall clock | Stopwatches in simulation-time mode advance only by simulated ticks |
| Physics stepped by the frame's delta | Fixed 1/120 s steps, zero substeps |
| Bullet's broadphase pair order and IDs depend on the world's history | A fresh physics world for every run (`PhysicsManager::ResetWorld`) |
| Weapon spread seeded from object IDs or time | A run seed stored in the run header |
| Several ticks in one frame saw the same key press | Input edges are cleared per tick, not per frame |
| Several cursor events in one frame kept only the last delta | The delta accumulates until the tick consumes it |
| Mouse look was scaled by the frame time | Look is pixels × degrees-per-pixel, independent of frame rate |
| Several ticks in one frame duplicated draw calls | The render queue is cleared per tick and kept on frames with no tick |
| Bullet is compiled with `/fp:fast` by default, so the optimiser reorders float maths differently per build configuration (a Debug-recorded run diverged in Release at tick 19, in a cube settling on its pedestal) | Bullet is built with `/fp:precise` (`USE_MSVC_FAST_FLOATINGPOINT OFF`) |

**Checkpoints.** Every 60 ticks (0.5 s), and on the final tick, the recorder
hashes the state that decides the rest of the run with 64-bit FNV-1a:

* game state, drill index and countdown;
* shots, hits, and the drill and run timers;
* the player's position, rotation, active weapon, ammo and reload state;
* every drill object's name, liveness, position, health, and
  consumed/knocked/reached flags.

Floats are hashed by bit pattern, with −0 folded into +0 and every NaN into
one value. Verification computes the same hashes and records the first
mismatch.

**Binding to the course.** The header stores a fingerprint of the exact course
played: the playable scene after movement and loadout are applied, every drill
(targets, paths, objectives, par times), the player tuning file and the
simulation version. A run recorded on a different version of the course, or on
a build whose gameplay rules changed (`kSimulationVersion`), is refused before
simulating.

## File format (version 1)

Little-endian throughout.

| Field | Size | Notes |
|---|---|---|
| magic | 5 | `GDRUN` |
| format version | u8 | `1` |
| header length | u32 | at most 4 MiB |
| header | JSON | simulation version, tick rate, seed, course name and hash, recorder, action table, claims, checkpoints, aim report |
| frame count | u32 | at most 432,000 (one hour) |
| frames | variable | per frame: a flags byte, then only the fields it names: held mask (only when it changed), pressed, released, look X, look Y, scroll |
| checksum | u64 | FNV-1a of every preceding byte |

An idle tick costs one byte. Holding a key costs 4 bytes when the hold starts.
Decoding rejects:

* unknown flag bits;
* action bits outside the action table;
* non-finite floats;
* truncation;
* trailing bytes;
* oversized headers or frame counts.

The checksum only catches accidents. Anyone can recompute it, and the tests
show that a hand-edited, resealed file decodes fine. **Trust comes from
re-simulation, not from the file.**

## Measured

The bundled example course was played by the input bot (Windows 11, MSVC
19.44, one machine):

| | |
|---|---|
| Run | 3 drills, 4,987 ticks (41.6 s simulated), score 24,566, 31/34 hits |
| File | 13,768 bytes: 10,331 for the frames (2.07 bytes per tick), 3,415 for the header (84 checkpoints, claims, aim report) |
| Verify, Release build | **2.74 s** for the whole process (median of 5). A 1-second run takes 1.79 s, so start-up and teardown cost about 1.8 s and re-simulating 41.6 s of play takes about 0.95 s (**about 44× real time**) |
| Verify, Debug build | 9.1 s for the whole process |
| Debug ↔ Release | Runs recorded by either build verify on the other. The bot's recordings from the two builds are byte-identical apart from the timestamp |
| Inflated score (+500, +1 hit) | rejected with `hits: claimed 32, simulated 31` and `score: claimed 25066, simulated 24566` |
| Aim nudged 6 px for 30 ticks at tick 2493 | rejected at checkpoint tick 2520, 27 ticks after the edit. The run then fails to finish, and 10 claims differ |

The tamper cases run in CI as `run_reject_tampered_claims` and
`run_reject_tampered_input`.

## Plausibility flags

Re-simulation proves that a score follows from its inputs. It can't prove a
person produced them: a perfect aimbot emits valid inputs. So the verifier
also recomputes the aim report from the simulation (shots, hits, reaction to
GO, time between kills, miss error, grouping) and checks it against
conservative human limits:

* median first-shot reaction under 0.12 s, over at least 3 kills;
* accuracy above 98% over at least 40 shots;
* median time between kills under 0.15 s, over at least 8 kills.

Any hit prints `REVIEW: n plausibility flag(s)` and exits 3. The bundled bot
reacts in about 0.07 s and is flagged every time (`run_flag_automated_inputs`).
These are review signals, not proof of cheating. The thresholds sit in
`analysis/Plausibility.h`.

## Limits

* **Same compiler and math library.** Debug and Release builds from the same
  compiler verify each other (checked; see above). A different compiler, or a
  different C runtime, can round transcendental functions differently. The
  runtime's math functions can also pick CPU-specific code paths (FMA) on
  other hardware. Runs are bound to the simulation version and the course, so
  verify with the build that shipped them. A portable math layer for
  cross-platform verification is future work.
* **Input automation is only flagged, not prevented.** See above.
* **Recording happens in the standalone player.** Editor playtests are not
  recorded.
* **Single-player.** Each run is self-contained. Verifying networked play
  would need the same treatment applied to the UDP lab's inputs.
