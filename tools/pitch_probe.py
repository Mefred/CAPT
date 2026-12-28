"""Step changes in synthetic tones, with and without an oracle boundary."""

import json

import numpy as np
from acoustics import FS, measure


def experiment(harmonics=False):
    rng = np.random.default_rng(901)
    result = {}
    for old, new in ((120, 200), (160, 250), (180, 90), (100, 175), (160, 0)):
        boundary = 2880
        t = (np.arange(boundary + 1920) - boundary) / FS
        phase = np.where(t < 0, t * old, t * new)
        hits = np.zeros((2, 6), int)
        for k in range(64):
            angle = 2 * np.pi * (phase + k / 64)
            y = 0.2 * np.sin(angle)
            if harmonics:
                y += 0.11 * np.sin(2 * angle + 0.7) + 0.065 * np.sin(3 * angle - 0.4)
                y += rng.normal(0, 0.003, len(y))
            if not new:
                y[boundary:] = 0
            observed = measure(y)[boundary // 120 :]
            oracle = measure(y[boundary:])
            for i, m in enumerate([observed, oracle]):
                pitch = m[[1, 2, 4, 5, 9, 15], 1]
                hits[i] += np.abs(pitch - new) <= 0.03 * new
        result[f"{old} to {new} Hz"] = {
            "observed": hits[0].tolist(),
            "oracle_reset": hits[1].tolist(),
        }
    return {
        "phases": 64,
        "ms": [5, 7.5, 12.5, 15, 25, 40],
        "top_one_within_three_percent": result,
    }


if __name__ == "__main__":
    results = experiment()
    results["noisy_three_harmonic"] = experiment(True)["top_one_within_three_percent"]
    print(json.dumps(results, indent=2))
