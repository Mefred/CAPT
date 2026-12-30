"""Measure warmed conversion on a continuous stream of nine licensed readings."""

import argparse
import json
from pathlib import Path
from time import perf_counter

import numpy as np
from scipy.io import wavfile

from .audio import FS, Stream, pcm, read, reference
from .engine import Engine
from .examples import EXAMPLES
from .models import DEFAULT


def recordings():
    clips = []
    for name, meta in json.loads((EXAMPLES / "sentences.json").read_text()).items():
        for prefix in ["", "other-"] if "other_speaker" in meta else [""]:
            if clips:
                clips.append(np.zeros(FS // 4, dtype=np.float32))
            clips.append(read(EXAMPLES / name / (prefix + "original.wav")))
    return np.concatenate(clips)


def benchmark(engine, source, block_ms, steps):
    # Feed 20 ms at a time with no sleeps. Combine the compute timings with a
    # nominal capture clock. Neither driver buffering nor device I/O is included.
    s = Stream(engine, steps, 0, 73, block_ms)
    outputs = []
    elapsed = 0.0
    completion = 0.0
    blocks = []
    emitted = 0
    for i in range(0, len(source), 960):
        chunk = source[i : i + 960]
        end = i + len(chunk)
        start = perf_counter()
        y = s.push(chunk, final=end == len(source))
        duration = perf_counter() - start
        elapsed += duration
        completion = max(completion, end / FS) + duration
        if len(y):
            outputs.append(y)
            blocks.append(
                {"compute_s": duration, "ready_s": completion, "offset_s": emitted / FS}
            )
            emitted += len(y)
    if emitted != len(source):
        raise ValueError("Stream changed input duration")
    delay = max(b["ready_s"] - b["offset_s"] for b in blocks)
    return np.concatenate(outputs), {
        "block_ms": block_ms,
        "steps": steps,
        "seconds": len(source) / FS,
        "compute_s": elapsed,
        "rtf": elapsed * FS / len(source),
        "first_output_s": blocks[0]["ready_s"],
        "uninterrupted_start_s": delay,
        "blocks": blocks,
    }


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--models", type=Path, default=DEFAULT)
    p.add_argument("--output", type=Path, default=Path("build/stream-benchmark"))
    p.add_argument("--device", choices=["cpu", "cpu-int8", "cuda"], default="cpu")
    p.add_argument("--threads", type=int, default=2)
    p.add_argument("--steps", type=int, default=3)
    p.add_argument("--block-ms", type=int, default=800)
    args = p.parse_args()
    src = recordings()
    ref = reference(EXAMPLES / "enrollment.json")
    t = perf_counter()
    engine = Engine(args.models, args.threads, args.device)
    engine.enroll(ref, FS, fast=True)
    startup = perf_counter() - t
    audio, data = benchmark(engine, src, args.block_ms, args.steps)
    data.update(
        device=args.device, threads=args.threads, startup_including_reference_s=startup
    )
    args.output.mkdir(parents=True, exist_ok=True)
    (args.output / "timing.json").write_text(json.dumps(data, indent=2) + "\n")
    wavfile.write(args.output / "converted.wav", FS, pcm(audio))
    print(json.dumps({k: v for k, v in data.items() if k != "blocks"}, indent=2))
