"""Train, evaluate and export the radar target classifier.

THE DATA IS SIMULATED. It comes from tools/radar_dataset, which runs the
project's own radar simulator and tracker. Nothing here has been validated
on real radar data.

    python ml/train.py dataset.csv

Writes:
    models/target_classifier.forest   the model for the C++ application
    models/target_classifier.onnx     the same model in ONNX format
    ml/model_report.md                metrics, confusion matrices, threshold
    tests/data/classifier_reference.csv  inputs and expected outputs for the C++ test
"""

import csv
import json
import sys
from pathlib import Path

import numpy as np
from sklearn.ensemble import RandomForestClassifier
from sklearn.metrics import (accuracy_score, confusion_matrix,
                             precision_recall_fscore_support)

ROOT = Path(__file__).resolve().parent.parent
CLASSES = ["Aircraft", "Helicopter", "UAV"]  # the order the C++ code expects

# Scenarios (seeds) never shared between the splits: rows of one scenario,
# and of one track, are strongly correlated.
TRAIN_SEEDS = range(1, 61)
VALIDATION_SEEDS = range(61, 81)  # only for choosing the unknown threshold
TEST_SEEDS = range(81, 101)

# Accept a class only if, on the validation scenarios, the accepted answers
# are at least this often right. Everything below the threshold is Unknown.
TARGET_ACCEPTED_ACCURACY = 0.98

MODEL_PARAMS = dict(n_estimators=40, max_depth=10, min_samples_leaf=10,
                    class_weight="balanced", random_state=2026, n_jobs=-1)


def load(path):
    with open(path, newline="") as f:
        rows = list(csv.DictReader(f))
    features = [k for k in rows[0].keys() if k not in ("seed", "track", "kind", "label")]
    seeds = np.array([int(r["seed"]) for r in rows])
    X = np.array([[float(r[k]) for k in features] for r in rows])
    y = np.array([CLASSES.index(r["label"]) for r in rows])
    return features, seeds, X, y


def metrics_table(y_true, y_pred, labels, names):
    p, r, f, n = precision_recall_fscore_support(y_true, y_pred, labels=labels, zero_division=0)
    lines = ["| Class | Precision | Recall | F1 | Rows |", "|---|---|---|---|---|"]
    for i, name in enumerate(names):
        lines.append(f"| {name} | {p[i]:.3f} | {r[i]:.3f} | {f[i]:.3f} | {n[i]} |")
    mp, mr, mf, _ = precision_recall_fscore_support(y_true, y_pred, labels=labels,
                                                    average="macro", zero_division=0)
    lines.append(f"| **Macro average** | {mp:.3f} | {mr:.3f} | {mf:.3f} | {len(y_true)} |")
    return lines, dict(precision=mp, recall=mr, f1=mf)


def matrix_table(y_true, y_pred, row_names, col_names, labels):
    m = confusion_matrix(y_true, y_pred, labels=labels)
    lines = ["| True \\ Predicted | " + " | ".join(col_names) + " |",
             "|---|" + "---|" * len(col_names)]
    for i, name in enumerate(row_names):
        lines.append(f"| {name} | " + " | ".join(str(v) for v in m[i]) + " |")
    return lines, m


def choose_threshold(proba, y):
    best = proba.max(axis=1)
    right = proba.argmax(axis=1) == y
    for t in np.arange(0.40, 0.96, 0.01):
        accepted = best >= t
        if accepted.sum() > 0 and right[accepted].mean() >= TARGET_ACCEPTED_ACCURACY:
            return round(float(t), 2)
    return 0.95


def export_forest(model, features, threshold, path):
    lines = ["radar-forest,1",
             "# Random forest for radar target classification. Trained on SIMULATED data by ml/train.py.",
             "# Split node: feature index, threshold, left child, right child (x <= threshold goes left).",
             "# Leaf: L, then one probability per class.",
             "features," + ",".join(features),
             "classes," + ",".join(CLASSES),
             f"unknown_threshold,{threshold!r}"]
    for est in model.estimators_:
        tree = est.tree_
        lines.append(f"tree,{tree.node_count}")
        for i in range(tree.node_count):
            if tree.children_left[i] == -1:
                v = tree.value[i][0]
                p = v / v.sum()
                lines.append("L," + ",".join(repr(float(x)) for x in p))
            else:
                lines.append(f"{tree.feature[i]},{float(tree.threshold[i])!r},"
                             f"{tree.children_left[i]},{tree.children_right[i]}")
    lines.append("end")
    path.write_text("\n".join(lines) + "\n")


def predict_forest_file(path, X):
    """The C++ algorithm, in Python: proves the exported file means what we think."""
    trees = []
    with open(path) as f:
        lines = [l.strip() for l in f if l.strip() and not l.startswith("#")]
    i = 4  # after the header, features, classes and threshold
    while lines[i] != "end":
        n = int(lines[i].split(",")[1])
        trees.append([l.split(",") for l in lines[i + 1:i + 1 + n]])
        i += 1 + n
    out = np.zeros((len(X), len(CLASSES)))
    for r, x in enumerate(X.astype(np.float32).astype(np.float64)):
        for nodes in trees:
            k = 0
            while nodes[k][0] != "L":
                feat, thr, left, right = nodes[k]
                k = int(left) if x[int(feat)] <= float(thr) else int(right)
            out[r] += [float(p) for p in nodes[k][1:]]
    return out / len(trees)


def export_onnx(model, n_features, path):
    from skl2onnx import convert_sklearn
    from skl2onnx.common.data_types import FloatTensorType
    onx = convert_sklearn(model, initial_types=[("features", FloatTensorType([None, n_features]))],
                          options={id(model): {"zipmap": False}}, target_opset=17)
    path.write_bytes(onx.SerializeToString())


def onnx_probabilities(path, X):
    import onnxruntime as ort
    session = ort.InferenceSession(str(path), providers=["CPUExecutionProvider"])
    _, proba = session.run(None, {"features": X.astype(np.float32)})
    return proba


def main():
    dataset = Path(sys.argv[1] if len(sys.argv) > 1 else "dataset.csv")
    features, seeds, X, y = load(dataset)
    split = {name: np.isin(seeds, list(s)) for name, s in
             (("train", TRAIN_SEEDS), ("validation", VALIDATION_SEEDS), ("test", TEST_SEEDS))}

    model = RandomForestClassifier(**MODEL_PARAMS)
    model.fit(X[split["train"]], y[split["train"]])

    threshold = choose_threshold(model.predict_proba(X[split["validation"]]), y[split["validation"]])

    Xt, yt = X[split["test"]], y[split["test"]]
    proba = model.predict_proba(Xt)
    pred = proba.argmax(axis=1)
    accuracy = accuracy_score(yt, pred)
    table, macro = metrics_table(yt, pred, [0, 1, 2], CLASSES)
    matrix, m = matrix_table(yt, pred, CLASSES, CLASSES, [0, 1, 2])

    # With the Unknown answer: below the threshold the prediction is withheld.
    pred_u = np.where(proba.max(axis=1) >= threshold, pred, 3)
    accepted = pred_u != 3
    accepted_accuracy = float((pred_u[accepted] == yt[accepted]).mean())
    matrix_u, _ = matrix_table(yt, pred_u, CLASSES, CLASSES + ["Unknown"], [0, 1, 2, 3])
    table_u, _ = metrics_table(yt[accepted], pred_u[accepted], [0, 1, 2], CLASSES)

    out_models = ROOT / "models"
    out_models.mkdir(exist_ok=True)
    forest_path = out_models / "target_classifier.forest"
    onnx_path = out_models / "target_classifier.onnx"
    export_forest(model, features, threshold, forest_path)
    export_onnx(model, len(features), onnx_path)

    # The three implementations must agree.
    diff_forest = float(np.abs(predict_forest_file(forest_path, Xt[:2000]) - proba[:2000]).max())
    diff_onnx = float(np.abs(onnx_probabilities(onnx_path, Xt) - proba).max())
    if diff_forest > 1e-9 or diff_onnx > 1e-4:
        sys.exit(f"export mismatch: forest file {diff_forest}, onnx {diff_onnx}")

    # Reference cases for the C++ unit test: the first rows of each class.
    ref_rows = np.concatenate([np.where(yt == c)[0][:40] for c in range(3)])
    ref_path = ROOT / "tests" / "data" / "classifier_reference.csv"
    ref_path.parent.mkdir(parents=True, exist_ok=True)
    with open(ref_path, "w", newline="") as f:
        w = csv.writer(f, lineterminator="\n")
        w.writerow(features + ["p_" + c for c in CLASSES])
        for r in ref_rows:
            w.writerow([repr(float(v)) for v in Xt[r]] + [repr(float(p)) for p in proba[r]])

    importance = sorted(zip(features, model.feature_importances_), key=lambda t: -t[1])
    counts = {name: {c: int((y[mask] == i).sum()) for i, c in enumerate(CLASSES)}
              for name, mask in split.items()}
    report = [
        "# Target classifier: model report",
        "",
        "Generated by `ml/train.py`. **All data is simulated** by this project's own radar",
        "simulator and tracker (`tools/radar_dataset`). These figures say how well the model",
        "separates the simulated classes; they say nothing about real radar data.",
        "",
        f"Model: scikit-learn `RandomForestClassifier({', '.join(f'{k}={v!r}' for k, v in MODEL_PARAMS.items() if k != 'n_jobs')})`",
        "",
        "## Data",
        "",
        "Split by scenario (simulator seed), so no scenario and no track is in two splits.",
        "",
        "| Split | Seeds | " + " | ".join(CLASSES) + " |",
        "|---|---|---|---|---|",
    ]
    for name, seeds_range in (("train", TRAIN_SEEDS), ("validation", VALIDATION_SEEDS),
                              ("test", TEST_SEEDS)):
        report.append(f"| {name} | {seeds_range.start}-{seeds_range.stop - 1} | " +
                      " | ".join(str(counts[name][c]) for c in CLASSES) + " |")
    report += [
        "",
        "## Test set, always answering (no Unknown)",
        "",
        f"Accuracy: **{accuracy:.3f}**",
        "",
        *table,
        "",
        *matrix,
        "",
        "## Test set, with Unknown",
        "",
        f"Unknown threshold: **{threshold}**, chosen on the validation scenarios as the lowest",
        f"probability at which accepted answers are right at least {TARGET_ACCEPTED_ACCURACY:.0%} of the time.",
        "",
        f"Answered: **{accepted.mean():.1%}** of the test rows; Unknown: {1 - accepted.mean():.1%}.",
        f"Accuracy of the answered rows: **{accepted_accuracy:.3f}**.",
        "",
        *matrix_u,
        "",
        "Precision, recall and F1 of the answered rows:",
        "",
        *table_u,
        "",
        "These are per-row figures for a single prediction. The application also averages",
        "the predictions over a track's updates and changes a class only on repeated",
        "evidence (`TrackClassifier`), which is not included here.",
        "",
        "## Feature importance",
        "",
        "| Feature | Importance |",
        "|---|---|",
        *[f"| {name} | {value:.3f} |" for name, value in importance],
        "",
        "## Export check",
        "",
        f"Largest difference from scikit-learn: forest file {diff_forest:.1e}, ONNX Runtime {diff_onnx:.1e}",
        "(ONNX computes in 32-bit floats).",
        "",
    ]
    (ROOT / "ml" / "model_report.md").write_text("\n".join(report), encoding="utf-8")
    (ROOT / "ml" / "metrics.json").write_text(json.dumps(dict(
        accuracy=accuracy, macro=macro, threshold=threshold,
        answered=float(accepted.mean()), accepted_accuracy=accepted_accuracy,
        confusion_matrix=m.tolist(), diff_forest=diff_forest, diff_onnx=diff_onnx), indent=2))
    print("\n".join(report))


if __name__ == "__main__":
    main()
