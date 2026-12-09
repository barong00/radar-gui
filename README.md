# Radar GUI: Air Surveillance Display

A C++17 / Qt 6 operator display for a 2D air surveillance radar. It has a
rotating-antenna PPI scope, IFF-based track identity, a sortable track list,
and alerts for emergencies and for unidentified aircraft inside a protected
zone. A built-in, seeded radar simulator and a plot-to-track tracker feed the
display. The simulator sits behind a sensor interface, so a real feed can
replace it later.

![Overview](docs/img/overview.png)

The design brief in **[docs/DESIGN.md](docs/DESIGN.md)** covers the
assumptions, the decisions, what was deliberately left out, how AI was used,
and future directions.

## Features

- **PPI scope**: north-up scope with a rotating sweep and afterglow, range
  rings, a bearing scale and five range scales (5–80 NM). Raw plots fade
  over one antenna revolution.
- **Tracks**: symbols are simplified MIL-STD-2525 air frames, so identity
  is readable by shape as well as colour. Each track has a history trail,
  a 60-second velocity leader and a data block (track number, flight
  level, ground speed, SSR code). Coasting tracks are drawn dashed.
- **Identity**: Friend (Mode 5), Neutral (civil SSR) and Unknown (no
  reply) are set automatically from IFF. Hostile is set **only by the
  operator** (right-click a track). Operator overrides are marked "(M)".
- **Alerts**: emergency squawks 7500, 7600 and 7700 blink and appear in
  the status bar. Unknown or hostile tracks inside a configurable alert
  range are highlighted.
- **Track list**: sortable table that stays in sync with the scope
  (selecting in one selects in the other), plus a details panel for the
  selected track.
- **Controls**: freeze, simulation speed ×1–×8, range, layer toggles
  (plots, trails, leaders, labels, alert ring, simulator ground truth) and
  scenario restart.
- **Deterministic**: the same `--seed` always gives the same scenario.

## Build

Requirements: CMake ≥ 3.21, a C++17 compiler, Qt 6 (Widgets). GoogleTest is
used from the system if present; otherwise CMake downloads it.

```bash
# Ubuntu 24.04
sudo apt install cmake ninja-build qt6-base-dev libgl1-mesa-dev libgtest-dev

cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure
./build/src/app/radar_gui
```

On Windows or macOS, install Qt 6 with the Qt Online Installer and pass
`-DCMAKE_PREFIX_PATH=<Qt>/6.x/<kit>` when you configure.

| CMake option | Default | Purpose |
|---|---|---|
| `RADAR_BUILD_GUI` | ON | Build the Qt application. Turn it off to build only the core library and tests, with no Qt. |
| `RADAR_BUILD_TESTS` | ON | Build the unit tests and the GUI smoke test. |
| `RADAR_WARNINGS_AS_ERRORS` | OFF | Treat warnings as errors. CI turns this on. |

## Usage

| Action | How |
|---|---|
| Select a track | Left-click it on the scope, or click its row in the list |
| Set identity | Right-click a track on the scope |
| Zoom | Mouse wheel, `+` / `-`, or the Range box |
| Freeze / resume | `Space` |
| Clear selection | `Esc` |

Command line:

```
radar_gui [--seed N] [--range NM] [--truth]
radar_gui --screenshot out.png [--warmup SECONDS] [--select TN]   # headless render
```

To render without a display, set `QT_QPA_PLATFORM=offscreen`.

## Repository layout

```
src/core/     Domain logic, plain C++17, no Qt: geometry, simulator, tracker
src/app/      Qt front end: engine (timing), PPI widget, track model, main window
tests/        GoogleTest unit and integration tests for the core
tools/        radar_eval: headless tracker accuracy evaluation
docs/         Design brief and screenshots
.github/      CI: build with -Werror, run tests, run evaluation, keep a smoke screenshot
```

## Tracker accuracy

`./build/radar_eval 20 10` runs 20 seeds of 10 simulated minutes each.
Current results:

| Metric | Value |
|---|---|
| Target-samples held by a confirmed track | 99.8 % |
| Position RMS error (extrapolated to display time) | ≈ 184 m |
| Speed RMS error | ≈ 6 m/s |
| Displayed track-samples with no matching target (false tracks) | 0.15 % |
