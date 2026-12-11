# Radar GUI: Air Surveillance Display

A C++17 / Qt 6 operator display for a 2D air surveillance radar. It has a
rotating-antenna PPI scope, IFF-based track identity, a sortable track list,
and alerts that the operator acknowledges. The display is fed by a seeded
radar simulator and a plot-to-track tracker. The simulator models the
radar horizon, the MTI blind speed and ground clutter. It sits behind a
sensor interface, so a real feed can replace it without changing the
tracker or the GUI.

![Overview](docs/img/overview.png)

Tracks are also classified as Aircraft, Helicopter, UAV or Unknown by a
random forest trained on **simulated data only**. See
**[docs/CLASSIFICATION.md](docs/CLASSIFICATION.md)**.

The design brief, **[docs/DESIGN.md](docs/DESIGN.md)**, covers the
assumptions, the decisions, what was deliberately left out, how AI was
used, and future directions.

## Features

**Display**
- North-up PPI scope with a rotating sweep and afterglow, range rings, a
  bearing scale and five range scales (5–80 NM). Raw plots fade over one
  antenna revolution.
- Track symbols are simplified MIL-STD-2525 air frames, so identity can be
  read by shape as well as colour. Each track has a history trail, a
  60-second velocity leader and a data block (track number, flight level,
  speed, SSR code). Coasting tracks are drawn dashed.
- Data blocks move out of each other's way. The selected track and tracks
  with alerts get the best positions, and a thin line connects a moved
  block to its symbol.
- A sortable track list that stays in sync with the scope, and a details
  panel for the selected track.
- A **Radar** panel and a status block on the scope: operating mode
  (Operate or Standby), antenna speed (10, 15, 20 or 30 rpm) and instrumented
  range (20, 40, 60 or 81 NM), and the health of the antenna, transmitter,
  receiver and signal processor. The radar offers these values, and refuses
  any other.
- A log with two pages. **Events** lists what happened on the whole scope:
  new and lost tracks, identity and squawk changes, and alerts raised,
  acknowledged and cleared. **Track** follows the selected track, with every
  radar update and event since it first appeared. It stays readable after
  the track is lost.

**Target classification** (details in [docs/CLASSIFICATION.md](docs/CLASSIFICATION.md))
- Each track is classified as **Aircraft**, **Helicopter**, **UAV** or
  **Unknown** from its speed, manoeuvres, altitude and measured radar
  cross-section (RCS). A random forest makes the prediction, trained in
  Python (`ml/`) on data from this project's simulator. **It is not
  validated on real radar data.**
- The list has a **Class** column (`UAV 87 %`, `Unknown`). The details panel
  shows the class, its confidence and the RCS. The data block on the scope
  shows a letter: A, H, U, or ? for Unknown.
- Below 54 % confidence the answer is Unknown. A class changes only on
  repeated evidence, so it does not flicker.
- Classification runs on a worker thread. The model is built into the
  program; without a model, or with a damaged one, the radar runs as before.

**Operator workflow**
- Friend, Neutral and Unknown identities are set automatically from IFF.
  **Hostile is set only by the operator** (right-click a track).
- Alerts for emergency squawks (7500/7600/7700) and for unknown or hostile
  tracks inside a configurable range. An unacknowledged alert pulses. Once
  the operator acknowledges it (right-click, or **Ack all** / Ctrl+K), it
  stays listed but stops pulsing until its condition clears. A changed
  emergency code raises a new alert, and an unacknowledged alert stays in
  the status bar as "TRACK LOST" if its track is dropped.
- Alarms for the radar itself: a degraded or failed unit raises an alarm,
  listed first in the status bar and in the log, and brings the Radar panel
  to the front. An alarm stays until it is acknowledged, even if the unit
  recovers first. The faults are injected by hand in the simulator
  (Radar panel, **Simulate** column); nothing fails at random.
- **Recording and replay.** The radar data of the live session is always
  recorded (the last 4 hours). **Recording** saves it to a file, replays it,
  or opens a saved file. A replay runs the stored plots through the same
  tracker, alerts and log, so the picture is computed again rather than
  played back as images. A replay bar moves through it; the live picture
  waits until **Back to live**.

**Radar realism (simulator)**
- The operator's settings change detection: a slower antenna or a shorter
  range puts more pulses on each target and raises the SNR. A degraded
  transmitter or receiver costs 6 dB, a degraded antenna triples the bearing
  error, and a degraded signal processor lets four times as many false
  alarms through. Standby or any failed unit stops all detection.
- **Radar horizon** (4/3-earth model): a 300 ft target stays hidden until
  about 55 km, then "pops up".
- **MTI blind speed**: a target flying across the beam (radial speed near
  zero) is mostly suppressed together with ground clutter.
- **Ground clutter** near the radar, which the tracker handles with a
  stricter confirmation rule inside a clutter zone.
- Detection probability from a simplified radar equation (SNR ∝ RCS / R⁴),
  measurement noise, false alarms, and IFF replies with Mode C altitude.

**Tracking**
- Greedy nearest-neighbour association with priority for confirmed tracks,
  an alpha-beta filter, and confirmation, coasting and deletion rules.
- Noise-aware **manoeuvre detection**: two large residuals in a row switch
  the filter to high gains for a few updates.

## Build

Requirements: CMake ≥ 3.21, a C++17 compiler, and Qt 6 (Widgets).
GoogleTest is taken from the system if present; otherwise CMake
downloads it.

**Linux (Ubuntu 24.04)**
```bash
sudo apt install cmake ninja-build qt6-base-dev libgl1-mesa-dev libgtest-dev
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure
./build/src/app/radar_gui
```

**Windows (Visual Studio 2022)**
1. Install Qt 6 for *MSVC 2022 64-bit*, either with the Qt Online
   Installer or without an account:
   `pip install aqtinstall` and then
   `python -m aqt install-qt windows desktop 6.8.3 win64_msvc2022_64 -O C:\Qt`.
2. Add `C:\Qt\6.8.3\msvc2022_64\bin` to `PATH`, so the application can find
   the Qt DLLs.
3. Use *Open a local folder* on the repository. In *Project → CMake
   Settings*, set the CMake command arguments to
   `-DCMAKE_PREFIX_PATH=C:/Qt/6.8.3/msvc2022_64`. Then build, and run
   `radar_gui.exe`. Tests appear in Test Explorer.

| CMake option | Default | Purpose |
|---|---|---|
| `RADAR_BUILD_GUI` | ON | Build the Qt application and display tests. Turn it off for core and tests only, with no Qt. |
| `RADAR_BUILD_TESTS` | ON | Build the unit tests and the GUI smoke test. |
| `RADAR_WARNINGS_AS_ERRORS` | OFF | Treat warnings as errors (CI uses this on both platforms). |

## Usage

| Action | How |
|---|---|
| Select a track | Left-click it on the scope, or click its row in the list |
| Set identity / acknowledge an alert | Right-click a track on the scope |
| Acknowledge all alerts | **Ack all** or `Ctrl+K` |
| Zoom | Mouse wheel, `+` / `-`, or the Range box |
| Freeze / resume | `Space` |
| Clear the selection | `Esc` |
| Follow a track in the log | Select it, or double-click one of its events |
| Show / hide the log | **Log** or `Ctrl+L` |
| Radar mode, antenna speed, range; simulate a fault | **Radar** panel (`Ctrl+R`) |
| Save the recording / open one | `Ctrl+S` / `Ctrl+O`, or **Recording** |
| Move through a replay | Replay bar at the bottom; **Back to live** ends it |

Command line:
```
radar_gui [--seed N] [--range NM] [--truth] [--replay FILE] [--fault UNIT] [--model FILE]
radar_gui --screenshot out.png [--warmup S] [--select TN] [--acknowledge] [--record FILE]   # headless render
```
`--fault` fails one unit: antenna, transmitter, receiver or processor.
`--record` saves the recording after `--warmup`.
`--model` loads another classifier model instead of the built-in one.
`--range` accepts the operator scales only: 5, 10, 20, 40 or 80. Invalid
values are rejected with a message and exit code 2.
For headless rendering, set `QT_QPA_PLATFORM=offscreen`. The saved window
layout is neither read nor changed by `--screenshot`.

## Repository layout

```
src/core/     Domain logic, plain C++17, no Qt: geometry, simulator, tracker, alerts,
              radar status and alarms, event log, recording and replay,
              track features, random forest, track classifier
src/app/      Qt front end: engine (timing), classification service (worker thread),
              PPI widget, scope projection, label layout, track model, log panel,
              radar panel, window
tests/        GoogleTest: 74 core, 16 display-logic and 17 widget tests (+ 1 GUI smoke test)
tools/        radar_eval: headless tracker accuracy and continuity evaluation
              radar_dataset: simulated training data and track-level classifier evaluation
ml/           Classifier training (Python, scikit-learn), model report
models/       Trained classifier: .forest (built into the program) and .onnx
docs/         Design brief, classification, screenshots
.github/      CI: Linux/GCC (-Werror) and Windows/MSVC (Debug, /WX) builds and tests
```

## Tracker accuracy

`./build/radar_eval 20 10` runs 20 seeds of 10 simulated minutes each, and
counts only targets the radar can physically see (inside coverage and
above the horizon).

| Metric | Value |
|---|---|
| Target-samples held by a confirmed track | 99.5 % |
| Position RMS error (extrapolated to display time) | ≈ 182 m |
| Speed RMS error | ≈ 7 m/s |
| Displayed track-samples with no matching target (false tracks) | 0.15 % |
| Track breaks (same aircraft gets a new track number) | 0.55 per target-hour |
