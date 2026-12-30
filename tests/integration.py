"""End-to-end tests use independently specified controls and synthetic audio only."""

import csv
import json
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

import numpy as np
from scipy.io.wavfile import write

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
from acoustics import audio, covariance, measure
from digit_trial import classify, descriptor, partitions
from drive import drive, factorial
from enroll import compile_profile, fit_phonation, segments
from evaluate import compare, events, leakage, packets, privacy, ratings, wer


def run(*args, fail=False):
    result = subprocess.run(
        [ROOT / "build/capt", *map(str, args)],
        capture_output=True,
        text=True,
        check=False,
    )
    if fail:
        assert result.returncode == 1, (args, result.stderr)
    else:
        assert result.returncode == 0, (args, result.stderr)
    return result.stdout


def target_cycle_test():
    # Polarity and microphone gain cannot choose the phase of the
    # target oscillator. Distinct vowel intervals are required.
    rows = []
    for index, freq in enumerate([130.0, 155.0, 185.0, 205.0, 232.0]):
        t = np.arange(5760) / 48000
        x = 0.1 * np.sin(2 * np.pi * freq * t) + 0.04 * np.sin(
            4 * np.pi * freq * t + 0.2
        )
        rows.append(
            {
                "label": "a" if index < 3 else "i",
                "flags": 1024,
                "mode": 1,
                "x": x,
                "measure": measure(x),
                "f": freq,
            }
        )
    tract = [24, 0, 0, 1, 0.993, -0.83]
    a = fit_phonation(rows, tract)
    b = fit_phonation([dict(s, x=-0.5 * s["x"]) for s in rows], tract)
    assert len(a) == 259 and a[0] == 5 and 1 < a[1] <= 7
    np.testing.assert_allclose(a, b, atol=1e-6)
    np.testing.assert_allclose([np.mean(a[3:]), np.std(a[3:])], [0, 1], atol=1e-6)
    assert fit_phonation(rows[2:], tract) == [0]
    assert fit_phonation([dict(s, x=np.zeros_like(s["x"])) for s in rows], tract) == [0]


def test(d):
    target_cycle_test()
    atlas = d / "test.atlas"
    run("atlas", atlas, 128)
    score = d / "trajectory.capt"
    voice = d / "target.voice"
    drive(ROOT / "examples/trajectory.json", score)
    run("render", score, d / "trajectory.wav")
    manifest = d / "enrollment.json"
    data = json.loads((ROOT / "examples/enrollment.json").read_text())
    manifest.write_text(json.dumps(dict(data, recordings=data["recordings"][:1])))
    report = compile_profile(manifest, voice, 1.0)
    assert report["pulses"] and report["bursts"] and report["lag_pairs"][8]
    rows = voice.read_text().splitlines()
    assert rows[0] == "CAPTVOICE5"
    assert rows[3] == "0" and report["voiced_intervals"] == 0
    assert len(rows[2].split()) == 11
    assert np.all(np.isfinite(report["timbre"]))
    legacy = d / "legacy.voice"
    legacy.write_text("\n".join(["CAPTVOICE3", rows[1], *rows[4:]]) + "\n")
    run("render", score, d / "legacy.wav", "--profile", legacy)
    run("render", score, d / "classic.wav", "--profile", voice)
    assert (d / "legacy.wav").read_bytes() == (d / "classic.wav").read_bytes()
    for slot, bad in [(0, "3.01"), (1, "-5.1"), (2, "nan"), (7, "12000"), (10, "0")]:
        values = rows[2].split()
        values[slot] = bad
        broken = d / "broken.voice"
        broken.write_text("\n".join([*rows[:2], " ".join(values), *rows[3:]]))
        run("render", score, d / "bad.wav", "--profile", broken, fail=True)
    v4 = d / "v4.voice"
    v4.write_text("\n".join(["CAPTVOICE4", *rows[1:3], *rows[4:]]) + "\n")
    for line in ["1", "4 1 0.5", "10 nan 0.5", "20 3 1.1", "4 2 .4" + " 0" * 256]:
        broken = d / "broken.voice"
        broken.write_text("\n".join([*rows[:3], line, *rows[4:]]) + "\n")
        run("render", score, d / "bad.wav", "--profile", broken, fail=True)
    # The same annotated vowel cannot provide a cross-vowel estimate.
    train = list(segments(manifest))
    vowel = next(s for s in train if s["label"] == "i")
    assert fit_phonation([vowel] * 5, report["physical"]) == [0]
    # An independent synthetic sequence must have no effect on fitting.
    drive(ROOT / "examples/held.json", d / "held.capt")
    run("render", d / "held.capt", d / "held.wav")
    held = d / "split.json"
    held.write_text(json.dumps(data))
    profile = d / "split.voice"
    result = compile_profile(held, profile, 1.0)
    assert profile.read_bytes() == voice.read_bytes()
    assert result["held_out_scored"] == 4
    for mode in ["default", "base", "local"]:
        assert np.isfinite(result[f"held_out_{mode}_loss"])
    for split, path in [("typo", "held.wav"), ("test", "./trajectory.wav")]:
        data["recordings"][1].update(split=split, file=path)
        held.write_text(json.dumps(data))
        with np.testing.assert_raises(ValueError):
            compile_profile(held, profile, 1.0)
        assert profile.read_bytes() == voice.read_bytes()
    with np.testing.assert_raises(ValueError):
        compile_profile(manifest, d / "trajectory.wav", 1.0)
    factorial(score, voice)
    assert len({score.with_suffix(f".{x}.wav").read_bytes() for x in "ABCD"}) == 4
    src = d / "source.wav"
    pcm = audio(d / "trajectory.wav")
    write(src, 48000, np.r_[pcm, np.zeros(17, "f")])
    trace = d / "trace.private.csv"
    stream = d / "performance.capt"
    wav = d / "converted.wav"
    opts = [
        "--mode",
        "fidelity",
        "--seed",
        76,
        "--atlas",
        atlas,
        "--tail-ms",
        7,
        "--sing",
    ]
    run("analyze", src, stream, *opts, "--trace", trace)
    run("analyze", src, d / "dense", *opts, "--reference")
    assert (d / "dense").read_bytes() == stream.read_bytes()
    (d / "old.atlas").write_bytes(struct.pack("<I", 0x2103))
    run("analyze", src, d / "old", "--atlas", d / "old.atlas", fail=True)
    run("convert", src, wav, *opts, "--profile", voice)
    run("render", stream, d / "v4.wav", "--profile", v4)
    assert (d / "v4.wav").read_bytes() == wav.read_bytes()
    run("render", stream, d / "uncolored.wav", "--profile", legacy)
    assert (d / "uncolored.wav").read_bytes() != wav.read_bytes()
    src.unlink()
    run("render", stream, d / "replayed.wav", "--profile", voice)
    assert wav.read_bytes() == (d / "replayed.wav").read_bytes()
    x = audio(wav)
    assert len(x) == len(pcm) + 17 + 7 * 48 and np.std(x) > 1e-5 and np.max(abs(x)) <= 1
    data = stream.read_bytes()
    assert data[:8] == b"CAPTDSP3" and struct.unpack_from("<I", data, 40)[0] == 17
    assert len(data) == 48 + 36 * (len(pcm) // 120 + 1)
    r = packets(stream)
    assert r["end"].sum() == 1 and r["end"][-1] and 2 in r["tag"]
    t = np.genfromtxt(trace, names=True, delimiter=",")
    assert np.all(t["output"] - t["represented"] == 720)
    assert np.max(t["required"] - t["represented"]) <= 479
    assert np.all(t["attempts"] <= 192) and np.all(t["refined"] == 0)
    assert np.all(t["accepted"] + t["duplicates"] + t["rejected"] == t["attempts"])
    for name, content in [
        ("short", data[:-1]),
        ("extra", data + b"\x00"),
        ("del", data[:48] + data[84:]),
        ("reserved", data[:83] + b"\xff" + data[84:]),
        ("version", b"bad" + data[3:]),
    ]:
        path = d / name
        path.write_bytes(content)
        run("inspect", path, fail=True)
    b = d / "balanced.capt"
    s = d / "strong.capt"
    run("project", stream, b, "--mode", "balanced")
    run("project", stream, s, "--mode", "strong")
    run("project", b, d / "nested", "--mode", "strong")
    assert (d / "nested").read_bytes() == s.read_bytes()
    assert np.all(packets(s)["u"] == -1)
    run("project", s, d / "finer", "--mode", "fidelity", fail=True)
    run("analyze", wav, wav, fail=True)
    for n in [1, 119, 120, 121, 1440]:
        tiny = d / "tiny.wav"
        write(tiny, 48000, np.full(n, 0.12, "f"))
        run("convert", tiny, d / "small.wav", "--atlas", atlas)
        assert len(audio(d / "small.wav")) == n
    write(tiny, 48000, np.zeros(3200, "f"))
    run("convert", tiny, d / "quiet.wav", "--atlas", atlas)
    assert not audio(d / "quiet.wav").any()
    write(tiny, 16000, np.zeros(500, "f"))
    run("convert", tiny, d / "bad.wav", "--atlas", atlas, fail=True)
    for kind in ["greedy", "fixed", "partial", "diverse"]:
        run(
            "analyze",
            wav,
            d / "opt",
            "--atlas",
            atlas,
            "--decoder",
            kind,
            "--no-refine",
            "--no-adapt",
            "--lag",
            0,
        )
    annotations = d / "events.json"
    annotations.write_text(
        json.dumps(json.loads(manifest.read_text())["recordings"][0])
    )
    assert events(stream, trace, annotations)
    assert compare(d / "trajectory.wav", d / "trajectory.wav")["voicing_accuracy"] == 1
    assert leakage(wav, wav)["max_fragment_correlation"] > 0.99
    write(d / "offset.wav", 48000, 0.3 + 0.25 * audio(wav))
    assert leakage(wav, d / "offset.wav")["max_fragment_correlation"] > 0.999
    assert wer(["a", "b"], ["a", "c"]) == 0.5
    (d / "ratings").write_text(
        "listener,speaker,utterance,naturalness,abx\na,b,c,3,1\n"
    )
    assert ratings(d / "ratings")["naturalness"]["mean"] == 3
    run("analyze", d / "held.wav", d / "probe.capt", "--atlas", atlas)
    run("render", d / "probe.capt", d / "probe.wav")
    with (d / "cohort").open("w") as f:
        w = csv.writer(f)
        w.writerow(["speaker", "session", "split", "wav", "packets"])
        for split, items in [
            ("train", [(wav, stream), (d / "trajectory.wav", score)]),
            (
                "test",
                [
                    (d / "probe.wav", d / "probe.capt"),
                    (d / "held.wav", d / "held.capt"),
                ],
            ),
        ]:
            for i, (audiofile, packet) in enumerate(items):
                w.writerow([i, split, split, audiofile.name, packet.name])
    assert privacy(d / "cohort")["balanced_chance"] == 0.5
    with (d / "cohort").open("a") as f:
        csv.writer(f).writerow([1, "different", "test", wav.name, stream.name])
    with np.testing.assert_raises(ValueError):
        privacy(d / "cohort")
    try:
        covariance(np.zeros((4, 32)), 4)
    except ValueError:
        pass
    else:
        raise AssertionError("invalid lag")
    for a, f in [(120, 200), (160, 250), (180, 90), (100, 175)]:
        freq = np.repeat([a, f], 4800)
        tone = (0.3 * np.sin(2 * np.pi * np.cumsum(freq) / 48000)).astype("f")
        pitch = measure(tone)[:, 1]
        assert abs(pitch[-1] / f - 1) < 0.03
    assert partitions(45, 10, 5) == (range(45, 50), range(10, 15))
    for bad in [(1, 5, 5), (0, 5, 46), (-1, 5, 5)]:
        with np.testing.assert_raises(ValueError):
            partitions(*bad)
    x = descriptor(pcm)
    y = descriptor(np.zeros(170))
    assert np.isfinite(y).all()
    assert classify(
        np.stack([x, y, x, y]), np.array([True, True, False, False]), [1, 2, 1, 2]
    ).all()
    print("CAPT enrollment, conversion, replay, evaluation and negative tests passed")


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(dir=ROOT / "build") as tmp:
        test(Path(tmp))
