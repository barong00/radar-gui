# ml/: training the target classifier

**All data is simulated.** Nothing here has been validated on real radar
data. The full description is in [docs/CLASSIFICATION.md](../docs/CLASSIFICATION.md).

To retrain (from the repository root, after building the project):

```
python -m venv .venv
.venv\Scripts\activate              # Linux: source .venv/bin/activate
pip install -r ml/requirements.txt
build/radar_dataset 1 100 > dataset.csv   # about 54 000 rows, seeds split 60/20/20 by train.py
python ml/train.py dataset.csv
```

This rewrites `models/target_classifier.forest` (used by the application,
embedded at build time), `models/target_classifier.onnx`,
`ml/model_report.md`, `ml/metrics.json` and
`tests/data/classifier_reference.csv`. Rebuild and run the tests afterwards:
the C++ test compares the application's predictions with scikit-learn's.

To evaluate a model as the application runs it, on whole tracks with
smoothing and Unknown:

```
build/radar_dataset 81 100 12 models/target_classifier.forest
```

| File | |
|---|---|
| `train.py` | split by scenario, train, choose the Unknown threshold, export, check the exports, report |
| `model_report.md` | metrics of the shipped model |
| `metrics.json` | the same, machine-readable |
| `requirements.txt` | Python packages, for retraining only |
