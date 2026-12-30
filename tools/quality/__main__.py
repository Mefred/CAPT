"""Training-free speech conversion. Use only voices you have permission to use."""

import argparse
import json
import sys
from pathlib import Path
from time import perf_counter

import numpy as np
from scipy.io import wavfile

from .audio import FS, Stream, pcm, read, reference
from .engine import Engine
from .models import DEFAULT, install


def parser():
    cli = argparse.ArgumentParser(prog="python -m tools.quality", description=__doc__)
    cli.add_argument(
        "--models",
        type=Path,
        default=DEFAULT,
        help="local Seed-VC Tiny graph directory",
    )
    commands = cli.add_subparsers(dest="action", required=True)
    commands.add_parser("install", help="download and verify the pinned models once")
    commands.add_parser(
        "optimize", help="build an optional int8 CPU cache from installed models"
    )
    for act, desc in [
        ("convert", "WAV to 48 kHz mono WAV"),
        ("stream", "stdin to stdout, raw 48 kHz mono signed 16-bit little-endian PCM"),
    ]:
        p = commands.add_parser(act, help=desc)
        if act == "convert":
            p.add_argument("source", type=Path)
            p.add_argument("output", type=Path)
        p.add_argument(
            "--reference",
            type=Path,
            required=True,
            help="authorized reference WAV or CAPT enrollment manifest",
        )
        p.add_argument(
            "--preset",
            choices=["quality", "fast"],
            default="fast" if act == "stream" else "quality",
        )
        p.add_argument("--device", choices=["cpu", "cpu-int8", "cuda"], default="cpu")
        p.add_argument("--threads", type=int, default=2)
        p.add_argument(
            "--block-ms",
            type=int,
            default=800 if act == "stream" else 10000,
            help="output per chunk, 160–12000 ms plus 120 ms lookahead",
        )
        p.add_argument("--steps", type=int, help="override flow step count (1–50)")
        p.add_argument("--seed", type=int, default=73)
    return cli


def pipe(stream):
    # A read can end mid-sample on a pipe. Do not lose bytes or silently round EOF.
    residual = b""
    total = 0
    processed = 0.0
    while True:
        data = sys.stdin.buffer.read1(9600)
        chunk = residual + data
        end = len(chunk) // 2 * 2
        residual = chunk[end:]
        if not data and residual:
            raise ValueError("Truncated final PCM sample")
        t = perf_counter()
        y = stream.push(
            np.frombuffer(chunk[:end], "<i2").astype(np.float32) / 32768, final=not data
        )
        processed += perf_counter() - t
        if len(y):
            if not total:
                print(
                    f"First block computed in {processed * 1000:.0f} ms after buffering.",
                    file=sys.stderr,
                    flush=True,
                )
            sys.stdout.buffer.write(pcm(y).tobytes())
            sys.stdout.buffer.flush()
            total += len(y)
        if not data:
            if total:
                print(
                    f"Conversion time / audio duration = {processed * FS / total:.3f}",
                    file=sys.stderr,
                )
            return total


def main(args):
    if args.action == "optimize":
        from .optimize import optimize

        optimize(args.models)
        return
    if args.action == "install":
        install(args.models)
        print(f"Models verified in {args.models}")
        return
    if not 1 <= args.threads <= 64:
        raise ValueError("Expected 1–64 threads")
    ref = reference(args.reference)
    if args.action == "convert":
        if args.output.resolve() in (args.source.resolve(), args.reference.resolve()):
            raise ValueError("Use a separate output file")
        x = read(args.source)
    start = perf_counter()
    engine = Engine(args.models, args.threads, args.device)
    startup = perf_counter() - start
    start = perf_counter()
    engine.enroll(ref, FS, fast=args.preset == "fast")
    preparation = perf_counter() - start
    fast = args.preset == "fast"
    steps = (3 if fast else 4) if args.steps is None else args.steps
    stream = Stream(engine, steps, 0 if fast else 0.4, args.seed, args.block_ms)
    print(
        f"Ready. Model startup {startup:.2f}s, reference {preparation:.2f}s, {steps} steps.",
        file=sys.stderr,
        flush=True,
    )
    start = perf_counter()
    if args.action == "stream":
        total = pipe(stream)
    else:
        y = stream.push(x, final=True)
        total = len(y)
        wavfile.write(args.output, FS, pcm(y))
    print(
        json.dumps(
            {
                "seconds": round(total / FS, 4),
                "blocks": stream.index,
                "elapsed_s": round(perf_counter() - start, 4),
            }
        ),
        file=sys.stderr,
    )


if __name__ == "__main__":
    cli = parser()
    try:
        main(cli.parse_args())
    except (ValueError, OSError, KeyError, ImportError) as exc:
        cli.error(str(exc))
