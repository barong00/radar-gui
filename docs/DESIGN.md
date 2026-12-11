# Design Brief: Radar GUI

The task was "Write a Radar GUI." Everything else was left open, so most of
the engineering here is in the decisions. This document records them,
together with what I chose not to build and why.

## 1. How I read the task

| Open question | Decision | Why |
|---|---|---|
| **What kind of radar?** | A 2D **air surveillance** radar: a rotating primary radar with a co-located IFF/SSR interrogator, ~80 NM (150 km) instrumented range, 15 rpm, 15 m antenna height. | This is the most widely used kind of radar display. It needs the whole chain: raw plots, tracks, identity and alerts. It is also the domain of the role I am applying for. |
| **Who uses it?** | A **surveillance or air-defence operator** watching the recognised air picture: identifying tracks, spotting emergencies, reacting to unidentified aircraft near a protected point. | The user drives the requirements. An operator needs a fast, low-clutter display, alerts that do not wear them out, and the final say on identity. |
| **Where does the data come from?** | A **built-in, seeded simulator** behind an `ISensorSource` interface, or a **recording** of it played through the same interface. | It works anywhere with no network, it is reproducible for testing, and it lets me create exactly the situations the GUI has to handle. A real feed plugs in behind the same interface. Everything the display shows, including radar faults, is simulated. |
| **What does it run on?** | **Desktop (Linux, Windows), C++17 + Qt 6 Widgets.** | C++/Qt is the common stack for operator consoles in this industry: deterministic, no runtime, mature 2D painting, long-term support. I chose Widgets over QML because a scope is custom painting plus standard tables, and Widgets keeps the code in one language. |

## 2. Assumptions

- The radar is at the origin of a local east/north plane. Up to 150 km, a
  flat-earth projection is accurate enough for display. The earth's
  curvature is still modelled where it matters physically: for line of
  sight (the radar horizon).
- The radar is **2D**: it measures range and bearing only. Altitude comes
  only from Mode C IFF replies, so a silent target shows `---` for flight
  level. Real systems behave the same way, and the display makes it
  visible on purpose.
- Operator units follow aviation practice: NM, knots, flight level, and
  degrees true. Internally everything is SI (`src/core/Units.h`), and
  conversion happens only at the display layer.
- One sensor, one operator, one workstation.
- Identity: Mode 5 → Friend, civil Mode 3/A → Neutral, no reply → Unknown.
  **Hostile is never assigned automatically.** Declaring an aircraft
  hostile is a human decision, so the software only lets the operator
  make it.

## 3. Architecture

```mermaid
flowchart LR
    subgraph core["radar_core (C++17, no Qt)"]
        S["ISensorSource<br/>Simulator or ReplaySource"] -- "SweepData<br/>plots per sector" --> T["Tracker<br/>association + α-β filter"]
        S -- "SweepData + status" --> R["Recorder<br/>last 4 h"]
        S -- "status" --> Y["SystemMonitor<br/>radar alarms"]
        T -- tracks --> A["AlertMonitor<br/>raise / ack / clear"]
        T -- tracks --> L["EventLog<br/>events + record per track"]
        A -- alerts --> L
        Y -- alarms --> L
    end
    subgraph app["radar_gui (Qt 6 Widgets)"]
        E["RadarEngine<br/>timing; only place state changes"]
        P["PpiWidget<br/>scope view"]
        M["TrackTableModel<br/>track list, 4 Hz"]
        G["LogPanel<br/>events / followed track, 4 Hz"]
        C["RadarPanel<br/>control + system status"]
        W["MainWindow<br/>composition"]
    end
    E -- drives --> S
    E -- drives --> T
    E -- drives --> A
    E -- drives --> L
    E -- "updated()" --> P
    E -- "updated()" --> M
    E -- "updated()" --> G
    E -- "updated()" --> C
    C -- "settings / fault<br/>(signals)" --> E
    P -- "select / identity / ack<br/>(signals)" --> W
    W -- "slots" --> E
```

Key points:

1. **The domain core has no Qt in it.** Geometry, the simulator, the
   tracker and the alert rules are plain C++17. They are unit tested
   headless, evaluated offline with `tools/radar_eval`, and reusable
   behind any front end.
2. **One seam for data: `ISensorSource`.** The tracker and the GUI never
   know where plots come from. Time is pushed in through `advance(dt)`,
   so the same code runs in real time, faster than real time (×8), or
   stepped deterministically in tests and in screenshot mode. The sensor
   also reports its settings and the health of its units, says which
   settings it accepts, and refuses others. A recording has no settings to
   change, so the same panel simply becomes read-only.
3. **Views are passive, and state changes in exactly one place.**
   `PpiWidget`, `TrackTableModel` and `LogPanel` only read. Operator intent (select,
   set identity, acknowledge, zoom) leaves the views as signals, and only
   `RadarEngine` slots change state.
4. **One definition of every rule.** The alert conditions live in
   `AlertMonitor`. The scope, the list and the status bar all ask it, so
   they can never disagree. The alert range has a single owner as well.

### Threading

Everything except target classification runs on the GUI thread. One
simulation step (sensor, tracker and alerts) takes microseconds: `radar_eval` runs 200 simulated minutes in
about 0.3 s. A worker thread would add locking and snapshot copying for no
measurable gain. A real network sensor would get its own receiver thread,
passing `SweepData` to the engine through a queued signal. The interface
already has the right shape for that.

Target classification is the exception. A model is the part most likely to
grow (a bigger forest, a neural network), and its cost is not under this
code's control. So `ClassificationService` runs it on a worker thread that
owns all classifier state, and the engine only posts feature vectors and
receives results through the event loop. See
[CLASSIFICATION.md](CLASSIFICATION.md).

## 4. Radar model (simulator)

Each effect is small, has a named parameter in `RadarParams`, and has its
own unit test.

| Effect | Model | What the operator sees |
|---|---|---|
| **Rotating antenna** | 4 s per revolution. Each step reports the plots of the sector just swept, as a real radar does. | Plots appear behind the sweep, not all at once. |
| **Detection probability** | Simplified radar equation: SNR falls with R⁴ and rises with RCS. Pd is a logistic curve around the detection threshold. | Large targets are solid. A small drone is detected intermittently and its track coasts. |
| **Radar horizon** | 4/3-earth line of sight: d = 4.12 (√hₐ + √hₜ) km, with heights in metres. No primary echo and no IFF beyond it. | A low-level unknown at 300 ft **pops up** at about 55 km, with little warning. |
| **MTI blind speed** | MTI removes echoes with near-zero Doppler (ground clutter). Targets with \|radial speed\| < 8 m/s get Pd × 0.1. | A target crossing the beam fades for a moment, and its track coasts. |
| **Ground clutter** | MTI residue: about 3 false plots per scan within 8 km, plus thermal false alarms anywhere. | Occasional dots near the centre, but no false tracks (see §5). |
| **IFF / SSR** | 97 % reply probability. Mode 3/A code, Mode C altitude in 100 ft steps, and Mode 5 for friendly military. | Identity, flight level and squawk in the data block. |

The hand-built scenario (`Scenario.cpp`) exercises every feature: civil
traffic, a friendly fighter in a hard turn, a friendly aircraft in an
orbit, a 7700 emergency, a silent low-level pop-up, a helicopter and a
drone. Random inbound civil traffic keeps the picture busy.

### Radar settings and faults

The operator chooses Operate or Standby, the antenna speed and the
instrumented range from the values the sensor offers. They are not free
numbers, because a real radar has a fixed set of modes. Each one has a cost
as well as a benefit, so the choice means something:

| Setting | Effect in the model |
|---|---|
| Antenna 10 / 15 / 20 / 30 rpm | Faster updates, but fewer pulses on each target: SNR changes by 10·log₁₀(period / 4 s). The tracker's scan period follows. |
| Range 20 / 40 / 60 / 81 NM | A shorter range allows a higher pulse rate: SNR + 10·log₁₀(81 NM / range). Nothing is detected beyond it, and the scope draws the limit. |
| Standby | The antenna turns, the transmitter is off, nothing is detected. |

Four units have a health: antenna, transmitter, receiver and signal
processor. A failed unit stops all detection; a failed antenna also stops
turning. A degraded unit costs performance instead (6 dB for the transmitter
or receiver, three times the bearing error for the antenna, four times the
false alarms for the signal processor). Faults never happen at random,
because that would make runs and tests unrepeatable. An instructor or a
tester injects them from the Radar panel or with `--fault`.

With the default settings and no faults the simulator makes exactly the
same random draws as before these features existed, so `radar_eval` gives
the same figures.

## 5. Tracker

I chose it to be simple and easy to explain. Every rule fits in one
sentence:

- **Association**: greedy global nearest neighbour inside a gate.
  Confirmed tracks pick first, so a track started by clutter cannot steal
  a real track's plot.
- **Gates**: a single-plot track uses the maximum target speed × dt. A
  confirmed track uses a base gate plus ½·a·dt² for a 3 g manoeuvre, so
  the gate grows while a track coasts.
- **Filter**: alpha-beta. The first updates use "expanding memory" gains,
  which equal a least-squares fit over the first k plots, so new tracks
  settle in a few scans.
- **Manoeuvre detection**: the expected measurement error grows with range,
  because bearing error turns into cross-range error. A residual larger
  than 4σ (minimum 300 m) is suspicious. **Two in a row** switch the
  filter to high gains for three updates. A single outlier is treated as
  clutter, not a turn. This is a light, explainable stand-in for an IMM
  filter.
- **Confirmation**: 3 plots, or **5 inside the 10 km clutter zone**, a
  simplified clutter map. Tentative tracks are never shown to the
  operator.
- **Coasting and deletion**: a track coasts after 1.5 missed scans and is
  dropped after 4.5.
- **Display**: tracks are extrapolated to the current time, so symbols move
  smoothly instead of jumping once per revolution.

### Measured, not guessed

`radar_eval` (20 seeds × 10 min, observable targets only) drove each
tuning decision:

| Change | Coverage | Position RMS | False tracks | Track breaks / target-h |
|---|---|---|---|---|
| Baseline, ideal radar | 99.8 % | 184 m | 0.15 % | — |
| + horizon, MTI, ground clutter | 99.5 % | 192 m | **3.17 %** | — |
| + 5-hit confirmation in clutter zone | 99.5 % | 193 m | 0.33 % | 0.86 |
| + manoeuvre detection (1 large residual) | 99.3 % | 193 m | 0.42 % | 0.72 |
| **+ requires 2 large residuals (current)** | **99.5 %** | **182 m** | **0.15 %** | **0.55** |

Two lessons from this table that are worth discussing: adding realism
made the false-track rate twenty times worse, and the first version of
manoeuvre detection was fooled by single clutter plots.

## 6. HMI decisions

- **North-up PPI with afterglow.** This is the convention operators
  already know. Raw plots fade over one revolution, so the operator can
  see the sensor working without the scope filling with clutter.
- **MIL-STD-2525-style frames.** Half circle = friend, half diamond =
  hostile, half square = neutral, quatrefoil = unknown. The shape carries
  the identity, so it still reads for colour-blind users or on a
  monochrome screen.
- **Alert life cycle.** Raised → *pulsing* → acknowledged → *steady thin
  ring, listed as "acknowledged"* → removed when the condition clears. If
  the condition returns, it raises a *new* alert. Alerts that pulse
  forever cause alarm fatigue, and alerts that vanish when acknowledged
  hide a problem that is still there.
- **No alert disappears unseen.** If a track is dropped before its alert is
  acknowledged, the alert stays in the status bar as "TRACK LOST" until the
  operator acknowledges it (Ack all). The cost is that a short-lived false
  track can also leave an alert to acknowledge. A changed emergency code
  (7600, then 7700) is a new alert, even if the first was acknowledged.
  Alerts keep pulsing while the picture is frozen.
- **Radar alarms follow the same life cycle.** A degraded or failed unit
  raises an alarm. It is listed before the track alerts, because no track
  can be trusted while the radar is not working, and the unit's line in the
  status block on the scope blinks until it is acknowledged. A new alarm
  also brings the Radar panel to the front. If the unit recovers before
  anyone acknowledged the alarm, the alarm stays, marked "recovered", so a
  short outage is not missed. A worse fault (degraded, then failed) is a
  new alarm. **Ack all** acknowledges radar alarms too; the Radar panel has
  its own Acknowledge button for them alone.
- **Alerts both on the object and in the list**: a ring on the scope, bold
  rows in the table, and the status bar list. Red means an emergency,
  orange means a zone violation.
- **Data blocks do not cover each other.** `LabelLayout` places them one by
  one, in the first free position around the symbol: first the selected
  track, then tracks with alerts, then the rest. A block keeps its position
  for as long as it is free, because text that jumps around is harder to
  read than text in an unusual place. A moved block gets a connector line.
  I chose a greedy method because it is predictable and cheap. It gives no
  guarantee in extreme density, where some overlap can remain.
- **A log for the picture and a record for one track.** The status bar
  shows what is wrong now. The log answers "what happened, and when?".
  `EventLog` compares the tracks and alerts with the previous step, so the
  tracker and the alert rules do not know it exists. Every track is recorded
  from its first appearance, not from the moment it is selected, because
  the interesting part is often what came before. A missed scan is routine
  for a weak target, so coasting appears only in that track's record. In the
  event list it buried the alerts. The log is kept in memory with fixed
  limits (2000 events, about 2 hours per track, the last 100 lost tracks).
- **Recording is always on.** Nobody knows in advance when something worth
  replaying will happen, so the live sensor data of the last 4 hours is
  always kept. **Recording** saves it, replays it, or opens a saved file.
  What is stored is the sensor's output: the plots, and the sensor's settings
  and health each time they change. Tracks, alerts and the log are not
  stored. The replay computes them again with the same tracker, so a
  recording also tests a new tracker on old data. Run with the same time
  steps, the replay gives exactly the same tracks (a unit test checks this);
  with the steps of a different frame rate, only the grouping of plots into
  sweeps can differ. Jumping back in a replay computes the picture again
  from the start. The
  operator's identity changes and acknowledgements are not recorded, so a
  replay shows the automatic identities.
- **The live picture waits during a replay.** The engine keeps two
  pipelines, live and replay, and only one runs. Going back to live
  continues exactly where it stopped. A real radar would keep running, and
  its alarms would have to reach the operator during a replay; with a
  simulator, waiting is simpler and loses nothing.
- **Fixed range scales (5–80 NM) instead of free zoom.** Ring spacing stays
  round and predictable, as on real consoles.
- **Dark theme with low-saturation grid.** Operators watch the scope for
  long periods, often in dim rooms. Bright colour is kept for identity,
  alerts and the selection.
- **Ground-truth overlay** (Truth button) is a developer and evaluation
  tool. It would be removed or locked in an operational build.

### Rendering performance

- The scope face, rings and bearing scale never change between frames. They
  are drawn once into a cached `QPixmap` and redrawn only on resize or
  range change, so each frame draws only the dynamic content.
- Fonts are created once, not per track per frame.
- The track list refreshes at **4 Hz** instead of 60 Hz, from lightweight
  row snapshots rather than copies of full tracks. Operators read a list,
  they do not watch it. A trailing refresh makes sure the list never stays
  stale when updates stop, for example on freeze.
- The pixel ↔ world arithmetic lives in a small `ScopeProjection` class
  with its own unit tests.

## 7. What I deliberately left out, and why

| Left out | Reason |
|---|---|
| **Real data feeds** (ASTERIX CAT-048/062, ADS-B) | Each is a protocol project of its own, and a public internet feed would make the demo depend on someone else's service. I put the effort into the `ISensorSource` interface instead. |
| **Maps, coastlines, airways** | They need a geodetic model, map data and its licensing, and projection code. Useful, but they do not change the core interaction. |
| **3D radar or height finding** | Altitude from Mode C is how 2D surveillance radars actually work, and it keeps the "unknown altitude" case honest. |
| **Kalman / IMM / JPDA / MHT** | Better in dense or heavily manoeuvring traffic, but much harder to explain and to tune in the time available. The tracker is isolated behind its own class, and `radar_eval` provides the baseline a replacement must beat. |
| **Terrain masking, multipath, weather clutter, ECM** | Each one is a further realism layer. The horizon, MTI and clutter models already demonstrate the pattern of adding a physical effect, testing it, and measuring its effect on the tracker. |
| **Multi-sensor fusion, data links (Link 16)** | Out of scope for a single-radar display. |
| **Engagement, weapons or threat evaluation** | This is a surveillance display. Threat evaluation and weapon assignment is a separate, safety-critical system. |
| **Raw video (A-scope, B-scan)** | The operator works from plots and tracks. Signal processing is a separate layer. |
| **Operator-movable data blocks** | Automatic placement handles the traffic in this scenario. Manual placement needs rules for when an operator's choice gives way to the automatic one. |
| **Localisation, user accounts, a database** | Not needed to show the core of the product. The log itself is not saved: a saved recording produces it again when replayed. |
| **Random or scripted equipment failures** | Faults are injected by hand, so every run stays repeatable. A scenario file with timed faults would be the next step for training. |
| **Bit-exact determinism across compilers** | `std::normal_distribution` differs between standard libraries. Runs are reproducible on one toolchain, which is enough for tests. |

## 8. Engineering practices

- **Layering**: core (pure C++) → engine (timing, single point of
  mutation) → views (painting). Dependencies point one way only.
- **Tests**: 63 core GoogleTest cases cover geometry and bearing
  wrap-around, the simulator (Pd, rotation timing, IFF, determinism), the
  radar physics (horizon, MTI notch, ground clutter), the tracker
  (confirmation, clutter zone, coasting, recovery, track separation, a
  hard turn with a missed scan, identity override), the alert life cycle, the event log,
  the radar settings, faults and alarms, recording (the file format, damaged
  files, and replay giving the same tracks), and an end-to-end
  simulator-to-tracker test. Sixteen more tests cover the display
  arithmetic, label placement, text formatting and command line validation.
  Twelve widget tests check that alerts pulse on a frozen scope, that the
  log pages follow the log, the radar panel, and saving, replaying and
  leaving a recording; a headless smoke test starts the full GUI.
- **Two compilers in CI**: Linux/GCC with `-Wall -Wextra -Wpedantic
  -Wconversion … -Werror`, and Windows/MSVC in **Debug** with `/W4 /WX`. The MSVC job is
  there because of a real bug, described in §9. CI also runs
  `radar_eval` and keeps a smoke-test screenshot.
- **Code style**: `.clang-format` and `.editorconfig`. Units appear in
  names (`range_m`, `bearing_deg`). Comments explain *why*, not *what*.
- **Reproducibility**: `--seed` gives the same scenario every time, and
  `--screenshot` renders deterministic images. Every image in this
  document was produced that way.

## 9. How AI was used

AI (Anthropic's Claude) was used throughout, as the rules allow:

- **Decisions**: I chose the radar type, the user, the data source and the
  stack after discussing the options with the AI. Later I also decided
  which weaknesses to fix (realism, operator workflow, performance,
  testability). These decisions are mine, and I can defend them.
- **Code**: the AI wrote first drafts of the core, the GUI, the tests and
  the CI. I directed the work, and I reviewed, built, ran and questioned
  the results.
- **Verification**: AI output was never accepted on trust. Every change
  was built with warnings as errors (GCC; later also MSVC), unit tested, checked visually using
  the headless screenshot mode, and measured with `radar_eval`.
  Measurement caught several problems: a display drawing stale positions
  (≈ 480 m error), the jump in false tracks once clutter was added, and a
  manoeuvre detector that clutter could fool.
- **What only testing on my own machine found**: when I built the project
  in Visual Studio, 1 test failed and 15 were skipped. The cause was
  `std::poisson_distribution` being created with a mean of 0. The C++
  standard does not allow that, GCC silently accepted it, and MSVC's
  debug STL stopped on it. AI-generated code that passes on one toolchain
  is not proof of correctness, which is why CI now builds with MSVC as
  well.
- **Target classification**: the AI wrote the dataset generator, the
  training script and the C++ integration. It also proposed running the
  forest natively instead of adding ONNX Runtime; I agreed after weighing
  the dependency cost. The checks are not the AI's word: a C++ test compares
  the application's predictions with scikit-learn's on 120 reference rows,
  the ONNX export is checked with ONNX Runtime, and the data is split by
  scenario so test scenarios are never seen in training. The model is
  trained on simulated data only, and the documents say so.
- **Documentation**: the AI drafted this brief and the README from the
  decisions above. I edited them.

AI made it possible to cover a full sensor → tracker → alerts → display
chain in the time available. My role was choosing the scope, setting the
constraints, and refusing to trust anything that had not been measured.

## 10. Future directions

1. **An ASTERIX CAT-048 receiver** as a second `ISensorSource`, receiving
   UDP on its own thread.
2. **Replay of real data**: a recording format for an ASTERIX feed, so the
   same replay serves incident analysis and regression tests on real data.
3. **A better tracker**: a Kalman filter with range-dependent measurement
   noise, then IMM and Hungarian or JPDA association, each one measured
   against the current `radar_eval` table.
4. **Geographic display**: WGS-84 site position, coastlines and airspace,
   and an off-centre (panned) scope. Terrain masking would build on the
   same elevation data.
5. **Operator-movable data blocks**, and label placement that also avoids
   velocity leaders.
6. **More operator workflow**: polygon zones, track notes, and saving
   the log to a file.
7. **Scale**: profile with 1000+ tracks and move to `QOpenGLWidget` if
   needed.
8. **Target classification on real data**: the classifier is trained and
   tested on simulated data only. Real recordings with ADS-B truth would be
   the first step. See [CLASSIFICATION.md](CLASSIFICATION.md#8-future-work).

## Screenshots

**Overview, 80 NM.** A 7700 emergency (red) and an unknown drone inside the
20 NM alert ring (orange) raise alerts. Both pulse until they are
acknowledged.

![Overview](img/overview.png)

**Following one track, 40 NM.** Track 0012, a silent fast mover, is selected.
The log page shows every radar update since it popped up at 00:04:01, and
its closest range so far.

![Track log](img/track-log.png)

**Crowded centre, 80 NM, after 10 minutes.** Five aircraft are close to the
radar. The emergency (0010) and the drone (0011) keep the default position,
and the other three data blocks have moved aside.

![Label placement](img/label-placement.png)

**Selected friendly fighter, 40 NM.** The curved trail shows the hard turn,
tracked without a break. The details panel shows the identity from IFF,
the Mode C altitude and the update count.

![Selected fighter](img/selected-fighter.png)

**Alerts acknowledged.** Both alerts are still listed in the status bar as
"2 acknowledged" and still have rings on the scope, but the rings are thin
and steady. The details panel for the drone says "acknowledged".

![Alerts acknowledged](img/alerts-acknowledged.png)

**Transmitter failed.** The radar status in the top right says NO RADAR
DATA, the alarm is the first item in the status bar, and the Radar panel has
come to the front. The fault has just happened: the tracks will coast, and
are dropped after 4.5 scans without a plot.

![Transmitter failed](img/transmitter-failed.png)

**Replay.** The same pop-up as below, replayed from a saved recording at
00:04:06. The replay bar shows the position in the recording, and the log
is computed again from the recorded plots.

![Replay](img/replay.png)

**Low-level pop-up, 40 NM, truth overlay on.** Track 0012, a silent target
at 300 ft, appears only at about 28 NM (52 km) because it was below the
radar horizon until then. Its short trail shows how recently it appeared.

![Low-level pop-up](img/popup-low-level.png)
