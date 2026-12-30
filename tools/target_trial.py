"""Compare voiced acoustics with separate target readings. Requires praat-parselmouth."""

import itertools
import json
from functools import lru_cache

import numpy as np
import parselmouth
from acoustics import FS
from listening import SAMPLES, SENTENCES, pcm

EDGES = [
    90,
    245,
    420,
    690,
    1000,
    1500,
    2200,
    3200,
    4100,
    5000,
    6000,
    7200,
    9000,
    11000,
    15000,
]


@lru_cache(maxsize=64)
def characteristics(path):
    """Summarize each recording at its own pace, with equal weight per voiced frame."""
    x = pcm(path).astype(float) / 32768
    sound = parselmouth.Sound(x, FS)
    pitch = sound.to_pitch_ac(time_step=0.005, pitch_floor=70, pitch_ceiling=380)
    f0 = pitch.selected_array["frequency"]
    times = pitch.xs()
    centers = np.rint(FS * times).astype(int)
    frames = x[centers[:, None] + np.arange(-900, 900)]
    energy = 20 * np.log10(frames.std(axis=1) + 1e-9)
    voiced = (f0 > 0) & (energy > energy.max() - 23)
    if voiced.sum() < 10:
        raise ValueError(f"Too few voiced frames in {path}")
    harmonicity = sound.to_harmonicity_cc(minimum_pitch=70)
    hnr = np.interp(times, harmonicity.xs(), harmonicity.values[0])
    f = f0[voiced]
    power = abs(np.fft.rfft(frames[voiced] * np.hanning(1800), 4096)) ** 2
    hz = np.fft.rfftfreq(4096, 1 / FS)
    # Measure each harmonic close to the pitch track. Subtract H1 in dB
    # so a constant recording gain cannot influence the comparison.
    harmonics = []
    for order in range(1, 10):
        near = abs(hz - order * f[:, None]) < 0.35 * f[:, None]
        peak = np.max(np.where(near, power, 0), axis=1)
        harmonics.append(10 * np.log10(np.maximum(1e-10, peak)))
    ratios = np.median(np.asarray(harmonics[1:]) - harmonics[0], axis=1)
    bands = np.stack(
        [
            power[:, (hz >= lo) & (hz < hi)].sum(axis=1)
            for lo, hi in itertools.pairwise(EDGES)
        ]
    )
    levels = 10 * np.log10(bands / np.maximum(1e-12, bands.sum(axis=0)) + 1e-10)
    return {
        "pitch_hz": np.percentile(f, [10, 50, 90]),
        "hnr_db": np.percentile(hnr[voiced], [25, 50, 75]),
        "harmonic_db": ratios,
        "voiced_band_db": levels.mean(axis=1),
    }


def difference(a, b):
    x, y = characteristics(a), characteristics(b)
    return {k: float(np.abs(x[k] - y[k]).mean()) for k in x}


def compare(rows):
    return {
        "utterances": rows,
        "mean": {
            mode: {
                metric: float(np.mean([row[mode][metric] for row in rows.values()]))
                for metric in values
            }
            for mode, values in next(iter(rows.values())).items()
        },
    }


def main():
    target_errors, alternate_errors, between = {}, {}, {}
    for name, meta in SENTENCES.items():
        folder = SAMPLES / name
        target = folder / "target.wav"
        files = {
            "original": "original.wav",
            "previous": "previous.wav",
            "balanced": "transformation.wav",
        }
        target_errors[name] = {
            k: difference(folder / v, target) for k, v in files.items()
        }
        if "other_speaker" in meta:
            alternate_errors[name] = {
                k: difference(folder / ("other-" + v), target) for k, v in files.items()
            }
            between[name] = {
                k: difference(folder / ("other-" + v), folder / v)
                for k, v in files.items()
            }
    print(
        json.dumps(
            {
                "band_edges_hz": EDGES,
                "target_difference": compare(target_errors),
                "second_source_target_difference": compare(alternate_errors),
                "between_sources": compare(between),
            },
            indent=2,
            allow_nan=False,
        )
    )


if __name__ == "__main__":
    main()
