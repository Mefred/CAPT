"""Guided DSP profile compiler. Boundaries and landmarks come from the annotator."""

import argparse
import itertools
import json
import tempfile
from collections import defaultdict
from pathlib import Path

import numpy as np
from acoustics import (
    FREQ,
    FS,
    W,
    anchor,
    audio,
    impulse,
    measure,
    profile_query,
    structural,
    vowel_response,
)
from scipy import fft, signal

DEFAULT = np.array([24.0, 0, 0, 1, 0.993, -0.83])
MECHANISMS = 8 | 64 | 128 | 256 | 2 | 4 | 1024 | 512 | 16


def segments(manifest, output=None, skipped=None):
    doc = json.loads(manifest.read_text())
    if doc.get("authorized") is not True:
        raise ValueError("expected authorized target material")
    inputs = set()

    def check_input(file):
        stat = file.stat()
        if output is not None and output.exists() and output.samefile(file):
            raise ValueError("profile would overwrite input")
        key = (stat.st_dev, stat.st_ino)
        if key in inputs:
            raise ValueError("duplicate enrollment recording")
        inputs.add(key)

    check_input(manifest)
    for recording in doc["recordings"]:
        if recording.get("split", "train") not in ("train", "test"):
            raise ValueError("expected train or test split")
        path = manifest.parent / recording["file"]
        check_input(path)
        samples = audio(path)
        last = 0
        prev = None
        for row in recording["segments"]:
            start, end = row["start"], row["end"]
            if (
                type(start) is not int
                or type(end) is not int
                or not (last <= start < end <= len(samples))
            ):
                raise ValueError("overlapping or out-of-bounds annotations")
            if last != start:
                prev = None
            last = end
            q, place, flags = anchor(row["label"])
            q = np.array(row.get("q", q), float)
            if q.shape != (16,) or not np.all(np.abs(q) <= 1):
                raise ValueError("expected 16 bounded coordinates")
            mode = row.get("regime", 0 if flags & (2 | 4 | 8 | 16) else 1)
            effort = float(row.get("effort", 0))
            if type(mode) is not int or mode not in range(7) or not -1 <= effort <= 1:
                raise ValueError("invalid regime or effort")
            if mode in (2, 5):
                flags |= 16
            x = samples[start:end]
            if np.max(np.abs(x)) >= 0.999 or np.std(x) < 1e-5:
                if skipped is not None:
                    skipped.append((recording["file"], start, end))
                prev = None
                continue
            m = measure(x)
            valid = m[(m[:, 2] > 0.65) & (m[:, 1] > 0), 1]
            freq = float(np.median(valid)) if len(valid) and mode not in (0, 5) else 0.0
            z = m[9::2, 16:]
            yield {
                "label": row["label"],
                "mode": mode,
                "q": q,
                "place": place,
                "flags": flags,
                "effort": effort,
                "x": x,
                "measure": m,
                "z": z,
                "f": freq,
                "prev": prev,
                "rms": float(np.std(x)),
                "held": recording.get("split", "train") == "test",
            }
            prev = q


def model(s, params, q):
    power = np.abs(fft.rfft(impulse(q, s["flags"], params), 2048)) ** 2
    if not s["flags"] & (4 | 8):
        power /= (1 + (FREQ / 180) ** 2) ** 2 * (1 + (FREQ / 400) ** 2)
    elif s["flags"] & 4:
        pole = 0.6
        power *= 1 - 2 * pole * np.cos(2 * np.pi * FREQ / FS) / (1 + pole**2)
    b = 10 * np.log10(1e-12 + W @ power)
    return b - b.mean()


def loss(s, params, q):
    err = np.abs((np.mean(s["z"], 0) - model(s, params, q)) / 9)
    return np.mean(np.where(err < 2, 0.5 * err**2, 2 * err - 2))


def fit_physical(train):
    # Equal numbers of calibration examples per landmark to bound offline search.
    seen = defaultdict(int)
    contexts = []
    for s in train:
        if len(s["z"]) and not s["flags"] & 2 and seen[s["label"]] < 6:
            contexts.append(s)
            seen[s["label"]] += 1
    if not contexts:
        raise ValueError("need at least one clean aligned segment of 25 ms or longer")

    def objective(p):
        reg = np.mean(((p - DEFAULT) / [5, 0.5, 0.5, 1, 0.008, 0.2]) ** 2)
        return np.mean([loss(s, p, s["q"]) for s in contexts]) + 0.08 * reg

    p = DEFAULT.copy()
    for axis, values in enumerate(
        [
            range(19, 31),
            [-0.4, -0.2, 0, 0.2, 0.4],
            [-0.4, -0.2, 0, 0.2, 0.4],
            [0.5, 1, 1.5],
            [0.985, 0.99, 0.993, 0.996, 0.997],
            [-0.95, -0.83, -0.7, -0.55],
        ]
    ):
        choices = np.tile(p, (len(values), 1))
        choices[:, axis] = values
        p = min(choices, key=objective)
    return p


def fit_local(s, p):
    q = s["q"]
    support = [0, 1, 5, 6, 7, 10] if s["flags"] & 1024 else [3, 4, 6, 13, 14]
    if s["flags"] & 64:
        support.append(8)
    if s["flags"] & 128:
        support.append(9)
    if s["flags"] & 256:
        support.extend([11, 12])
    r = q.copy()
    for j in support:
        options = []
        for step in (-0.22, -0.1, 0, 0.1, 0.22):
            u = r.copy()
            u[j] = np.clip(q[j] + step, -1, 1)
            options.append((loss(s, p, u) + 0.12 * np.sum((u - q) ** 2), u))
        r = min(options, key=lambda pair: pair[0])[1]
    return r - q


def fit_dynamics(train, p, weight):
    # Fit the renderer's time constant on known transitions with fixed-lag spectral loss.
    grid = np.array([0.004, 0.008, 0.012, 0.018, 0.026, 0.04])
    costs = 0.02 * ((grid - 0.012) / 0.02) ** 2
    pairs = defaultdict(int)
    for s in train:
        z = s["z"] / 9
        for lag in structural(z):
            pairs[lag] += len(z) - lag
        if s["prev"] is None or len(z) < 2:
            continue
        obs = z[:24]
        truth = structural(obs)
        for i, tau in enumerate(grid):
            q = s["prev"].copy()
            history = []
            for k in range(2 * len(obs) + 8):
                q += np.clip(
                    (s["q"] + s["residual"] - q) * 0.0025 / tau, -0.2375, 0.2375
                )
                history.append(model(s, p, q) / 9)
            estimate = np.array(
                [np.mean(history[t - 9 : t + 1], 0) for t in range(9, len(history), 2)]
            )
            cov = structural(estimate)
            costs[i] += np.mean((estimate - obs) ** 2) + weight * sum(
                np.mean((v - cov[l]) ** 2) for l, v in truth.items()
            )
    return grid[costs.argmin()], dict(pairs)


def gci(x, period, irregular=False):
    d = -np.diff(x, prepend=x[0])
    d /= np.std(d) + 1e-10
    lo, hi = (0.4, 2.0) if irregular else (0.65, 1.35)
    cand = signal.find_peaks(d, height=0.65, distance=max(2, int(period * 0.24)))[0]
    scores = np.zeros(len(cand))
    back = np.full(len(cand), -1)
    for j, b in enumerate(cand):
        for i in range(j - 1, max(-1, j - 13), -1):
            r = (b - cand[i]) / period
            if r > hi:
                break
            val = scores[i] - (1 if irregular else 8) * (1 - r) ** 2
            if r >= lo and val > scores[j]:
                scores[j], back[j] = val, i
        scores[j] += min(d[b], 5)
    if not len(scores):
        return []
    i = scores.argmax()
    path = []
    while i >= 0:
        path.append(cand[i])
        i = back[i]
    return path[::-1]


def primitives(s, p):
    if s["mode"] in (0, 5) or not s["f"] or len(s["x"]) < 2400:
        return []
    x = s["x"].astype(float) * signal.windows.tukey(len(s["x"]), 0.12)
    n = fft.next_fast_len(len(x) + 1536)
    h = fft.rfft(impulse(s["q"] + s["residual"], s["flags"], p), n)
    power = np.abs(h) ** 2
    y = fft.irfft(
        fft.rfft(x, n) * h.conj() / (power + 0.0005 * power.max() + 1e-10), n
    )[: len(x)]
    period = FS / s["f"]
    # Limit derivative evidence to the reliable low harmonics before finding closures.
    y = signal.sosfiltfilt(
        signal.butter(4, min(4500, 10 * s["f"]), fs=FS, output="sos"), y
    )
    marks = gci(y, period, s["mode"] == 4)
    cycles = []
    for a, b in itertools.pairwise(marks):
        if a < 0.07 * len(x) or b > 0.93 * len(x) or not 32 <= b - a <= 960:
            continue
        v = signal.resample(y[a:b], 256)
        v -= v.mean()
        rms = np.std(v)
        if rms < 1e-6:
            continue
        v /= rms
        if v[0] > v[-1]:
            v = -v
        cycles.append((v, FS / (b - a), rms))
    if len(cycles) < 3:
        return []
    center = np.mean([c[0] for c in cycles], 0)
    center /= np.std(center) + 1e-9
    result = []
    for v, f, rms in cycles:
        quality = float(np.clip(np.mean(v * center), 0, 1))
        if quality > 0.55:
            result.append((quality, f, s["effort"], float(s["mode"] == 2), v, rms))
    return result


# Weak priors are used for labels missing from a short enrollment.
# Each pair is a spectral centroid and RMS width, both in Hz, for a
# labial, dental, alveolar or postalveolar fricative.
JET_PRIORS = [(8600, 3000), (7300, 2900), (7000, 1850), (3900, 1550)]


def fit_timbre(train):
    vowels = []
    jets = [[] for _ in JET_PRIORS]
    for s in train:
        x = s["x"]
        if len(x) < 960:
            continue
        f, power = signal.welch(
            x.astype(float), FS, window="hann", nperseg=960, noverlap=720, nfft=2048
        )
        power /= max(1e-20, power.sum())

        def db(lo, hi, f=f, power=power):
            return 10 * np.log10(1e-12 + power[(f >= lo) & (f < hi)].sum())

        if s["flags"] & 1024 and s["f"]:
            vowels.append([db(80, 350), db(1250, 4500), db(6900, 15000)])
        if s["flags"] & 8 and 4 <= s["place"] <= 7:
            k = s["place"] - 4
            m = (f >= 2200) & (f < 15500)
            if power[m].sum() < 0.4 or db(6000, 15000) < -30:
                continue
            center = np.average(f[m], weights=power[m])
            width = np.sqrt(np.average((f[m] - center) ** 2, weights=power[m]))
            jets[k].append((center, width))

    # Fit broad tendencies only. Restrict compensation when the recording
    # chain or a single vowel could dominate the estimate.
    body, tilt, air = 0.0, 0.0, 0.0
    if vowels:
        low, high, upper = np.median(vowels, axis=0)
        confidence = min(1.0, len(vowels) / 6)
        body = confidence * np.clip(0.85 * (low + 5), -2, 3)
        tilt = confidence * np.clip(0.65 * (high + 15), -5, 2)
        if upper > -48:
            air = confidence * min(0.018, 0.52 * 10 ** (upper / 20))
    settings = [body, tilt, air]
    for prior, group in zip(JET_PRIORS, jets):
        data = np.median(group, axis=0) if group else np.asarray(prior)
        center, width = np.clip(data, [2800, 850], [11000, 3400])
        settings.extend([center, width])
    return settings


def inverse_cycle(x, estimate, tract):
    """Recover a target excitation cycle in a 45 ms annotated vowel window."""
    window = x.astype(float) * np.hanning(len(x))
    corr = signal.correlate(window, window, method="fft")[len(x) - 1 :]
    start, end = int(0.89 * FS / estimate), int(1.14 * FS / estimate)
    lag = start + int(np.argmax(corr[start : end + 1]))
    if corr[0] < 1e-10 or corr[lag] < 0.5 * corr[0]:
        return None
    left, peak, right = corr[lag - 1 : lag + 2]
    if min(peak - left, peak - right) <= 0:
        return None
    f = FS / (lag + 0.5 * (right - left) / (2 * peak - left - right))
    # Match the center of the analysis aperture to the middle of the
    # vowel window. No source conversion or target test audio is used.
    h = vowel_response(x[24:1464], tract)
    omega = 2 * np.pi * f * np.arange(1, 1 + int(4600 / f)) / FS
    response = signal.freqz(h, worN=omega)[1]
    observed = signal.freqz(window, worN=omega)[1]
    power = abs(response) ** 2
    harmonics = observed * response.conj() / (power + 0.01 * power.max() + 1e-12)
    # A wrong subharmonic would put most energy at even harmonics.
    if np.abs(harmonics[0]) < 0.12 * np.linalg.norm(harmonics):
        return None
    spectrum = np.zeros(129, complex)
    spectrum[1 : len(harmonics) + 1] = harmonics
    cycle = fft.irfft(spectrum)
    # Align the dominant closure deflection with the negative impulse
    # at phase zero irrespective of recording polarity.
    i = np.argmax(np.abs(cycle))
    if np.std(cycle) < 1e-8:
        return None
    cycle = -np.sign(cycle[i]) * np.roll(cycle, -i) / np.std(cycle)
    fundamental = abs(observed[0]) / max(1e-12, np.linalg.norm(observed))
    return cycle, fundamental


def fit_phonation(train, tract):
    """Give each accepted vowel interval one vote, regardless of length."""
    pulses, levels, labels = [], [], set()
    pitches = []
    for s in train:
        if not s["f"] or s["mode"] == 4:
            continue
        observations = s["measure"][8:]
        pitches.extend(
            observations[(observations[:, 2] > 0.7) & (observations[:, 1] > 0), 1]
        )
        if not (s["flags"] & 1024 and 70 <= s["f"] <= 450):
            continue
        x = s["x"]
        # At most 32 uniformly spaced windows per segment.
        count = min(32, 1 + (len(x) - 2160) // 480)
        if count < 1:
            continue
        offsets = np.linspace(0, (len(x) - 2160) // 480, count, dtype=int) * 480
        frames = []
        for start in offsets:
            pair = inverse_cycle(x[start : start + 2160], s["f"], tract)
            if pair is not None:
                frames.append(pair)
        if frames:
            cycle = np.median([p for p, _ in frames], axis=0)
            if np.std(cycle) < 0.1:
                continue
            pulses.append(cycle / np.std(cycle))
            levels.append(np.median([v for _, v in frames]))
            labels.add(s["label"])
    if len(pulses) < 4 or len(labels) < 2 or len(pitches) < 16:
        return [0]
    # Robust interval in semitones per normalized speech unit, estimated
    # from the middle 80% of reliable target pitches.
    lo, hi = np.percentile(pitches, [10, 90])
    span = np.clip(12 * np.log2(hi / lo) / 1.65, 1, 7)
    cycle = np.mean(pulses, axis=0)
    cycle -= cycle.mean()
    if np.std(cycle) < 0.1:
        return [0]
    return [
        min(len(pulses), 65535),
        span,
        min(0.8, np.median(levels)),
        *(cycle / np.std(cycle)),
    ]


def compile_profile(manifest, out, weight):
    skipped = []
    data = list(segments(manifest, out, skipped))
    train = [s for s in data if not s["held"]]
    p = fit_physical(train)
    timbre = fit_timbre(train)
    phonation = fit_phonation(train, p)
    groups = defaultdict(list)
    pulses = defaultdict(list)
    bursts = {}
    jitter = []
    shimmer = []
    openings = []
    for s in train:
        s["residual"] = np.zeros(16)
        if s["flags"] & 4:
            v = s["x"][:1920].copy()
            v *= signal.windows.tukey(len(v), 0.1)
            bursts.setdefault(s["place"], v)
        elif len(s["z"]) and not s["flags"] & 2:
            s["residual"] = fit_local(s, p)
            groups[s["place"], s["mode"], s["flags"] & MECHANISMS].append(s)
            bank = primitives(s, p)
            if bank:
                pulses[s["mode"]].extend(sorted(bank, key=lambda v: -v[0])[:4])
                for arr, store in (
                    ([v[1] for v in bank], jitter),
                    ([v[5] for v in bank], shimmer),
                ):
                    if len(arr) > 1:
                        store.append(np.median(np.abs(np.diff(arr))) / np.mean(arr))
                openings.extend(np.mean(v[4] > -0.4) for v in bank)
    tau, pairs = fit_dynamics(train, p, weight)
    semis = np.array([12 * np.log2(s["f"] / 100) for s in train if s["f"]])
    ref = float(np.median(semis)) if len(semis) else 6.0
    spread = np.clip(np.std(semis), 1, 12) if len(semis) > 1 else 3.0
    gain = np.clip(4 * np.median([s["rms"] for s in train]), 0.12, 0.65)

    def median(values, default, a, b):
        return np.clip(np.median(values), a, b) if len(values) else default

    effort = np.array([s["effort"] for s in train])
    slope = (
        np.polyfit(effort, np.log([s["rms"] for s in train]), 1)[0]
        if np.ptp(effort) > 0.2
        else 0.7
    )
    air = [1 - np.mean(s["measure"][:, 2]) for s in train if s["f"]]
    settings = [
        ref,
        spread,
        50,
        1500,
        gain,
        median(openings, 0.62, 0.42, 0.8),
        median(jitter, 0.002, 0, 0.018),
        median(shimmer, 0.012, 0, 0.08),
        tau,
        95,
        np.clip(slope, 0.1, 1.5),
        median(air, 0.05, 0.01, 0.25) * 0.2,
    ]
    selected = []
    for mode, bank in pulses.items():
        bank.sort(key=lambda v: v[1])
        selected.extend(
            (mode, bank[k])
            for k in np.linspace(0, len(bank) - 1, min(len(bank), 8), dtype=int)
        )
    if len(groups) > 256:
        raise ValueError("too many target buckets")
    # Validate the serialized target with the actual renderer before
    # replacing a previous profile. Holdouts never enter any fitted bank.
    test = [s for s in data if s["held"] and len(s["z"]) and not s["flags"] & (2 | 4)]
    with tempfile.TemporaryDirectory(dir=out.parent) as directory:
        candidate = Path(directory) / "target.voice"
        with candidate.open("w") as file:

            def line(*args):
                print(*(format(float(x), ".9g") for x in args), file=file)

            print("CAPTVOICE5", file=file)
            line(*p, *settings)
            line(*timbre)
            line(*phonation)
            line(len(groups), len(selected), len(bursts))
            for key, rows in groups.items():
                rows.sort(key=lambda s: (s["q"][0], s["effort"], s["f"]))
                idx = np.linspace(0, len(rows) - 1, min(len(rows), 16), dtype=int)
                line(*key, len(idx))
                for j in idx:
                    s = rows[j]
                    line(s["f"], s["effort"], *s["q"], *s["residual"])
            for m, (quality, f, e, air, v, _) in selected:
                line(m, f, e, quality, air, *v)
            for place, v in bursts.items():
                line(place, len(v), *v)
        estimates = profile_query(candidate, test)

        def held_out(params, regions):
            return (
                float(np.mean([loss(row, params, q) for row, q in zip(test, regions)]))
                if test
                else None
            )

        original = [row["q"] for row in test]
        reference = held_out(DEFAULT, original)
        base = held_out(p, original)
        local = held_out(p, estimates)
        candidate.replace(out)
    return {
        "train_segments": len(train),
        "skipped_or_test": len(skipped) + len(data) - len(train),
        "skipped_segments": len(skipped),
        "held_out_segments": len(data) - len(train),
        "held_out_scored": len(test),
        "physical": p.tolist(),
        "timbre": [float(v) for v in timbre],
        "voiced_intervals": phonation[0],
        "pulses": len(selected),
        "bursts": len(bursts),
        "buckets": len(groups),
        "lag_pairs": pairs,
        "tau_seconds": tau,
        "held_out_default_loss": reference,
        "held_out_base_loss": base,
        "held_out_local_loss": local,
        "bytes": out.stat().st_size,
    }


if __name__ == "__main__":
    ap = argparse.ArgumentParser()
    ap.add_argument("manifest", type=Path)
    ap.add_argument("profile", type=Path)
    ap.add_argument("--structural-weight", type=float, default=1.0)
    args = ap.parse_args()
    if not np.isfinite(args.structural_weight) or args.structural_weight < 0:
        ap.error("invalid weight")
    print(
        json.dumps(
            compile_profile(args.manifest, args.profile, args.structural_weight),
            indent=2,
        )
    )
