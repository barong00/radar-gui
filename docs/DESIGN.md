# Design Brief: Radar GUI

The task was "Write a Radar GUI." Everything else was left open, so most of
the engineering here is in the decisions. This document records them,
together with what I chose not to build and why.

## 1. How I read the task

| Open question | Decision | Why |
|---|---|---|
| **What kind of radar?** | A 2D **air surveillance** radar: a rotating primary radar with a co-located IFF/SSR interrogator, ~80 NM (150 km) instrumented range, 15 rpm. | This is the most widely used kind of radar display. It needs the full chain: raw plots, tracks, identity and alerts. It is also the domain of the role I am applying for. |
| **Who uses it?** | A **surveillance or air-defence operator** watching the recognised air picture: identifying tracks, spotting emergencies, noticing unidentified aircraft near a protected point. | The user decides the requirements. An operator needs a fast, low-clutter display and must be the one who decides identity. |
| **Where does the data come from?** | A **built-in, seeded simulator** behind an `ISensorSource` interface. | It works anywhere with no network, it is reproducible for testing, and it lets me produce exactly the situations the GUI has to handle (emergencies, manoeuvres, weak targets). A real feed plugs in behind the same interface. |
| **What does it run on?** | **Desktop (Linux, Windows, macOS), C++17 + Qt 6 Widgets.** | C++/Qt is the common stack for operator consoles in this industry: deterministic, no runtime, mature 2D painting, long-term support. Widgets instead of QML because a scope is custom painting plus standard tables, and Widgets keeps it to one language. |

## 2. Assumptions

- The radar is at the origin of a local east/north plane. For ≤ 150 km a
  flat-earth model has an error of < 0.2 %, which is below the display
  resolution. No geodetic coordinates or map underlay.
- The radar is **2D**, so it measures range and bearing only. Altitude
  comes only from Mode C IFF replies. A silent target therefore shows
  `---` for flight level. This is true to real systems, and the display
  makes it visible on purpose.
- Operator units follow aviation practice: NM, knots, flight level,
  bearings in degrees true. Internally everything is SI (`src/core/Units.h`),
  and conversion happens only at the display layer.
- One sensor, one operator, one workstation.
- Identity: Mode 5 → Friend, civil Mode 3/A → Neutral, no reply → Unknown.
  **Hostile is never assigned automatically.** Calling a track hostile is a
  human decision, so the software only lets the operator make it.

## 3. Architecture

```mermaid
flowchart LR
    subgraph core["radar_core (C++17, no Qt)"]
        S["ISensorSource<br/>(Simulator today)"] -- "SweepData<br/>plots per sector" --> T["Tracker<br/>association + α-β filter"]
    end
    subgraph app["radar_gui (Qt 6 Widgets)"]
        E["RadarEngine<br/>timing, plot afterglow"]
        P["PpiWidget<br/>scope view"]
        M["TrackTableModel<br/>track list"]
        W["MainWindow<br/>composition, alerts"]
    end
    E -- drives --> S
    E -- drives --> T
    E -- "updated()" --> P
    E -- "updated()" --> M
    P -- "selection, identity<br/>requests (signals)" --> W
    W -- "setManualIdentity" --> E
```

Key points:

1. **The domain core has no Qt in it.** Geometry, the simulator and the
   tracker are plain C++17. They are unit tested headless (`tests/`),
   evaluated offline (`tools/radar_eval`), and could be reused behind
   another front end or in a backend process.
2. **A single seam for data: `ISensorSource`.** The tracker and GUI never
   know where plots come from. Time is pushed in (`advance(dt)`), so the
   same code runs in real time, faster than real time (×8), or stepped
   deterministically in tests and in screenshot mode.
3. **Views are passive.** `PpiWidget` and `TrackTableModel` read engine
   state when `updated()` fires and report what the operator wants
   (select, set identity, zoom) through signals. They never change the
   model directly. All mutation goes through `RadarEngine`.
4. **One shared alert policy** (`Alerts.h`), used by the scope, the table
   and the status bar, so the three can never disagree.

### Threading

Everything runs on the GUI thread. One simulation step (sensor plus
tracker) takes microseconds: `radar_eval` runs 200 simulated minutes in
0.25 s. A worker thread would add locking and snapshot copying for no
measurable gain. If a real sensor arrives over the network, the receiver
belongs on its own thread and passes `SweepData` to the engine through a
queued signal. The interface already has the right shape for that.

## 4. Domain model

**Simulator** (`src/core/Simulator.*`)

- Rotating antenna, 4 s per revolution. Each step reports the plots in
  the sector swept during that step, which is how a real radar delivers
  data (sector by sector, not one complete frame).
- Probability of detection comes from a simplified radar equation: SNR
  falls with R⁴ and rises with RCS, and Pd is a logistic function around
  the detection threshold. It is not Swerling-accurate, but it is
  monotonic and easy to explain. As a result, the small drone in the
  scenario is detected intermittently and its track visibly coasts.
- Gaussian range and bearing noise, Poisson-distributed false alarms
  spread uniformly over the area, and IFF replies with a 97 % reply
  probability and Mode C altitude in 100 ft steps.
- The hand-written scenario (`Scenario.cpp`) covers every display feature:
  civil traffic, a friendly fighter doing a hard turn, a friendly aircraft
  in an orbit, a 7700 emergency, a silent fast mover heading inbound, a
  helicopter and a drone. Random inbound civil traffic keeps the picture
  busy.

**Tracker** (`src/core/Tracker.*`). I chose it to be simple and easy to
explain:

- Greedy global-nearest-neighbour association. Confirmed tracks pick first,
  so a track started by clutter cannot steal a plot from a real one.
- Gates: a single-plot track uses the maximum target speed × dt. A
  confirmed track uses a base gate plus ½·a·dt² for a 3 g manoeuvre, so
  the gate grows while a track coasts.
- Alpha-beta filter. Early updates use "expanding memory" gains, which
  equal a least-squares fit over the first k plots, so new tracks settle
  in a few scans.
- Confirmation after 3 plots. A track coasts after 1.5 missed scans and is
  dropped after 4.5. Tentative tracks are never shown to the operator.
- The display extrapolates each track to the current time, so symbols
  move smoothly instead of jumping once per revolution.

Measured over 20 seeds × 10 minutes (`radar_eval`): **99.8 %** of target
samples held by a confirmed track, **≈ 184 m** position RMS error, **≈ 6 m/s**
speed RMS error, and **0.15 %** false track samples.

## 5. HMI decisions

- **North-up PPI with afterglow.** This is the convention operators
  already know. Raw plots fade over one revolution, so the operator can
  see the sensor working without the scope filling with clutter.
- **MIL-STD-2525-style frames**: half circle = friend, half diamond =
  hostile, half square = neutral, quatrefoil = unknown. The shape carries
  the identity, so it still reads for colour-blind users and on a
  monochrome screen. The colours follow the standard palette as well.
- **Dark theme with low-saturation grid**: the scope is watched for long
  periods, often in dim rooms. Bright colour is kept for what needs
  attention: identities, alerts and the selection.
- **Alerts both on the object and in the status bar**: a blinking ring for
  an emergency squawk, a dashed ring for an unknown inside the zone, bold
  rows in the table and a status-bar list. The operator sees it wherever
  they are looking.
- **Fixed range scales (5–80 NM) instead of free zoom**: ring spacing stays
  round and predictable, as on real consoles.
- **Ground-truth overlay** (Truth button): a developer and evaluation
  tool that shows tracker error directly on the scope. It would be
  removed or locked in an operational build.

## 6. What I deliberately left out, and why

| Left out | Reason |
|---|---|
| **Real data feeds** (ASTERIX CAT-048/062, ADS-B, OpenSky) | Each one is a protocol project in itself, and a public internet feed would make the demo depend on someone else's service. I put the effort into the `ISensorSource` interface so a feed plugs in without changing the tracker or GUI. |
| **Maps, coastlines, airways** | They need a geodetic model, map data licensing and projection code. That is useful, but it does not change the core interaction. |
| **3D radar or height finding** | Altitude from Mode C is how 2D surveillance radars actually work, and it keeps the "unknown altitude" case honest. |
| **Kalman, IMM, JPDA or MHT tracking** | They are better in dense or manoeuvring traffic, but much harder to explain and to tune in the time available. The alpha-beta/GNN tracker sits behind its own class, and `radar_eval` gives a baseline to measure a replacement against. |
| **Multi-sensor fusion, data links (Link 16)** | Out of scope for a single-radar display. |
| **Engagement, weapons or threat evaluation** | This is a surveillance display. Threat evaluation and weapon assignment is a separate, safety-critical system with its own requirements. |
| **Raw video (A-scope, B-scan, signal processing)** | The operator works from plots and tracks. Signal processing is a separate layer of the system. |
| **Recording and replay** | Valuable, see future work. The seeded, deterministic simulator already covers the reproducibility that testing needs. |
| **Label decluttering** | Overlapping labels in dense traffic are a known gap. A proper solution is a layout problem in its own right. |
| **Localisation, user accounts, persistence beyond window layout** | Not needed to show the core of the product. |
| **Bit-exact determinism across compilers** | `std::normal_distribution` differs between standard libraries. Runs are reproducible on the same toolchain, which is enough for tests. |

## 7. Engineering practices

- **Layering**: core (pure C++) → engine (timing) → views (painting).
  Dependencies point one way only.
- **Tests**: 24 GoogleTest cases cover geometry (including bearing
  wrap-around), the simulator (Pd behaviour, rotation timing, IFF,
  determinism) and the tracker (confirmation, coasting, recovery, track
  separation, identity override), plus an end-to-end
  simulator-to-tracker test. The GUI has a headless smoke test that
  starts the full application and renders a frame.
- **CI** (GitHub Actions): builds with `-Wall -Wextra -Wpedantic -Wconversion
  … -Werror`, runs all tests and the tracker evaluation, and keeps the
  smoke-test screenshot as a build artefact.
- **Code style**: `.clang-format` and `.editorconfig` are in the
  repository. Types and units are explicit in names (`range_m`,
  `bearing_deg`). Comments explain *why*, not *what*.
- **Reproducibility**: `--seed` makes the scenario repeatable, and
  `--screenshot` renders deterministic images. Every screenshot in this
  document was produced that way.

## 8. How AI was used

AI (Anthropic's Claude) was used throughout, as the rules allow:

- **Decisions**: I chose the radar type, user, data source and stack after
  talking through the options with the AI. These decisions are mine, and
  I can defend them in the interview.
- **Code**: the AI wrote the first version of the core, the GUI, the tests
  and the CI. I directed it, and I reviewed, ran and adjusted the result.
- **Verification**: AI output was never accepted on trust. Every change
  was compiled with warnings as errors, unit tested, and checked visually
  using the headless screenshot mode. The tracker was measured with
  `radar_eval`. That measurement showed that the display was drawing
  stale positions (≈ 480 m error), which led to extrapolating tracks to
  display time (≈ 184 m).
- **Documentation**: the AI drafted this brief and the README from the
  decisions above. I edited them.

AI made it possible to cover a full sensor → tracker → display chain in
the time available. My role was choosing the scope, setting the
constraints and checking the results.

## 9. Future directions

1. **ASTERIX CAT-048 receiver** as a second `ISensorSource`, with UDP
   reception on its own thread.
2. **Recording and replay** of `SweepData` streams, for incident analysis
   and regression tests with real data.
3. **A better tracker**: a Kalman filter, then IMM for manoeuvring
   targets, and Hungarian or JPDA association, all measured against the
   current `radar_eval` baseline.
4. **Geographic display**: WGS-84 site position, coastlines and airspace,
   and an off-centred (panned) scope.
5. **Label decluttering** and operator-movable data blocks.
6. **Operator workflow**: acknowledging alerts, track notes, a history
   log, and configurable zones (polygons instead of a single ring).
7. **Performance at scale**: profile with 1000+ tracks, and move to
   QOpenGLWidget or cached layers (static grid, dynamic overlay) if
   needed.

## Screenshots

**Overview**: 80 NM scale. A 7700 emergency (blinking red) and an unknown
drone inside the 20 NM alert ring raise alerts in the status bar.

![Overview](img/overview.png)

**Selected track**: 40 NM scale. The friendly fighter is selected after
its turn. The curved history trail shows the manoeuvre, and the details
panel shows the IFF-derived identity, Mode C altitude and update count.

![Selected fighter](img/selected-fighter.png)

**Ground truth overlay**: 20 NM scale. Simulator truth (magenta crosses) is
drawn over the tracks, so tracker error shows directly on the scope. The
selected drone has no transponder, so it has no altitude and no SSR code,
and it is inside the alert ring.

![Truth overlay](img/truth-overlay.png)
