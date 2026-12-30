"""Rebuild the optional Tiny examples from the separate training recordings."""

import argparse
import json
from pathlib import Path
from time import perf_counter

import numpy as np
from scipy.io import wavfile

from .audio import FS, Stream, pcm, read, reference
from .engine import Engine
from .models import DEFAULT

ROOT = Path(__file__).resolve().parents[2]
EXAMPLES = ROOT / "examples/listening"


def generate(models, output):
    data = json.loads((EXAMPLES / "sentences.json").read_text())
    clips = reference(EXAMPLES / "enrollment.json")
    t = perf_counter()
    engine = Engine(models)
    times = {"startup_s": perf_counter() - t}
    for preset in ("quality", "fast"):
        fast = preset == "fast"
        t = perf_counter()
        engine.enroll(clips, FS, fast=fast)
        results = {"enroll_s": perf_counter() - t, "examples": {}}
        times[preset] = results
        for name, meta in data.items():
            folder = output / name
            folder.mkdir(exist_ok=True, parents=True)
            for prefix in (
                ["", "other-"] if "other_speaker" in meta and not fast else [""]
            ):
                source = read(EXAMPLES / name / (prefix + "original.wav"))
                t = perf_counter()
                stream = Stream(engine, 3 if fast else 4, 0 if fast else 0.4, 73)
                audio = pcm(stream.push(source, final=True))
                secs = perf_counter() - t
                if (
                    len(audio) != len(source)
                    or np.max(np.abs(audio.astype(int))) >= 32767
                    or audio.std() < 1
                ):
                    raise ValueError(f"Bad conversion in {name}")
                path = folder / (
                    prefix + ("quality-fast.wav" if fast else "quality.wav")
                )
                wavfile.write(path, FS, audio)
                results["examples"][name + ("-other" if prefix else "")] = {
                    "seconds": len(source) / FS,
                    "compute_s": secs,
                }
                print(path, round(secs, 3), flush=True)
    return times


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--models", type=Path, default=DEFAULT)
    parser.add_argument("--output", type=Path, default=ROOT / "build/quality-examples")
    args = parser.parse_args()
    report = generate(args.models, args.output)
    (args.output / "timing.json").write_text(json.dumps(report, indent=2) + "\n")
