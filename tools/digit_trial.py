"""Controlled real-speech benchmark. Supply a local checkout of the Free Spoken Digit Dataset."""

import argparse
import itertools
import json
import subprocess
import tempfile
from pathlib import Path

import numpy as np
from acoustics import FS, ROOT, audio
from evaluate import identify
from scipy import fft, signal
from scipy.io import wavfile


def descriptor(x):
    # Telephone-band MFCCs. Both sides of the comparison have the same channel bandwidth.
    x = signal.resample_poly(x, 1, 6)
    if len(x) < 560:
        x = np.pad(x, (0, 560 - len(x)))
    x = signal.lfilter([1, -0.96], [1], x)
    blocks = np.lib.stride_tricks.sliding_window_view(np.pad(x, (100, 100)), 200)[::80]
    spectrum = abs(fft.rfft(blocks * np.hanning(200), 256)) ** 2
    grid = fft.rfftfreq(256, 1 / 8000)
    edges = 700 * np.expm1(np.linspace(np.log1p(80 / 700), np.log1p(3900 / 700), 26))
    triangle = np.stack(
        [
            np.maximum(0, np.minimum((grid - a) / (b - a), (c - grid) / (c - b)))
            for a, b, c in zip(edges, edges[1:], edges[2:])
        ]
    )
    logpower = np.log(np.maximum(spectrum @ triangle.T, 1e-10))
    cepstra = fft.dct(logpower, type=2, norm="ortho")[:, :13]
    cepstra[:, 0] -= np.max(cepstra[:, 0])
    return np.hstack(
        [
            np.stack([np.mean(seg, 0) for seg in np.array_split(cepstra, n)]).ravel()
            for n in [1, 3, 8]
        ]
    )


def classify(x, train, labels):
    labels = np.array(labels)
    y = np.eye(len(set(labels)))[np.searchsorted(np.unique(labels), labels)]
    z = (x - x[train].mean(0)) / np.maximum(1e-5, x[train].std(0))
    z /= np.sqrt(z.shape[1])

    def kernel(a, b):
        return np.exp(
            -(np.sum(a * a, 1)[:, None] + np.sum(b * b, 1)[None, :] - 2 * a @ b.T)
        )

    model = np.linalg.solve(
        kernel(z[train], z[train]) + 0.02 * np.eye(train.sum()), y[train]
    )
    return (kernel(z[~train], z[train]) @ model).argmax(1) == y[~train].argmax(1)


def partitions(test_start, train_start, train_count):
    test = range(test_start, test_start + 5)
    train = range(train_start, train_start + train_count)
    if (
        not train
        or min(test.start, train.start) < 0
        or max(test.stop, train.stop) > 50
        or set(test).intersection(train)
    ):
        raise ValueError("need disjoint test and training indices within [0, 49]")
    return test, train


def trial(args):
    splits = partitions(args.test_start, args.train_start, args.train)
    files = args.corpus / "recordings"
    speakers = sorted({p.stem.split("_")[1] for p in files.glob("0_*_0.wav")})
    if len(speakers) < 2:
        raise ValueError("expected FSDD directory with recordings/")
    rows = []
    features = {"input": []}
    for mode in args.modes:
        features[mode] = []
    rng = np.random.default_rng(736)
    with tempfile.TemporaryDirectory(dir=ROOT / "build") as temp:
        d = Path(temp)
        for speaker, indices in itertools.product(speakers, splits):
            parts = []
            offset = 0
            segments = []
            # Separate runs prevent adaptation or delayed events crossing the split.
            examples = list(itertools.product(indices, range(10)))
            rng.shuffle(examples)
            for j, digit in examples:
                x = audio8(files / f"{digit}_{speaker}_{j}.wav")
                parts.append(x)
                segments.append(slice(offset, offset + len(x)))
                rows.append((speaker, digit, j in splits[1]))
                offset += len(x)
                parts.append(np.zeros(15360, "f"))
                offset += 15360
            pcm = np.concatenate(parts)
            wavfile.write(d / "in.wav", FS, pcm)

            def run(*cmd):
                subprocess.run([args.binary, *cmd], check=True, stderr=subprocess.PIPE)

            run(
                "analyze",
                d / "in.wav",
                d / "main.capt",
                "--mode",
                "fidelity",
                "--atlas",
                args.atlas,
            )
            for key, out in features.items():
                if key == "input":
                    y = pcm
                else:
                    run("project", d / "main.capt", d / "p.capt", "--mode", key)
                    profile = ["--profile", args.profile] if args.profile else []
                    run("render", d / "p.capt", d / "out.wav", *profile)
                    y = audio(d / "out.wav")
                out.extend(descriptor(y[s]) for s in segments)
    who, digits, train = map(np.asarray, zip(*rows))
    report = {
        "speakers": len(speakers),
        "test_indices": list(splits[0]),
        "train_indices": list(splits[1]),
        "test_count": int((~train).sum()),
        "train_count": int(train.sum()),
        "speaker_chance": 1 / len(speakers),
    }
    for key, x in features.items():
        x = np.asarray(x)
        same = classify(x, train, digits)
        other = np.zeros(len(rows), bool)
        for s in speakers:
            fit = train & (who != s)
            test = ~train & (who == s)
            keep = fit | test
            other[test] = classify(x[keep], fit[keep], digits[keep])
        attacker = identify(x, train, who)
        report[key] = {
            "seen_speakers_digit_accuracy": same.mean(),
            "held_out_per_speaker": [
                float(other[(who == s) & ~train].mean()) for s in speakers
            ],
            "held_out_speaker_digit_accuracy": other[~train].mean(),
            "speaker_identification": attacker["identification"],
            "speaker_eer": attacker["eer"],
        }
    return report


def audio8(path):
    sr, x = wavfile.read(path)
    if sr != 8000 or x.dtype != np.int16:
        raise ValueError("expected FSDD 8 kHz PCM16")
    y = signal.resample_poly(x.astype("f") / 32768, 6, 1)
    return y / max(1.0, np.max(abs(y)) * 1.01)


if __name__ == "__main__":
    ap = argparse.ArgumentParser()
    ap.add_argument("corpus", type=Path)
    ap.add_argument("atlas", type=Path)
    ap.add_argument(
        "--profile", type=Path, help="use one enrolled target for all speakers"
    )
    ap.add_argument("--binary", type=Path, default=ROOT / "build/capt")
    ap.add_argument("--test-start", type=int, default=0)
    ap.add_argument("--train-start", type=int, default=5)
    ap.add_argument("--train", type=int, choices=range(1, 46), default=5)
    ap.add_argument(
        "--modes",
        nargs="+",
        choices=["fidelity", "balanced", "strong"],
        default=["fidelity", "balanced", "strong"],
    )
    print(json.dumps(trial(ap.parse_args()), indent=2))
