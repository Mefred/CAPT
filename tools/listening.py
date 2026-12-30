"""Regenerate or verify the licensed speech comparisons with the CAPT CLI."""

import argparse
import hashlib
import json
import subprocess
import tempfile
from pathlib import Path

import numpy as np
from acoustics import FS, ROOT, measure
from enroll import compile_profile
from evaluate import voiced
from scipy.io import wavfile

SAMPLES = ROOT / "examples/listening"
SENTENCES = json.loads((SAMPLES / "sentences.json").read_text(encoding="utf-8"))
CASES = tuple(SENTENCES)
MODES = {
    "balanced": "transformation.wav",
    "fidelity": "transformation-fidelity.wav",
    "strong": "transformation-strong.wav",
}


def pcm(path):
    rate, x = wavfile.read(path)
    if rate != FS or x.dtype != np.int16 or x.ndim != 1 or not len(x):
        raise ValueError(f"Expected nonempty 48 kHz mono PCM16 in {path}")
    if np.std(x) < 1 or np.max(np.abs(x.astype(float))) >= 32767:
        raise ValueError(f"Silent or full-scale audio in {path}")
    return x


def sequence(clips):
    # Apply a single attenuation per excerpt. Retain dynamics and leave
    # headroom even when the raw outputs have very different crest factors.
    rms = [np.sqrt(np.mean(x.astype(float) ** 2)) for x in clips]
    level = min(
        r * min(1.0, 0.8 * 32767 / np.max(np.abs(x.astype(float))))
        for x, r in zip(clips, rms)
    )
    pieces = []
    for x, r in zip(clips, rms):
        if pieces:
            pieces.append(np.zeros(FS // 2, dtype="<i2"))
        pieces.append(np.rint(x * (level / r)).astype("<i2"))
    return np.concatenate(pieces)


def check(case):
    # CMU speakers do not always share utterance IDs. Pin verified readings.
    for name, expected in SENTENCES[case.name]["recordings"].items():
        if hashlib.sha256((case / name).read_bytes()).hexdigest() != expected:
            raise ValueError(f"Changed human recording in {case.name}/{name}")
    target = pcm(case / "target.wav")
    source = pcm(case / "original.wav")
    results = [pcm(case / f) for f in MODES.values()]
    previous = pcm(case / "previous.wav")
    classic = pcm(case / "classic.wav")
    if (
        hashlib.sha256((case / "previous.wav").read_bytes()).hexdigest()
        != SENTENCES[case.name]["previous_sha256"]
    ):
        raise ValueError(f"Changed d3bd545 reference in {case.name}")
    if any(len(x) != len(source) for x in [previous, classic, *results]):
        raise ValueError(f"Changed source duration in {case.name}")
    if len({x.tobytes() for x in [source, target, *results]}) != 2 + len(results):
        raise ValueError(f"Duplicate recordings in {case.name}")
    if not np.array_equal(
        pcm(case / "listen.wav"), sequence([target, source, results[0]])
    ):
        raise ValueError(f"Incorrect listening sequence in {case.name}")

    if np.array_equal(previous, results[0]) or not np.array_equal(
        pcm(case / "before-after.wav"), sequence([previous, results[0]])
    ):
        raise ValueError(f"Incorrect before-and-after comparison in {case.name}")

    meta = SENTENCES[case.name]
    if "other_speaker" in meta:
        other = pcm(case / "other-original.wav")
        alternate = pcm(case / "other-transformation.wav")
        prior = case / "other-previous.wav"
        if (
            hashlib.sha256(prior.read_bytes()).hexdigest()
            != meta["other_previous_sha256"]
        ):
            raise ValueError(f"Changed alternate reference in {case.name}")
        if len(other) != len(alternate) or len(pcm(prior)) != len(other):
            raise ValueError(f"Changed alternate duration in {case.name}")
        if np.array_equal(other, alternate) or np.array_equal(source, other):
            raise ValueError(f"Duplicate alternate recording in {case.name}")
        by_speaker = {meta["speaker"]: results[0], meta["other_speaker"]: alternate}
        expected = sequence([target, by_speaker["BDL"], by_speaker["AWB"]])
        if not np.array_equal(pcm(case / "same-target.wav"), expected):
            raise ValueError(f"Incorrect same-target comparison in {case.name}")

    quality = pcm(case / "quality.wav")
    fast = pcm(case / "quality-fast.wav")
    if (
        any(len(x) != len(source) for x in (quality, fast))
        or len({x.tobytes() for x in (source, target, results[0], quality, fast)}) != 5
    ):
        raise ValueError(f"Wrong length or repeated speech in {case.name}")
    if not np.array_equal(
        pcm(case / "quality-listen.wav"), sequence([target, source, quality])
    ):
        raise ValueError(f"Incorrect Quality listening sequence in {case.name}")
    if "other_speaker" in meta:
        second = pcm(case / "other-quality.wav")
        benchmark = pcm(case / "seed-v2.wav")
        if (
            len(second) != len(other)
            or len(benchmark) != len(source)
            or np.array_equal(quality, benchmark)
        ):
            raise ValueError(f"Invalid benchmark audio in {case.name}")
        voices = {meta["speaker"]: quality, meta["other_speaker"]: second}
        if not np.array_equal(
            pcm(case / "quality-same-target.wav"),
            sequence([target, voices["BDL"], voices["AWB"]]),
        ):
            raise ValueError(f"Incorrect two-speaker Quality sequence in {case.name}")
        if not np.array_equal(
            pcm(case / "compare-v2.wav"), sequence([target, benchmark, quality])
        ):
            raise ValueError(f"Incorrect benchmark sequence in {case.name}")

    def median_hz(x):
        obs = measure(x.astype("f") / 32768)
        pitches = obs[voiced(obs), 1]
        if not pitches.size:
            raise ValueError(f"No voiced frames in {case.name}")
        return round(float(np.median(pitches)), 1)

    print(
        case.name,
        "samples",
        len(source),
        "median Hz (target, original, balanced, fidelity, strong)",
        [median_hz(x) for x in (target, source, *results)],
    )


def generate(case, directory, profile, atlas, write):
    def capt(*args):
        subprocess.run([ROOT / "build/capt", *args], check=True)

    original = case / "original.wav"
    common = ["--atlas", atlas, "--seed", "73"]
    fine = directory / "fidelity.capt"
    capt("analyze", original, fine, *common, "--mode", "fidelity")
    for mode, name in MODES.items():
        stream = directory / f"{mode}.capt"
        if mode != "fidelity":
            capt("project", fine, stream, "--mode", mode)
        capt("render", stream, directory / "replay.wav", "--profile", profile)
        capt(
            "convert",
            original,
            directory / name,
            *common,
            "--profile",
            profile,
            "--mode",
            mode,
        )
        if (directory / name).read_bytes() != (directory / "replay.wav").read_bytes():
            raise ValueError(f"Replay mismatch for {case.name}/{mode}")
    wavfile.write(
        directory / "listen.wav",
        FS,
        sequence(
            [
                pcm(case / "target.wav"),
                pcm(original),
                pcm(directory / MODES["balanced"]),
            ]
        ),
    )
    baseline = directory / "classic.wav"
    capt("convert", original, baseline, *common, "--classic", "--profile", profile)
    if baseline.read_bytes() != (case / "classic.wav").read_bytes():
        raise ValueError(f"Classic output drifted for {case.name}")
    wavfile.write(
        directory / "before-after.wav",
        FS,
        sequence([pcm(case / "previous.wav"), pcm(directory / MODES["balanced"])]),
    )
    names = [*MODES.values(), "listen.wav", "before-after.wav"]
    meta = SENTENCES[case.name]
    if "other_speaker" in meta:
        other = case / "other-original.wav"
        alternate = directory / "other-transformation.wav"
        stream = directory / "other.capt"
        args = [*common, "--mode", "balanced"]
        capt("analyze", other, stream, *args)
        capt("render", stream, directory / "replay.wav", "--profile", profile)
        capt("convert", other, alternate, *args, "--profile", profile)
        if alternate.read_bytes() != (directory / "replay.wav").read_bytes():
            raise ValueError(f"Alternate replay mismatch for {case.name}")
        by_speaker = {
            meta["speaker"]: pcm(directory / MODES["balanced"]),
            meta["other_speaker"]: pcm(alternate),
        }
        wavfile.write(
            directory / "same-target.wav",
            FS,
            sequence([pcm(case / "target.wav"), by_speaker["BDL"], by_speaker["AWB"]]),
        )
        names.extend(["other-transformation.wav", "same-target.wav"])
    for name in names:
        result = (directory / name).read_bytes()
        if write:
            (case / name).write_bytes(result)
        elif (case / name).read_bytes() != result:
            raise ValueError(f"Different from checked-in audio: {case.name}/{name}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--write", action="store_true", help="replace the generated WAVs")
    mode.add_argument(
        "--audio-only",
        action="store_true",
        help="check the shipped clips without an atlas",
    )
    args = parser.parse_args()
    cases = [SAMPLES / name for name in CASES]
    manifest = SAMPLES / "enrollment.json"
    for row in json.loads(manifest.read_text())["recordings"]:
        path = (SAMPLES / row["file"]).resolve()
        if path.parent != SAMPLES / "training" or row["split"] != "train":
            raise ValueError("Only the separate target enrollment set may be fitted")
        pcm(path)
    if not args.audio_only:
        atlas = ROOT / "build/full.atlas"
        if not atlas.is_file():
            parser.error("Build the 32,768-node atlas with make atlas first")
        with tempfile.TemporaryDirectory(dir=ROOT / "build") as temp:
            directory = Path(temp)
            profile = directory / "target.voice"
            stats = compile_profile(manifest, profile, 1.0)
            print(json.dumps(stats, indent=2))
            if (
                not stats["pulses"]
                or not stats["bursts"]
                or not stats["voiced_intervals"]
            ):
                raise ValueError("Target calibration lost its excitation bank")
            for case in cases:
                generate(case, directory, profile, atlas, args.write)
    for case in cases:
        check(case)


if __name__ == "__main__":
    main()
