"""Exercise the optional runtime contract without network access or neural weights."""

import json
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

import numpy as np
from scipy.io import wavfile

from tools.quality import models
from tools.quality.audio import FS, Stream, align, pcm, read, reference
from tools.quality.engine import HOP, RATE, Engine, fbank, mel, resample
from tools.quality.evaluate import distance, words


class Echo:
    def __init__(self):
        self.sizes = []

    def render(self, x, sr, steps, cfg, seed, skip):
        self.sizes.append(len(x))
        return resample(x, sr, RATE)[skip * HOP :]


class GraphTest(Engine):
    """Test the actual conditioning and flow loop with shape-checked graph doubles."""

    def __init__(self):
        self.seen = []
        self.stats = {}

    def run(self, name, **feeds):
        self.seen.append(name)
        if name == "xlsr12_A_fp16":
            return feeds["input_values"][:, ::320, None]
        if name == "xlsr12_B_fp16":
            return np.repeat(feeds["h_in"], 1024, axis=2)
        if name == "campplus":
            assert feeds["input"].shape[-1] == 80
            return np.ones((1, 192), np.float32)
        if name == "lenreg":
            return np.zeros((1, feeds["ylens"][0], 384), np.float32)
        if name == "dit":
            x = feeds["x"]
            assert np.all(x[:, :, : self.prompt.shape[-1]] == 0)
            assert x.shape == feeds["prompt_x"].shape
            assert feeds["mu"].shape == (len(x), x.shape[-1], 384)
            if len(x) == 2:
                assert not np.any(feeds["style"][1]) and not np.any(
                    feeds["prompt_x"][1]
                )
            return np.ones_like(x)
        if name == "f0net":
            return np.full((1, feeds["mel"].shape[2]), 140, np.float32)
        if name == "hift_body":
            assert feeds["theta"].shape == feeds["noise1"].shape
            assert feeds["phase_ini"].shape == (1, 9, 1)
            return feeds["noise1"][:, 0, :]
        raise AssertionError(name)


class QualityTest(unittest.TestCase):
    def test_contract(self):
        rng = np.random.default_rng(2)
        voice = rng.normal(size=FS * 3).astype(np.float32)
        for fast in (True, False):
            engine = GraphTest()
            engine.enroll(voice, FS, fast)
            self.assertEqual(
                engine.prompt.shape[-1], 150 if fast else len(voice) * RATE // FS // HOP
            )
            n = 3 if fast else 4
            kwargs = {"x": voice[:FS], "sr": FS, "steps": n, "cfg": 0 if fast else 0.4}
            y = engine.render(**kwargs)
            self.assertEqual(len(y), round(RATE / HOP) * HOP)
            self.assertTrue(np.array_equal(y, engine.render(**kwargs)))
            self.assertFalse(np.array_equal(y, engine.render(**kwargs, seed=4)))
            self.assertEqual(engine.seen.count("campplus"), 1)
            self.assertEqual(engine.seen.count("dit"), n * 3)
        self.assertTrue(np.isfinite(mel(voice)).all())
        self.assertLess(np.max(np.abs(fbank(voice).mean(1))), 1e-4)

    def test_partitioning(self):
        rng = np.random.default_rng(9)
        x = rng.normal(size=FS * 2 + 881).astype(np.float32) * 0.1
        renderer = Echo()
        s = Stream(renderer, 3, 0, 73, 300)
        expected = s.push(x, True)
        self.assertEqual(len(x), len(expected))
        self.assertLess(max(renderer.sizes), FS)
        s = Stream(Echo(), 3, 0, 73, 300)
        buf = []
        cut = 0
        while cut < len(x):
            chunk = int(rng.integers(1, 5000))
            buf.append(s.push(x[cut : cut + chunk]))
            cut += chunk
        buf.append(s.push([], True))
        self.assertTrue(np.array_equal(np.concatenate(buf), expected))
        with self.assertRaises(ValueError):
            s.push([])
        engine = Echo()
        s = Stream(engine, 2, 0, 0, 160)
        self.assertEqual(len(s.push(np.zeros(s.block + s.future - 1))), 0)
        self.assertEqual(len(s.push([0])), s.block)
        self.assertEqual(len(s.push([], True)), s.future)
        self.assertEqual(engine.sizes, [])

    def test_boundaries(self):
        for n in [0, 1, 120, FS // 2, FS // 2 + 1]:
            y = Stream(Echo(), 2, 0, 1, 480).push(np.full(n, 0.1), True)
            self.assertEqual(len(y), n)
            self.assertTrue(np.isfinite(y).all())
        x = np.random.default_rng(3).normal(size=3000)
        self.assertEqual(align(x[631:931], x, 600, 60), 631)
        for arg in [np.array([np.nan]), np.ones((2, 4))]:
            with self.assertRaises(ValueError):
                Stream(Echo(), 1, 0, 0).push(arg)
        with self.assertRaises(ValueError):
            Stream(Echo(), 0, 0, 0)
        with self.assertRaises(ValueError):
            pcm([np.inf])

    def test_reference_uses_train_only(self):
        with tempfile.TemporaryDirectory() as folder:
            folder = Path(folder)
            x = np.sin(np.arange(16000) * 0.3) * 0.5
            wavfile.write(folder / "tone.wav", 16000, pcm(np.stack([x, x], axis=1)))
            data = {
                "authorized": True,
                "recordings": [
                    {"file": "tone.wav", "split": "train"},
                    {"file": "missing.wav", "split": "test"},
                ],
            }
            path = folder / "manifest.json"
            path.write_text(json.dumps(data))
            self.assertTrue(np.array_equal(reference(path), read(folder / "tone.wav")))
            data["authorized"] = False
            path.write_text(json.dumps(data))
            with self.assertRaises(ValueError):
                reference(path)
            with self.assertRaises(ValueError):
                Engine(folder)

    def test_integrity(self):
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder)
            (path / "file").write_bytes(b"known")
            with patch.dict(
                models.HASHES, {"file": models.digest(path / "file")}, clear=True
            ):
                with patch.object(models, "download", side_effect=AssertionError):
                    models.install(path)
                (path / "file").write_bytes(b"corrupt")
                self.assertEqual(models.missing(path), ["file"])
                with (
                    patch.object(
                        models,
                        "download",
                        side_effect=[
                            json.dumps(
                                {
                                    "models": [
                                        {
                                            "name": "file",
                                            "url": "local",
                                            "sha256": "x",
                                            "bytes": 7,
                                        }
                                    ]
                                }
                            ).encode(),
                            b"invalid",
                        ],
                    ),
                    self.assertRaises(ValueError),
                ):
                    models.install(path)
                self.assertEqual((path / "file").read_bytes(), b"corrupt")

    def test_evaluated_audio(self):
        repo = Path(__file__).resolve().parents[1]
        report = json.loads((repo / "docs/quality-measurements.json").read_text())
        names = {
            "original": "original",
            "target": "target",
            "DSP": "transformation",
            "Quality": "quality",
            "Fast": "quality-fast",
            "Seed-VC v2": "seed-v2",
        }
        for leaf, stats in report["cases"].items():
            name, _, other = leaf.partition("-")
            for mode, record in stats.items():
                prefix = "other-" if other and mode != "target" else ""
                file = (
                    repo / "examples/listening" / name / (prefix + names[mode] + ".wav")
                )
                self.assertEqual(models.digest(file), record["sha256"], str(file))

    def test_word_errors(self):
        self.assertEqual(distance(words("The twentieth!"), words("the 20th")), 0)
        self.assertEqual(
            distance(words("get down and dig in"), words("get down and begin")), 2
        )
