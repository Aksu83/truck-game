# Truck Yard

A small, native Windows C++ game. Drive a truck with a center-axle cargo trailer,
a semitruck with a box trailer, or a truck with a full trailer through generated
top-down factory yards, reversing into loading bays against the clock. No game engine, downloaded assets, or third-party libraries are required.

## Screenshots

![Semitruck driving through a distribution centre yard toward its lit unloading door](screenshots/semitruck-in-yard.png)

| | |
|---|---|
| ![Hard level at the gate with a tight bay that needs a 90° reverse](screenshots/tight-bay-gate.png) | ![Whole-yard zoom of a chemical plant with docks on the right and a truck with a full trailer at the gate](screenshots/full-trailer-whole-yard.png) |
| Level `SM3-00007`: semitruck at the gate of a tight hard yard | Level `FM3-00002`: full trailer, whole-yard zoom (**Tab**) |
| ![Truck with a center-axle trailer at a left-side gate next to the filling hall](screenshots/center-axle-trailer-start.png) | ![Best times popup listing saved level codes, rigs and times](screenshots/best-times.png) |
| Level `CM2-00012`: truck with center-axle trailer | Best times popup (**B**) with sample times |

## Download and play

No build is needed to play. Requires 64-bit Windows 10 or later.

1. Open the [latest release](https://github.com/Aksu83/truck-game/releases/latest).
2. Download `truck.exe` (the zip contains the same file).
3. Double-click `truck.exe`. You don't need to install anything.

The executable is not code-signed, so Windows SmartScreen may show
"Windows protected your PC". Choose **More info → Run anyway** if you trust the
download. Managed devices may block it under organization policy.

To open a shared level directly, pass its code: `truck.exe SM3-00007`.

## Build and play

Requires Windows 10 or later and Visual Studio 2022 or newer (or Visual Studio
Build Tools) with **Desktop development with C++** and a **Windows SDK** installed.
Run these commands in PowerShell from this folder:

```powershell
powershell -ExecutionPolicy Bypass -File .\build.ps1 -Run
```

The script finds the installed MSVC compiler automatically, builds the game,
and opens the game. Later, double-click
`build\truck.exe` or run:

```powershell
.\build\truck.exe
```

To build without launching, omit `-Run`. To also compile and run the optional
movement, trailer, collision, yard-generation, and scripted job checks:

```powershell
powershell -ExecutionPolicy Bypass -File .\build.ps1 -Test
```

Managed Windows devices may block newly compiled executables under organization
security policy. If a launch is blocked, contact your administrator rather than
disabling that policy. The game build does not require running the optional checks.

## Goal: the yard job

Truck Yard is a reversing simulator. Every level is a generated factory or
warehouse yard with a job:

1. Drive in from the public road through the yard gate. **The clock starts
   when your front bumper crosses the fence line.**
2. Sometimes you must first **unload** inbound cargo at a GOODS IN-style door.
3. Always **load** the site's outbound cargo at its dispatch door.
4. Hitch up and drive the whole rig back out through the gate. **The clock
   stops when the complete rig is outside the fence** after the job is done.

A job services either the **trailer only** or the **truck and the trailer**.
For truck + trailer jobs, back the trailer into its door, release it with
**T**, and then back the truck into the next door (doors are listed in the
objectives panel and tinted on the ground). Reconnect the trailer before leaving.

Docking means reversing the unit straight against the door: the rear must
touch the dock, centred on the door and nearly square to the building. A
progress bar appears over the door, and the unit must stay still until it
fills (unloading about 5 s, loading about 6 s). Moving away resets that door's
progress. The objectives panel shows each step and gives hints; the minimap
(top right) shows the whole yard.

Sites and cargo vary: distribution centre, paper mill, steel works, sawmill,
chemical plant, and food factory. Each has its own buildings, cargo drawn on
the vehicles, and typical yard obstacles (pallets, roll cages, forklifts,
containers, paper rolls, coils, scrap bins, logs, tanks, drums, reefers, parked
semitrailers, and so on). Obstacles are solid. The generator always keeps a
protected driving and turning area from the gate to every target door.

### Yard orientation

The code also fixes the yard's orientation. The dock buildings can face any
side of the screen (top, right, bottom or left), and the gate can be on any of
the four fences:

- **Opposite the docks**, anywhere away from the corners.
- **A side fence**, from just below the dock lanes (beside the apron) down to
  near the far corner. On levels with a tight bay, a side gate sits at or below
  the staging line so the exit has room for both 90° turns.
- **The dock wall itself.** The buildings are then split around a gap of at
  least 360 px, and the road runs between them onto the apron with no
  buildings or parked trailers in it. The gate stays at least 470 px from the
  corners. If that gap leaves no building with workable doors, the level uses a
  gate opposite the docks instead (about 5% of dock-wall layouts).

The status line names the dock and gate sides when a level loads. The arrow keys
always steer relative to the vehicle, so a turned yard drives exactly the same.

### Guaranteed job access

Before a level is playable, the generator deterministically drives its **entire
job** through the actual physics: spawn, gate entry, inbound work if required,
outbound work, release/truck docking/reconnection when required, and full-rig
exit. It uses only arrow-key inputs, waiting and the hitch control, with the
same fixed 120 Hz simulation step as gameplay. An open point-sized path or
an empty apron alone is not considered proof of access.

If that drive fails, the generator uses a fixed two-warehouse layout with
no loose obstacles or occupied bays, preserving the code, rig, yard size,
difficulty's gate/docking tolerances, site and required cargo services.
The status line identifies this as a **verified safe layout**. That layout
must also pass the full-job drive before it can be loaded; a failure is
reported explicitly and no unverified level is installed.

The fallback has only **90** rig/size/difficulty/job geometry combinations,
independent of the level number and site. Tests cover every one, replaying
the recorded controls independently and checking every intermediate vehicle
pose for collisions, bounds and articulation, plus service at each required
door and a valid finish. Negative tests block entry, individual work bays,
and the exit route, and verify rejection and deterministic recovery.

Thus access does not rely on sampling all 2,700,000 codes: each requested
code is checked at generation time, and the complete finite fallback family
is covered. This guarantees an executable solution **from the initial pose
in this game's static collision/steering model**, not easy human driving,
recovery from every player-created position, or real-world vehicle clearance.

## Level codes, sizes and difficulty

Each level has a shareable code such as `FM2-04821`:

| Part | Meaning |
| --- | --- |
| 1st letter | Rig: `C` truck + cargo trailer, `S` semitruck, `F` truck + full trailer |
| 2nd letter | Yard size: `S` small, `M` medium, `L` large |
| Digit | Difficulty 1-3: more obstacles, occupied bays, narrower gate, tighter docking; 3 adds tight bays |
| Number | Level number, 0-99999 |

The code fully determines the yard, its orientation and gate position, obstacles, cargo, doors, and job, so
players with the same build can race the same level. The code is shown in the
HUD and window title. Press **Ctrl+C** to copy it, **Ctrl+V** to load one from
the clipboard, or **C**/**Enter** to type one. You can also start with one:

```powershell
.\build\truck.exe FM2-04821
```

Your best time for each code is saved on this computer, so it is still there
after you close and reopen the game. Press **B** to open the **Best times**
popup: it lists every level you have finished with its rig, yard size,
difficulty, date and fastest time. Use Up/Down to select a level and Enter to
play it; B or Esc closes it. The game is paused while the popup is open.
**R** restarts the level and clears the clock. Changing rig, size, difficulty,
or level loads a different code with a fresh clock, so a time always belongs
to one complete run.

Best times are stored in `%LOCALAPPDATA%\TruckYard\best-times.txt` (one
`CODE<TAB>milliseconds<TAB>date` line per level). Only a faster time replaces
a saved one. Saving merges with times saved by other open game windows, and the
file is replaced in one step so a crash can't leave it half-written. If the file
can't be read or written, the status line and the Best times popup say so and
the time is kept for the rest of the session; the game retries the save at the
next finished job. Unreadable lines are skipped, and the original file is
copied to `best-times.txt.bak` before it is rewritten. Delete the file to
reset all best times.

## Tight bays (difficulty 3)

Many difficulty-3 levels stack site goods (pallets, coils, containers, ...)
on the apron right in front of the loading door. The stack straddles the
door's straight line, so there is no room to line the rig up and back
straight in. A lane stays open along the dock wall: drive along it past the
door, then reverse in through a roughly 90-degree turn. The HUD says
**Tight bay** when a level has one.

Tight bays are part of the code, so they reproduce exactly. They are used
only for trailer-only jobs (a truck-and-trailer job needs a straight door for
the truck body), and only the outbound loading door gets one. The access
check drives the same lane-and-quarter-turn manoeuvre, so these levels are
certified like any other. In a sweep of 900 hard codes, 418 had a tight bay
and all but one certified; that one loads the verified safe layout instead.

## Controls

| Key | Action |
| --- | --- |
| Up arrow | Drive forward in the direction the truck faces |
| Down arrow | Reverse (slower than forward) |
| Left / Right arrows | Steer the front wheels left / right |
| T | Release the trailer / reconnect nearby aligned hitches |
| 1 / 2 / 3 | Cargo trailer / semitruck / full trailer rig (new code) |
| Y | Cycle yard size |
| D | Cycle difficulty |
| N | New random level number |
| C or Enter | Type a level code (Enter loads, Esc cancels) |
| Ctrl+C / Ctrl+V | Copy the code / load a code from the clipboard |
| Tab | Camera: wide, close, or whole yard |
| H | Show or hide objectives |
| B | Best times popup (Up/Down select, Enter play, B/Esc close) |
| R | Restart the level |
| Esc | Quit (or close the open popup) |

The game and clock pause while the window is unfocused, a code is being
typed, or the Best times popup is open. The window fills most of the screen and keeps a 16:9 view; the camera
follows the truck.

## Driving model

The front wheels can steer while parked, but the truck only changes heading
while moving. Reversing makes the nose swing the opposite way to driving
forward with the same steering, matching the visible wheel angle.

Trailers pivot at the hitch and follow in forward and reverse. To reconnect,
bring the two green hitch markers together with the truck and trailer facing
roughly the same way and press **T**. The full trailer (**3**) has a
drawbar-steered front axle on a turntable plus a fixed rear axle; align the
truck with the drawbar when reconnecting.

The truck stops before its trailer can jackknife or the bodies collide, and
before any part of the rig hits a building, obstacle, fence, or parked
trailer. If a turn is blocked, straighten the wheels and drive forward.
This is a low-speed model: collisions stop movement rather than pushing or
damaging vehicles.

## Limitations

- Best times are stored per Windows user on this computer only; there is no
  online leaderboard. Compare times by sharing level codes.
- Codes are deterministic for the same game build; builds made with a
  different compiler could generate slightly different yards.
- Obstacles and buildings are axis-aligned rectangles.
- Automated checks drive every tested job with a scripted driver; real play
  is harder, especially at difficulty 3.

## Source

- `main.cpp`: Win32 window, camera, HUD, level codes, keyboard input, and double-buffered GDI drawing.
- `yard.hpp`: level codes, yard generator, site themes, and mission/timer rules.
- `yard_access.hpp`: runtime full-job access certification and validated fallback selection.
- `yard_tests.cpp`: determinism, access, mission, and timer checks plus scripted drives of generated jobs.
- `truck.hpp`: steering, trailer articulation, coupling, collisions, and yard boundaries.
- `scores.hpp`: local best-time file format, loading, and safe saving.
- `tests.cpp`: standalone movement, trailer, collision, and best-time storage checks, with no testing framework required.
- `build.ps1`: local MSVC build, optional checks, and launch.
- `screenshots/`: gameplay images shown in this README.

## License

Truck Yard is free to use, copy, modify and share under the [MIT License](LICENSE).
Any resemblance to real companies, places or other works is purely
coincidental; see [NOTICE.md](NOTICE.md).
