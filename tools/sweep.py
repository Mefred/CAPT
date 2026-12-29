"""Run matched decoder, screen, privacy and renderer comparisons."""

import argparse
import json
import subprocess
from pathlib import Path

import numpy as np
from acoustics import ROOT
from evaluate import compare, events, packets


def run(args):
    args.dest.mkdir(parents=True, exist_ok=True)

    def command(*items):
        return subprocess.run(
            [ROOT / "build/capt", *items], capture_output=True, check=True, text=True
        ).stderr.strip()

    opts = ["--atlas", args.atlas, "--mode", "fidelity", "--seed", "73"]
    if args.sing:
        opts.append("--sing")
    profile = ["--profile", args.profile] if args.profile else []
    report = {}

    def result(name, stream, settings):
        out = args.dest / (name + ".wav")
        render_log = command("render", stream, out, *profile, *settings)
        report[name] = {"metrics": compare(args.source, out), "render": render_log}

    reference = None
    for kind, settings in [
        ("diverse", []),
        ("fixed", ["--decoder", "fixed"]),
        ("greedy", ["--decoder", "greedy"]),
        ("partial", ["--decoder", "partial"]),
        ("screen", ["--no-refine"]),
        ("no_adapt", ["--no-adapt"]),
        ("classic", ["--classic"]),
        ("discrete", ["--discrete"]),
        ("dense", ["--reference"]),
    ]:
        stream = args.dest / (kind + ".capt")
        trace = args.dest / (kind + ".private.csv")
        stats = command(
            "analyze", args.source, stream, *opts, "--trace", trace, *settings
        )
        result(kind, stream, [])
        report[kind]["analysis"] = stats
        if args.annotations:
            report[kind]["events"] = events(stream, trace, args.annotations)
        row = packets(stream)
        if reference is None:
            reference = row
        report[kind]["event_and_place_agreement_with_diverse"] = float(
            np.mean(
                (
                    (row["flags"].astype(int) & 0x3FFF)
                    == (reference["flags"].astype(int) & 0x3FFF)
                )
                & (row["place"] == reference["place"])
            )
        )
    best = args.dest / "diverse.capt"
    for mode in ("balanced", "strong"):
        stream = args.dest / (mode + ".capt")
        command("project", best, stream, "--mode", mode)
        result(mode, stream, [])
    for opt in (
        "no-primitives",
        "pure-primitives",
        "no-dynamics",
        "no-micro",
        "no-residuals",
        "glottal-noise",
        "formants",
    ):
        result(opt, best, ["--" + opt])
    (args.dest / "comparison.json").write_text(
        json.dumps(report, indent=2, allow_nan=False) + "\n"
    )


if __name__ == "__main__":
    ap = argparse.ArgumentParser()
    ap.add_argument("source", type=Path)
    ap.add_argument("atlas", type=Path)
    ap.add_argument("dest", type=Path)
    ap.add_argument("--annotations", type=Path)
    ap.add_argument("--profile", type=Path)
    ap.add_argument("--sing", action="store_true")
    run(ap.parse_args())
