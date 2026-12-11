# Target classification

> **Everything here is simulation-based.** The model is trained and tested
> only on data from this project's own radar simulator and tracker. It has
> **not been validated on real radar data**, and its figures say nothing
> about how it would do on a real radar. It shows the method and the
> integration, not a fielded capability.

The display labels each track as **Aircraft**, **Helicopter**, **UAV** or
**Unknown**. The label comes from a random forest trained in Python. The C++
application runs the same forest natively. Classification is optional: if
the model is missing or damaged, the radar works exactly as before and
reports why classification is off.

![A UAV track selected](img/classification.png)

## 1. How it works

```
Simulator ─► Tracker ─► FeatureExtractor ─► ClassificationService ─► RadarEngine ─► views
  (plots       (tracks)   (9 features per     (worker thread:          (latest class
  with RCS)               track, last 10       RandomForest +           per track)
                          updates)             TrackClassifier)
```

1. **RCS measurement.** Each plot carries a radar cross-section estimate. The
   simulator derives it from the echo's SNR and range through the radar
   equation, as a real radar's processor would (`Simulator::rcsEstimate_dbsm`),
   and the echo fluctuates from scan to scan. The tracker keeps the latest
   value on the track.
2. **Features** (`core/TrackFeatures`). For every displayed track, the
   `FeatureExtractor` keeps the last 10 measurements. Once it has at least 4,
   each new measurement yields a feature vector:

   | Feature | Meaning |
   |---|---|
   | `speed_mps` | ground speed (tracker estimate) |
   | `speed_std_mps` | spread of the speed over the window |
   | `accel_max_mps2` | largest change of velocity between updates |
   | `turn_rate_dps` | mean absolute turn rate |
   | `altitude_ft` | Mode C altitude (0 if unknown) |
   | `altitude_known` | 1 if Mode C is present |
   | `rcs_mean_dbsm` | mean measured RCS |
   | `rcs_std_db` | RCS fluctuation over the window |
   | `updates` | measurements in the window |

   Training data and the application use **the same C++ code** for this, so
   the features cannot drift apart between training and use.
3. **Prediction** (`core/RandomForest`). The forest gives a probability for
   each of Aircraft, Helicopter and UAV.
4. **Smoothing and Unknown** (`core/TrackClassifier`). A single prediction is
   noisy, so the probabilities are averaged over the track's updates. The
   reported class changes only on repeated evidence:
   - Unknown → a class: the class reaches the threshold (54 %) twice in a row;
   - a class → another: the other class leads by 15 points, 3 times in a row;
   - a class → Unknown: it falls 10 points below the threshold twice in a row.

   Below the threshold the answer is **Unknown**, with the best guess kept for
   the details panel. The threshold is stored in the model file.
5. **Off the GUI thread** (`app/ClassificationService`). The engine sends the
   changed tracks' features to a worker thread after each step and goes on.
   The results come back through the event loop, in order. Each pipeline
   (live, replay) is a separate session, so a replay is classified from
   scratch, and results from a finished pipeline are dropped.

### On the display

| Where | What |
|---|---|
| Track list | **Class** column: `UAV 87 %`, `Unknown` (in the alert colour), `…` while the track has too few updates, `n/a` without a model. Sortable. |
| Details panel | `UAV — confidence 87 % (high)`; for Unknown, the best guess and the threshold; the measured RCS in m² and dBsm. |
| Scope | One letter after the track number in the data block: `0011 U`. The same letter sits inside the identity frame. A, H, U, or ? for Unknown. |
| Log | `Class UAV (99 %)` when a track's class changes. |
| Radar panel | Classifier status: model, tree count and threshold, or the reason it is off. |

The percentage is the model's averaged probability for the class. "High"
means at least 80 %, "medium" means between the threshold and 80 %. Below
the threshold the track is Unknown. The letter is placed after the track
number rather than as a new symbol, so the identity frame keeps its meaning
and the scope does not get busier.

## 2. Dataset

`tools/radar_dataset` (C++, built with the project) writes the data:

```
radar_dataset 1 100 > dataset.csv     # seeds 1..100, 12 simulated minutes each
```

Each seed is one scenario with 15 targets. The class is drawn first, so the
classes are roughly balanced. Then a kind of that class is drawn, and its
parameters are drawn from wide ranges that **overlap on purpose**:

| Kind | Class | Speed m/s | Altitude ft | RCS m² | Transponder |
|---|---|---|---|---|---|
| Airliner | Aircraft | 170–250 | 15 000–40 000 | 10–100 | 95 % |
| Business jet | Aircraft | 140–240 | 8 000–45 000 | 2–10 | 95 % |
| Fighter | Aircraft | 180–450 | 500–35 000 | 1–5 | 70 % |
| Light aircraft | Aircraft | 40–85 | 1 000–9 000 | 1–5 | 80 % |
| Helicopter | Helicopter | 15–80 | 200–5 000 | 2–20 | 85 % |
| Small drone | UAV | 10–40 | 150–2 000 | 0.005–0.2 | 5 % |
| Large drone | UAV | 35–100 | 3 000–25 000 | 0.3–3 | 50 % |

A light aircraft flies as slowly as a fast helicopter. A large drone looks
as big on radar as a small aircraft. Many helicopters and drones have no
altitude. Turns are random. The simulator and tracker then run as they do in
the application, with noise, missed detections, clutter and false alarms.
Each track is labelled with the nearest true target within 1.5 km. Ambiguous
matches (a second target within 3 km) are skipped. One row is written every
3rd update.

The dataset generated for the shipped model has 53 978 rows: Aircraft
22 089, Helicopter 19 550, UAV 12 339. UAVs give fewer rows because small
drones are often not detected at all.

**No leakage.** `ml/train.py` splits by **scenario**, not by row: seeds 1–60
train, 61–80 validation (used only for the threshold), 81–100 test. A track,
and every row from it, is in exactly one split.

## 3. Training and algorithm

```
python -m venv .venv && .venv\Scripts\activate     # Linux: source .venv/bin/activate
pip install -r ml/requirements.txt
python ml/train.py dataset.csv
```

The model is scikit-learn's `RandomForestClassifier` with 40 trees,
`max_depth=10`, `min_samples_leaf=10`, `class_weight='balanced'` and
`random_state=2026`. A random forest suits the problem: few tabular features
on very different scales, no need for normalisation, probabilities out of the
box, and a model small enough to read and run without a library.

The Unknown threshold is the lowest probability (from 0.40 up) at which the
accepted validation answers are right at least 98 % of the time. That gives
**0.54**.

`train.py` writes:

| File | Content |
|---|---|
| `models/target_classifier.forest` | the model in a small text format, for the C++ application (418 KB) |
| `models/target_classifier.onnx` | the same model in ONNX (677 KB), via skl2onnx |
| `ml/model_report.md`, `ml/metrics.json` | the figures below |
| `tests/data/classifier_reference.csv` | 120 test rows with scikit-learn's probabilities, for the C++ test |

Before writing, it checks both exports: the text forest, evaluated by an
independent Python reader, differs from scikit-learn by at most 4.4e-16, and
ONNX Runtime by at most 1.8e-07 (ONNX computes in 32-bit floats).

## 4. Performance (simulated test scenarios 81–100)

Per row, one prediction, always answering: **accuracy 0.955**.

| Class | Precision | Recall | F1 |
|---|---|---|---|
| Aircraft | 0.975 | 0.945 | 0.960 |
| Helicopter | 0.978 | 0.958 | 0.968 |
| UAV | 0.886 | 0.967 | 0.925 |
| Macro average | 0.946 | 0.957 | 0.951 |

| True \ Predicted | Aircraft | Helicopter | UAV |
|---|---|---|---|
| Aircraft | 4001 | 64 | 169 |
| Helicopter | 50 | 4004 | 125 |
| UAV | 53 | 25 | 2281 |

With the 0.54 threshold: 98.0 % of the rows are answered, and 96.2 % of
those are right (macro P/R/F1 0.954 / 0.964 / 0.958). The rest are Unknown.
The full tables are in [ml/model_report.md](../ml/model_report.md).

As the application runs it, with smoothing and hysteresis, on whole tracks
(`radar_dataset 81 100 12 models/target_classifier.forest`, every displayed
track sampled every 30 s):

| True \ Reported | Aircraft | Helicopter | UAV | Unknown |
|---|---|---|---|---|
| Aircraft | 1707 | 21 | 71 | 47 |
| Helicopter | 8 | 1734 | 43 | 17 |
| UAV | 23 | 7 | 1067 | 25 |

98.1 % answered, 96.3 % of those right. 112 further samples were tracks too
new to classify.

The most important features are mean RCS (0.28), speed (0.26), altitude
(0.22) and RCS fluctuation (0.16). The most common error is an aircraft
called UAV: slow, small, low light aircraft without a transponder overlap
large drones by construction.

## 5. C++ / Qt integration

**Choice: run the forest natively, keep ONNX as the exchange format.**
ONNX Runtime was the first option. It works, but for this model it costs
more than it gives:

| | ONNX Runtime in C++ | Native forest (chosen) |
|---|---|---|
| New dependency | a ~21 MB DLL on Windows (1.32), and a package for each CI image | none |
| Code to run 40 trees | the runtime | ~220 lines (`core/RandomForest`) |
| Builds on the existing Linux and Windows CI | needs setup on both | unchanged |
| Exactness | float32 | same results as scikit-learn (tested to 1e-9) |
| Other model types later | yes | no: a neural network would need ONNX Runtime |

The ONNX file is still exported and checked with ONNX Runtime in Python, so
switching to ONNX Runtime later means adding one other
implementation of the predictor behind `ClassificationService`. Nothing else
changes.

**Modules.** Loading and prediction are separate:

| Code | Role | Qt? |
|---|---|---|
| `core/TrackFeatures` | features from a track's measurements | no |
| `core/RandomForest` | reads and validates the model file; predicts | no |
| `core/TrackClassifier` | smoothing, hysteresis, Unknown; checks the model fits | no |
| `app/ClassificationService` | `load()` from a file or a Qt resource; worker thread | yes |
| `RadarEngine` | feeds the service; keeps the latest class per track | yes |

**Loading and errors.** `RandomForest::read` rejects a wrong header or
version, a missing `end`, children that loop or point out of range, unknown
features, non-finite thresholds and leaf probabilities that do not sum to 1,
with the line number. `TrackClassifier::checkModel` then checks that the
features and classes are exactly the ones this program computes. On any
failure the application logs a warning, shows `n/a` in the list and the
reason in the Radar panel, and runs on without classification.

**Threading.** Prediction runs on a low-priority worker thread. The GUI
thread only copies 9 numbers per updated track into a queued call. The
engine never waits for the worker, except in `fastForward()` (tests and
headless rendering, where simulated time runs far ahead of the wall clock).
The worker owns all classifier state, so there is no locking.

**Distribution.** The model is embedded in the executable as a Qt resource
(`:/models/target_classifier.forest`), so there is nothing extra to install
or to lose. `radar_gui --model FILE` loads another file instead. The
application needs no Python, no ONNX Runtime and no new libraries. Python
and its packages (`ml/requirements.txt`) are needed only to retrain.

## 6. Tests

| Test | Checks |
|---|---|
| `RandomForest.TrainedModelLoadsAndFitsThisProgram` | the shipped model loads and matches the feature and class names |
| `RandomForest.GivesTheSameProbabilitiesAsScikitLearn` | 120 reference rows, within 1e-9 |
| `RandomForest.RejectsDamagedModels` | nine kinds of broken file, and a valid file for another program |
| `TrackFeatures.*` (3) | feature values on known paths; the 4-update minimum, the 10-update window, removal |
| `TrackClassifier.*` (5) | two confident updates needed; no flicker; Unknown below the threshold; back to Unknown when evidence goes; tracks independent; the default scenario through the real simulator and tracker |
| `Classification.ResultsReachTheListTheDetailsTheScopeAndTheLog` | list text and percentage match the engine; details show class, confidence and RCS; a log entry exists |
| `Classification.UnsureModelShowsUnknownClearly` | a valid but unsure model gives Unknown and a best guess |
| `Classification.MissingModelLeavesTheRadarWorking` | no model: `n/a`, tracks and alerts as usual |
| `Classification.DamagedModelIsRefused` | a broken file is refused and the radar runs |
| `Classification.ReplayIsClassifiedAgain` | replay gets its own classification |

All the existing simulator, tracker, alert, recording and widget tests still
pass, and `radar_eval` gives the same tracker figures as before this feature.

## 7. Limitations

- **Simulated data only.** The classes, their parameter ranges and the radar
  are this project's own models. The high scores mostly measure how well the
  forest learns the generator's rules.
- **Built-in assumptions help the model.** Helicopters are given a stronger
  echo fluctuation (4 dB, rotor modulation) than other targets. That is a
  plausible but untested assumption, and it makes helicopters easy here.
  Real rotor and propeller signatures need micro-Doppler, which this radar
  model does not have.
- **The RCS estimate is circular.** The simulator computes it from its own
  radar equation, with no aspect dependence, multipath or calibration error.
  With a degraded transmitter or receiver, the estimate is biased low, and
  the classifier is not told about it.
- **Simulated targets fly at constant altitude.** Climb rate is therefore not
  a feature.
- **False tracks are classified too**, usually as UAV or Unknown.
- **Per-row metrics** exclude the smoothing. The track-level table above
  includes it, but on the same simulated scenarios.
- The classes are coarse. A fighter and an airliner are both Aircraft, and
  birds and ground vehicles are not modelled.

## 8. Future work

1. Train and validate on recorded real radar data, with labels from ADS-B or
   other truth. Report the results per range band and per target size.
2. Add features a real radar provides: micro-Doppler or jet engine
   modulation, climb rate, RCS versus aspect.
3. Calibrate the probabilities (isotonic or Platt) on real data, so that
   "87 %" means right 87 % of the time.
4. Tell the classifier about degraded sensor health, or turn it off then.
5. Move to ONNX Runtime if a model type other than trees is needed.
6. Let the operator confirm or override the class, and record it, which also
   collects labels for retraining.
