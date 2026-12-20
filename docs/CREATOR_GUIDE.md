# CourseMaker — creator guide

A short tour of building a shooting course. No coding required.

## Open the editor

* `CourseMaker.exe` — opens the bundled **Marksman Fundamentals** example.
* `CourseMaker.exe C:\path\to\my-course` — opens a project folder.
* **File ▸ New Project…** — pick a name and a parent folder; CourseMaker creates
  `<parent>/<name>/` with `project.json`, a starter environment and one drill.

The window has: **Toolbar** (play controls, gizmo mode, grid snap), **Viewport**
(the 3D view), **Hierarchy** (scene tree), **Inspector** (selected object),
**Assets** (files in the project), **Course** (course + drill settings),
**Diagnostics** (log and validation). Drag panel edges to resize; the layout is
remembered. **View ▸ Reset Layout** restores the default.

## Move around the viewport

Hold the **right mouse button** and steer with **W A S D** (Q / E = down / up).
**Shift** = faster, **Ctrl** = slower. **Middle-drag** = pan, **wheel** = dolly.
Select an object and press **F** to frame it.

## Build a course

1. **Course panel ▸ Drills** — press **+ Add Drill**. Right-click a drill to
   move it up/down, duplicate or delete. There is no fixed limit; validation
   warns past ~64.
2. Click a drill to make it the **active** drill — its targets appear in the
   viewport under `DrillRoot` and are editable like anything else.
3. **Add menu** — drop in targets (circle / square / triangle / knock cube /
   armored / moving / circuit / reach zone), shapes, or environment blocks. New
   objects appear in front of the camera and are selected.
4. Select an object and edit it in the **Inspector**: name, transform
   (drag the fields or use the on-screen **gizmo** — W / E / R switch
   move / rotate / scale, Grid Snap in the toolbar), and per-component settings
   (target kind & scoring, mesh size & colour, moving-target path & speed, …).
5. **First-person placement**: double-click a model or image in **Assets** (or
   drag it into the viewport). A ghost follows the crosshair — **wheel** changes
   distance, **R** rotates, **Shift** aligns to the surface, **left click**
   confirms, **Esc** cancels. Every placement is one undo step.
6. **Course panel ▸ Objectives** — add shoot / knock / reach / finish goals, set
   the amount and the HUD text. Diagnostics flags a drill that asks for more
   target hits than it has targets.

### Tough targets

A target's **Health** in the Inspector is how much damage it takes before it
counts as hit (0 = any hit). The Inspector shows how many shots each weapon
needs — e.g. the **Armored Target** (100 hp) takes 3 pistol rounds or 1 sniper
round. Non-lethal hits make the target pulse so the player sees the round landed.

### Moving targets

Add a **Moving Target** (back and forth) or **Circuit Target** (loops a box),
or give any target a MovingTarget component. In the Inspector:

* **Preset path** — Horizontal, Vertical, Diagonal, Zigzag or Box (Box also
  switches to looping), scaled by *Preset size*.
* **Waypoints** — edit, add or remove points. They're relative to where the
  target sits, so moving the target moves its whole path.
* **Speed** (metres per second along the path), **Playback** (ping-pong, loop,
  once), **Easing** (slow in/out at each waypoint), **Start delay**.

The viewport draws every path (toggle **Paths** in the toolbar). Selecting a
target numbers its waypoints, and a marker runs along the path at the speed it
will move in Play.

## Movement, weapons, audio

* **Course ▸ Movement defaults** — pick a **Feel** preset (Responsive is the
  Counter-Strike-style reference) or set Move Speed, Jump Height (metres),
  accel / decel / friction / air control / sensitivity directly. A drill can
  untick *Inherit project movement* to override.
* **Course ▸ Weapons** — starts with one of each category (Pistol, SMG,
  Automatic Rifle, Sniper); add, duplicate or delete as many as you like. Edit
  fire mode (semi = one shot per click, auto = hold, burst = 3 rounds per
  click), fire rate, damage, magazine, reload time, spread, recoil, and (for
  snipers) aim zoom. Weapons with no imported model use a simple built-in shape;
  model, scale, grip and muzzle offsets are editable. Each weapon can have its
  own **fire / reload / empty** sounds — press **Play** next to a field to hear
  it, or drag a `.wav` from Assets onto it.
* A drill's **Allowed Weapons** (empty = every project weapon) is the loadout
  you carry in that drill, in slot order.
* **Course ▸ Key Bindings** — click a binding and press the key, mouse button
  or wheel direction you want (Esc cancels). Defaults: **1–4** weapon slots,
  **wheel** next / previous, **R** reload, **right mouse** aim. A red field
  means two actions share a key.
* **Course ▸ Audio mix** — master, music and effects volume. Each drill's
  **Music** field takes a `.wav`; it starts at GO, pauses with the game and
  stops when the drill is complete.

## Playtest

Press **Play Drill** to run just the active drill, or **Play Course** to run
every drill in order. You spawn as the player with real movement and the
drill's whole loadout. The HUD shows the active weapon, ammo
(`15 / 15`, red when low, `RELOADING` while reloading) and your slots; the
crosshair opens up as sustained fire spreads your shots and closes as you
settle. Running a magazine dry reloads automatically. Hold **right mouse** to
aim — with a sniper that zooms in. You get the same intro card,
3‑2‑1‑GO countdown, HUD (objectives, timer, crosshair), and — once every
objective is met — a results screen with your time, accuracy and score that
the standalone course player shows, because it's the same `CourseDirector`
running underneath.

The mouse is captured for aiming while playing, so the toolbar isn't reachable
until you pause. **Esc** pauses (and frees the cursor); press it again — or
click **Resume** — to keep going. Click **Stop** once paused to return to
editing, or **Restart** to rebuild the scene and start the run over from
scratch. **Enter** confirms the results screen (retry) or skips a completion
card's dwell.

Play always runs on a throw-away copy of the scene, so **Stop** restores
exactly what you authored — target positions, deleted objects, all of it.

## Check difficulty before anyone plays (auto-par)

At the bottom of the drill's settings in the **Course** panel, **Analyze drill**
plays the drill 2000 times with a simulated human shooter and reports how long
it takes. The shooter has a reaction time, Fitts'-law flicks (bigger jumps to
smaller targets take longer), aim error that grows with weapon spread and target
motion, a search delay for targets outside the central view, re-click limits,
magazines and reloads. Pick **Casual**, **Regular** or **Expert**.

You get a difficulty from 1 to 10, the median and the 10th/90th percentile
times, a histogram, the expected accuracy, and a table of the targets that cost
the most time (with their angular size from the start position and the chance
to hit each one per shot). **Use as par time** sets the drill's par to the
median, rounded up to the next half second. Warnings tell you when:

* the objectives ask for more than the drill holds (wrong tag or kind, too few
  targets) — the drill can't be finished;
* a target is tiny from where the player stands, or moves fast across the view;
* the current par is faster than 90% of simulated runs, or so generous that every
  run earns the whole time bonus.

Targets in the course layer count too, because they're live in every drill.
The model doesn't see walls, so it assumes clear sight lines, and it walks to
reach zones in a straight line. Knock targets are counted as two shots each.

## Your runs are recorded and verifiable

Every run you finish in the standalone player is saved to `<project>/runs/` as
a small `.gdrun` file (about 14 KB for the 40-second example course). It stores
your inputs, not a video. Anyone with the same build and the same course can
check it:

```
GameDevelopmentProject.exe C:\path\to\my-course --verify C:\path\to\run.gdrun
```

The verifier replays your inputs through the real simulation and checks that
every claimed number (score, time, hits, each drill's result) comes out the
same. A run that was edited, or recorded on a different version of the course,
is rejected. `--replay` plays it back in a window instead. Details are in
[Verified runs](VERIFIED_RUNS.md).

## Save, share, move

**File ▸ Save** (Ctrl+S) writes `project.json`, every drill file and the
environment scene, and drops a timestamped copy in `backups/`. The whole project
folder is portable: zip it, move it, hand it to someone else, and
**File ▸ Open Project…** reopens it — every reference inside is folder-relative.

To play a course without the editor, pass its folder to the course player:
`GameDevelopmentProject.exe C:\path\to\my-course`. It uses the project's
drills, music, mix, key bindings, movement and weapons. (In a whole-course
standalone run, every drill uses the project's default movement and full
weapon list; per-drill overrides apply in the editor's Play Drill for now.)

## When something is wrong

The **Diagnostics** panel collects engine messages and validation results.
Press **Revalidate** any time. Malformed files, missing assets and impossible
drill setups are reported there rather than crashing the editor.
