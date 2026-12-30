"""Compare speech envelopes using the licensed examples and optional local BDL data."""

import argparse
import io
import itertools
import json
import subprocess
import tempfile
from pathlib import Path

import numpy as np
from acoustics import FS, ROOT
from enroll import compile_profile
from listening import CASES, MODES, SAMPLES, pcm
from pystoi import stoi
from scipy.io import wavfile
from scipy.signal import resample_poly, welch


def score(source, result):
    if len(source) != len(result):
        raise ValueError("changed sample count")
    x, y = (v.astype(float) / 32768 for v in (source, result))
    return float(stoi(x, y, FS, extended=False))


def sentences(archive, start_id, count, previous=None, previous_profile=None):
    # Optional external check. The target is fitted from the same four
    # recordings as in listening.py. No reference performance is provided.
    import pyarrow.parquet as pq

    prompts = [f"bdl-a{i:04d}.wav" for i in range(start_id, start_id + count)]
    table = pq.read_table(
        archive, columns=["file", "audio"], filters=[("file", "in", prompts)]
    )
    by_name = {row["file"]: row["audio"]["bytes"] for row in table.to_pylist()}
    if len(table) != len(prompts) or set(by_name) != set(prompts):
        raise ValueError(
            f"expected each BDL prompt from {prompts[0]} to {prompts[-1]} exactly once"
        )
    clips = []
    bounds = {}
    start = 0
    for name in prompts:
        rate, x = wavfile.read(io.BytesIO(by_name[name]))
        if rate != 16000 or x.dtype != np.int16 or x.ndim != 1:
            raise ValueError(f"unexpected format in {name}")
        y = (
            np.rint(resample_poly(x.astype(float), 3, 1))
            .clip(-32767, 32767)
            .astype("<i2")
        )
        gap = np.zeros(350 * FS // 1000, dtype="<i2")
        clips.extend([y, gap])
        bounds[name] = slice(start, start + len(y))
        start += len(y) + len(gap)
    source = np.concatenate(clips)
    rows = {name: {} for name in prompts}
    with tempfile.TemporaryDirectory(dir=ROOT / "build") as temp:
        d = Path(temp)
        profile = d / "target.voice"
        compile_profile(SAMPLES / "enrollment.json", profile, 1.0)
        wavfile.write(d / "source.wav", FS, source)
        binary = ROOT / "build/capt"
        runs = [("classic", binary, ["--classic"]), ("balanced", binary, [])]
        if previous:
            runs.append(("previous", previous.resolve(), []))
        for key, executable, args in runs:
            subprocess.run(
                [
                    executable,
                    "convert",
                    d / "source.wav",
                    d / "out.wav",
                    "--profile",
                    previous_profile
                    if key == "previous" and previous_profile
                    else profile,
                    "--atlas",
                    ROOT / "build/full.atlas",
                    "--mode",
                    "balanced",
                    "--seed",
                    "73",
                    *args,
                ],
                check=True,
            )
            output = pcm(d / "out.wav")
            if len(output) != len(source):
                raise ValueError("changed sample count")
            for name, part in bounds.items():
                rows[name][key] = score(source[part], output[part])
    return rows


def smoke():
    # Re-render from the originals so a regression in the engine cannot
    # hide behind unchanged example files. CI uses the small starter atlas.
    rows = {}
    with tempfile.TemporaryDirectory(dir=ROOT / "build") as temp:
        d = Path(temp)
        profile = d / "target.voice"
        compile_profile(SAMPLES / "enrollment.json", profile, 1.0)
        for case in CASES:
            source = SAMPLES / case / "original.wav"
            output = d / f"{case}.wav"
            subprocess.run(
                [
                    ROOT / "build/capt",
                    "convert",
                    source,
                    output,
                    "--profile",
                    profile,
                    "--seed",
                    "73",
                    "--mode",
                    "balanced",
                ],
                check=True,
            )
            x, y = pcm(source), pcm(output)
            value = score(x, y)
            _, attack = level_errors(x, y)
            if not attack <= 5.0:
                raise ValueError(f"{case} excessive onset error ({attack:.2f} dB)")
            if not value >= 0.60:
                raise ValueError(f"{case} starter atlas STOI regression ({value:.3f})")
            rows[case] = {"balanced": value}
    return rows


def summarize(rows):
    return {
        "utterances": rows,
        "mean": {
            key: float(np.mean([r[key] for r in rows.values()]))
            for key in next(iter(rows.values()))
        },
    }


OCTAVES = (125, 250, 500, 1000, 2000, 4000, 8000)


def octave_levels(x):
    # Match broad spectral balance across different readings of the same
    # words. This deliberately discards timing and the overall volume.
    f, p = welch(
        x.astype(float), FS, window="hann", nperseg=1920, noverlap=960, nfft=4096
    )
    edges = np.array([*OCTAVES, 16000]) / np.sqrt(2)
    power = np.array(
        [p[(f >= lo) & (f < hi)].sum() for lo, hi in itertools.pairwise(edges)]
    )
    return 10 * np.log10(np.maximum(power / power.sum(), 1e-8))


def target_balance(files):
    rows = {}
    for case in CASES:
        root = SAMPLES / case
        target = octave_levels(pcm(root / "target.wav"))
        rows[case] = {
            key: float(np.mean(np.abs(octave_levels(pcm(root / name)) - target)))
            for key, name in files.items()
        }
    return {"centers_hz": OCTAVES, **summarize(rows)}


def level_errors(x, y):
    """Mean absolute level error in active windows and the first 50 ms of speech."""

    def levels(pcm):
        power = np.square(pcm.astype(float))
        windows = np.lib.stride_tricks.sliding_window_view(power, FS // 50)[
            :: FS // 200
        ]
        return 10 * np.log10(np.maximum(windows.mean(axis=1) / power.mean(), 1e-8))

    a, b = levels(x), levels(y)
    active = a >= a.max() - 30
    # Seven overlapping 20 ms windows at 5 ms spacing span 50 ms.
    start = int(np.argmax(active))
    error = np.abs(a - b)
    return float(error[active].mean()), float(error[start : start + 7].mean())


def pitch_comparison(source, result):
    from parselmouth import Sound

    def pitch(path):
        snd = Sound(pcm(path).astype(float) / 32768, FS)
        return snd.to_pitch_ac(
            time_step=0.0025, pitch_floor=70, pitch_ceiling=400
        ).selected_array["frequency"]

    a, b = pitch(source), pitch(result)
    both = (a > 0) & (b > 0)
    if both.sum() < 2:
        raise ValueError(f"insufficient voiced frames in {result}")
    return {
        "voicing_agreement": float(np.mean((a > 0) == (b > 0))),
        "joint_voiced_frames": int(both.sum()),
        "pitch_hz_correlation": float(np.corrcoef(a[both], b[both])[0, 1]),
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--bdl", type=Path, help="local BDL Parquet file, requires pyarrow"
    )
    parser.add_argument(
        "--previous-binary",
        type=Path,
        help="also convert BDL with a trusted earlier CAPT executable",
    )
    parser.add_argument(
        "--smoke", action="store_true", help="reconvert examples with the starter atlas"
    )
    parser.add_argument(
        "--praat",
        action="store_true",
        help="independent pitch check, requires praat-parselmouth and make demo",
    )
    parser.add_argument(
        "--previous-profile",
        type=Path,
        help="target profile compatible with the earlier executable",
    )
    args = parser.parse_args()
    if args.previous_profile and not args.previous_binary:
        parser.error("--previous-profile requires --previous-binary")
    if args.previous_binary and not args.bdl:
        parser.error("--previous-binary requires --bdl")
    files = {"classic": "classic.wav", "previous": "previous.wav", **MODES}
    results = {}
    levels, attacks = {}, {}
    for case in CASES:
        root = SAMPLES / case
        x = pcm(root / "original.wav")
        results[case], levels[case], attacks[case] = {}, {}, {}
        for key, name in files.items():
            y = pcm(root / name)
            results[case][key] = score(x, y)
            levels[case][key], attacks[case][key] = level_errors(x, y)
    report = {"metric": "STOI", "examples": summarize(results)}
    report["active_level_mae_db"] = summarize(levels)
    report["onset_level_mae_db"] = summarize(attacks)
    report["target_octave_mae_db"] = target_balance(files)
    if args.praat:
        report["praat"] = {}
        for case in CASES:
            root = SAMPLES / case
            report["praat"][case] = {
                k: pitch_comparison(root / "original.wav", root / f)
                for k, f in files.items()
            }
        for x, y in (("trajectory", "demo"), ("held", "held-demo")):
            report["praat"][x] = pitch_comparison(
                ROOT / "build" / f"{x}.wav", ROOT / "build" / f"{y}.wav"
            )
    if args.smoke:
        report["starter"] = summarize(smoke())
    if args.bdl:
        report["bdl"] = summarize(
            sentences(args.bdl, 201, 20, args.previous_binary, args.previous_profile)
        )
        report["bdl_additional"] = summarize(
            sentences(args.bdl, 401, 40, args.previous_binary, args.previous_profile)
        )
    print(json.dumps(report, indent=2, allow_nan=False))


if __name__ == "__main__":
    main()
