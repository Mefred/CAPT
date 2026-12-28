"""Offline paired objective measures, event diagnostics and empirical privacy baselines."""

import argparse
import csv
import io
import json
import subprocess
from pathlib import Path

import numpy as np
from acoustics import FS, ROOT, anchor, audio, measure, structural
from scipy import signal


def table(path):
    return np.genfromtxt(path, names=True, delimiter=",", ndmin=1)


def packets(path):
    data = subprocess.check_output([ROOT / "build/capt", "inspect", path], text=True)
    return table(io.StringIO(data))


def correlation(a, b):
    if len(a) < 2 or np.std(a) < 1e-8 or np.std(b) < 1e-8:
        return None
    return float(np.corrcoef(a, b)[0, 1])


def voiced(m):
    return (m[:, 1] > 0) & (m[:, 2] >= 0.65) & (m[:, 0] > -65)


def intervals(a):
    return 12 * np.log2(np.maximum(a[:, 1], 1) / 100)


def spans(mask):
    edges = np.flatnonzero(np.diff(np.r_[0, mask, 0]))
    return edges[::2], edges[1::2] - edges[::2]


def boundaries(x, y):
    a, d = spans(x)
    b, e = spans(y)
    if not len(a) or not len(b):
        return {}
    pairs = [(i, np.argmin(abs(b - t))) for i, t in enumerate(a)]
    return {
        "onset_mae_ms": 2.5 * np.mean([abs(a[i] - b[j]) for i, j in pairs]),
        "duration_mae_ms": 2.5 * np.mean([abs(d[i] - e[j]) for i, j in pairs]),
        "input_count": len(a),
        "output_count": len(b),
    }


def compare(source, converted):
    x, y = measure(audio(source)), measure(audio(converted))
    n = min(len(x), len(y))
    x, y = x[:n], y[:n]
    vx, vy = voiced(x), voiced(y)
    both = vx & vy
    a, b = intervals(x), intervals(y)
    result = {
        "hops": n,
        "energy_correlation": correlation(x[:, 0], y[:, 0]),
        "voicing_accuracy": np.mean(vx == vy),
        "voiced_runs": boundaries(vx, vy),
        "pauses": boundaries(x[:, 0] < -60, y[:, 0] < -60),
        "hf_correlation": correlation(x[:, 3], y[:, 3]),
        "emphasis": boundaries(
            x[:, 0] > np.percentile(x[:, 0], 90), y[:, 0] > np.percentile(y[:, 0], 90)
        ),
    }
    if both.any():
        diff = (b - a)[both]
        err = np.abs(diff - np.median(diff))
        result.update(
            relative_pitch_correlation=correlation(a[both], b[both]),
            relative_mae_st=err.mean(),
            near_octave_fraction=np.mean(abs(err - 12) < 0.5),
        )
        joins = both[1:] & both[:-1]
        if joins.any():
            result["interval_mae_st"] = np.abs(np.diff(b - a)[joins]).mean()
    sx, sy = structural(x[9::2, 16:] / 9), structural(y[9::2, 16:] / 9)
    result["lag_frobenius"] = {i: np.linalg.norm(sx[i] - sy[i]) for i in sx}
    for j in range(3):
        ok = (x[:, 6 + j] > 0) & (y[:, 6 + j] > 0)
        if ok.any():
            result[f"F{j + 1}_mae_hz"] = np.mean(abs(x[ok, 6 + j] - y[ok, 6 + j]))
            result[f"BW{j + 1}_mae_hz"] = np.mean(abs(x[ok, 11 + j] - y[ok, 11 + j]))
    return result


def events(stream, trace, annotations):
    rows, t = packets(stream), table(trace)
    if len(t) != len(rows) or np.any(t["represented"] != rows["hop"] * 120):
        raise ValueError("timeline mismatch")
    report = []
    for s in json.loads(annotations.read_text())["segments"]:
        _, p, f = anchor(s["label"])
        f = s.get("flags", f)
        sel = (t["represented"] >= s["start"]) & (t["represented"] < s["end"])
        if not sel.any():
            raise ValueError("no annotated hops")
        r = rows[sel]
        flags = r["flags"].astype(int)
        item = {
            "label": s["label"],
            "hops": len(r),
            "event_recall": np.mean((flags & f) == f),
            "place_accuracy": np.mean(r["place"] == p),
            "deferred_fraction": np.mean((flags & 8192) != 0),
            "confusion": {
                str(int(i)): int(np.sum(r["place"] == i)) for i in np.unique(r["place"])
            },
        }
        for k in ["proposed", "screened", "retained"]:
            item[k + "_place"] = np.mean((t[k][sel].astype(int) & (1 << p)) != 0)
            item[k + "_events"] = np.mean((t[k + "_events"][sel].astype(int) & f) == f)
        matches = np.flatnonzero((rows["flags"].astype(int) & f) == f)
        if len(matches):
            times = matches * 120
            if f & 4:
                times = times + np.floor(rows["offset"][matches] * 7.5 + 0.5)
            item["nearest_error_ms"] = np.min(abs(times - s["start"])) / 48
        report.append(item)
    return report


def features(wav, stream):
    m = measure(audio(wav))
    r = packets(stream)

    def summary(x):
        return np.concatenate(
            [
                x.mean(0),
                x.std(0),
                np.mean(np.abs(np.diff(x, axis=0)), 0)
                if len(x) > 1
                else np.zeros(x.shape[1]),
            ]
        )

    f = r["flags"].astype(int)
    timing = []
    for flag in [2, 4, 8, 16, 32, 2048]:
        _starts, d = spans(f & flag != 0)
        timing.extend(
            [len(d) / len(r), np.mean(d) if len(d) else 0, np.std(d) if len(d) else 0]
        )
    if len(m) < 10:
        raise ValueError("need at least 25 ms")
    return {
        "audio": summary(m[9::2, 16:]),
        "prosody": summary(
            np.stack([r[k] for k in ["pitch", "tag", *[f"e{i}" for i in range(6)]]], 1)
        ),
        "timing": np.asarray(timing),
        "pronunciation": np.bincount(r["place"].astype(int), minlength=32) / len(r),
        "packet": summary(
            np.stack(
                [r[k] for k in r.dtype.names if k not in ("hop", "end", "counter")], 1
            )
        ),
    }


def identify(x, train, ids):
    labels = np.unique(ids)
    ref = np.eye(len(labels))[np.searchsorted(labels, ids)]
    z = (x - x[train].mean(0)) / np.maximum(1e-6, x[train].std(0))
    # Deterministic supervised ridge baseline, trained only on the attacker split.
    a = z[train]
    model = a.T @ np.linalg.solve(a @ a.T + np.eye(len(a)), ref[train])
    scores = z[~train] @ model
    truth = ref[~train]
    agg = np.stack([scores[ids[~train] == label].mean(0) for label in labels])
    positive = scores[truth == 1]
    negative = scores[truth == 0]
    levels = np.unique(scores)
    far = 1 - np.searchsorted(np.sort(negative), levels) / len(negative)
    frr = np.searchsorted(np.sort(positive), levels) / len(positive)
    idx = np.argmin(abs(far - frr))
    return {
        "identification": np.mean(scores.argmax(1) == truth.argmax(1)),
        "aggregated": np.mean(agg.argmax(1) == np.arange(len(labels))),
        "eer": (far[idx] + frr[idx]) / 2,
        "roc": np.stack([far, 1 - frr], 1)[:: max(1, len(levels) // 100)].tolist(),
    }


def privacy(path):
    with path.open() as file:
        records = list(csv.DictReader(file))
    files = {}
    for r in records:
        if not r["speaker"] or not r["session"] or r["split"] not in ("train", "test"):
            raise ValueError("need speaker, session and train or test split")
        for key in ("wav", "packets"):
            stat = (path.parent / r[key]).stat()
            name = (stat.st_dev, stat.st_ino)
            if name in files and files[name] != r["split"]:
                raise ValueError("same audio or packet file on both splits")
            files[name] = r["split"]
    ids = np.array([r["speaker"] for r in records])
    split = np.array([r["split"] == "train" for r in records])
    if len(set(ids)) < 2 or set(ids[split]) != set(ids[~split]):
        raise ValueError("need same speakers on both splits")
    sessions = [(r["speaker"], r["session"]) for r in records]
    if {a for a, b in zip(sessions, split) if b} & {
        a for a, b in zip(sessions, split) if not b
    }:
        raise ValueError("overlapping speaker sessions")
    data = [
        features(path.parent / r["wav"], path.parent / r["packets"]) for r in records
    ]
    result = {
        "balanced_chance": 1 / len(set(ids)),
        "test_counts": {i: int(np.sum(ids[~split] == i)) for i in set(ids)},
    }
    for k in data[0]:
        result[k] = identify(np.stack([d[k] for d in data]), split, ids)
    result["adaptive_joint"] = identify(
        np.stack([np.concatenate(list(d.values())) for d in data]), split, ids
    )
    return result


def leakage(enrollment, output):
    x, y = audio(enrollment).astype(float), audio(output).astype(float)
    length = min(len(x), len(y), FS // 20)
    # Normalize both windows after removing local DC. A constant
    # recording offset must not hide an otherwise identical fragment.
    sums = signal.fftconvolve(y, np.ones(length), "valid")
    energy = signal.fftconvolve(y * y, np.ones(length), "valid") - sums * sums / length
    peak = 0
    for i in np.linspace(0, len(x) - length, min(64, 1 + len(x) // length), dtype=int):
        v = x[i : i + length]
        if np.std(v) < 1e-4:
            continue
        v = v - v.mean()
        corr = signal.correlate(y, v, "valid", method="fft") / np.sqrt(
            np.maximum(1e-9, energy * np.dot(v, v))
        )
        peak = max(peak, min(1.0, np.max(abs(corr))))
    return {"max_fragment_correlation": peak, "samples": length}


def wer(a, b):
    if not a:
        raise ValueError("error rate requires a nonempty reference")
    prev = list(range(len(b) + 1))
    for i, x in enumerate(a):
        curr = [i + 1]
        for j, y in enumerate(b):
            curr.append(min(1 + prev[j + 1], 1 + curr[-1], prev[j] + (x != y)))
        prev = curr
    return prev[-1] / len(a)


def ratings(path):
    with path.open() as file:
        rows = list(csv.DictReader(file))
    if not rows:
        raise ValueError("empty ratings panel")
    rng = np.random.default_rng(31)
    result = {}
    for field in ("naturalness", "similarity", "abx"):
        if field not in rows[0]:
            continue
        vals = np.array([float(r[field]) for r in rows])
        if not (
            np.all((vals >= 1) & (vals <= 5))
            if field != "abx"
            else np.all(np.isin(vals, [0, 1]))
        ):
            raise ValueError("invalid rating")
        groups = {}
        for k in ("listener", "speaker", "utterance"):
            labels = np.array([r[k] for r in rows])
            means = [vals[labels == v].mean() for v in np.unique(labels)]
            groups[k] = np.percentile(
                rng.choice(means, (2000, len(means))).mean(1), [2.5, 97.5]
            ).tolist()
        result[field] = {"mean": vals.mean(), "cluster_intervals": groups}
    for field in ("words", "phones"):
        if field in rows[0]:
            result[field + "_error"] = np.mean(
                [wer(r[field].split(), r[field + "_hyp"].split()) for r in rows]
            )
    return result


if __name__ == "__main__":
    ap = argparse.ArgumentParser()
    ap.add_argument(
        "metric", choices=["compare", "events", "privacy", "ratings", "leakage"]
    )
    ap.add_argument("files", type=Path, nargs="+")
    args = ap.parse_args()
    print(json.dumps(globals()[args.metric](*args.files), indent=2, allow_nan=False))
