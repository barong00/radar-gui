# Radar GUI: Air Surveillance Display

A C++17 / Qt 6 operator display for a 2D air surveillance radar. It has a
rotating-antenna PPI scope, IFF-based track identity, a sortable track list,
and alerts that the operator acknowledges. The display is fed by a seeded
radar simulator and a plot-to-track tracker. The simulator models the
radar horizon, the MTI blind speed and ground clutter. It sits behind a
sensor interface, so a real feed can replace it without changing the
tracker or the GUI.

![Overview](docs/img/overview.png)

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
- A sortable track list that stays in sync with the scope, and a details
  panel for the selected track.

**Operator workflow**
- Friend, Neutral and Unknown identities are set automatically from IFF.
  **Hostile is set only by the operator** (right-click a track).
- Alerts for emergency squawks (7500/7600/7700) and for unknown or hostile
  tracks inside a configurable range. An unacknowledged alert pulses. Once
  the operator acknowledges it (right-click, or **Ack all** / Ctrl+K), it
  stays listed but stops pulsing until its condition clears.

**Radar realism (simulator)**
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
| `RADAR_WARNINGS_AS_ERRORS` | OFF | Treat warnings as errors (CI uses this on Linux). |

## Usage

| Action | How |
|---|---|
| Select a track | Left-click it on the scope, or click its row in the list |
| Set identity / acknowledge an alert | Right-click a track on the scope |
| Acknowledge all alerts | **Ack all** or `Ctrl+K` |
| Zoom | Mouse wheel, `+` / `-`, or the Range box |
| Freeze / resume | `Space` |
| Clear the selection | `Esc` |

Command line:
```
radar_gui [--seed N] [--range NM] [--truth]
radar_gui --screenshot out.png [--warmup S] [--select TN] [--acknowledge]   # headless render
```
For headless rendering, set `QT_QPA_PLATFORM=offscreen`.

## Repository layout

```
src/core/     Domain logic, plain C++17, no Qt: geometry, simulator, tracker, alerts
src/app/      Qt front end: engine (timing), PPI widget, scope projection, track model, window
tests/        GoogleTest: 38 core tests, 5 display-arithmetic tests (+ 1 GUI smoke test)
tools/        radar_eval: headless tracker accuracy and continuity evaluation
docs/         Design brief and screenshots
.github/      CI: Linux/GCC (-Werror) and Windows/MSVC (Debug) builds and tests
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
