"""Create an independently specified, hop-aligned performance for renderer tests."""

import argparse
import json
import struct
import subprocess
from pathlib import Path

import numpy as np
from acoustics import ROOT, F, I, anchor, lib

lib.capt_packet.argtypes = (
    I,
    F,
    np.ctypeslib.ndpointer(dtype=np.uint8, flags="C_CONTIGUOUS"),
)


def drive(script, dest):
    data = json.loads(script.read_text())
    sequence = 0
    frames = sum(row["hops"] for row in data["events"])
    if frames <= 0:
        raise ValueError("empty score")
    with dest.open("wb") as out:
        out.write(
            struct.pack(
                "<8s10I",
                b"CAPTDSP3",
                0,
                48000,
                120,
                0x2103,
                3,
                data.get("seed", 1),
                1,
                frames,
                120,
                0,
            )
        )
        hop = 0
        for row in data["events"]:
            label = row["label"]
            if label == "silence":
                q, place, flags = np.zeros(16), 0, 2048
            else:
                q, place, flags = anchor(label)
            flags = row.get("flags", flags)
            m = row.get("regime", 0 if flags & (2 | 4 | 8 | 16 | 2048) else 1)
            if m in (2, 5):
                flags |= 16
            tag = 0 if m in (0, 5) else 3 if m == 4 else row.get("tag", 1)
            if tag:
                flags |= 32
            if row.get("deferred"):
                flags |= 8192
            if flags & 4:
                if row["hops"] != 1:
                    raise ValueError("release triggers occupy exactly one hop")
                sequence = (sequence + 1) % 256
            if row["hops"] <= 0:
                raise ValueError("expected a positive duration")
            for j in range(row["hops"]):
                meta = np.array(
                    [
                        flags,
                        place,
                        m,
                        tag,
                        sequence if flags & 4 else 0,
                        row.get("offset", 0),
                        j == 0 and row.get("phrase", False),
                        hop == frames - 1,
                    ],
                    "i",
                )
                controls = np.array(
                    [*row.get("q", q), *row.get("e", [0] * 6), row.get("pitch", 0)], "f"
                )
                packet = np.zeros(32, "B")
                if controls.shape != (23,) or lib.capt_packet(meta, controls, packet):
                    raise ValueError(f"invalid controls at hop {hop}")
                out.write(struct.pack("<I", hop) + packet.tobytes())
                hop += 1


def factorial(stream, profile):
    for name, opts in [
        ("A", ["--formants", "--no-primitives"]),
        ("B", ["--no-primitives"]),
        ("C", ["--formants"]),
        ("D", []),
    ]:
        subprocess.run(
            [
                ROOT / "build/capt",
                "render",
                stream,
                stream.with_suffix(f".{name}.wav"),
                "--profile",
                profile,
                *opts,
            ],
            check=True,
        )


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("script", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--factorial", type=Path, metavar="PROFILE")
    args = parser.parse_args()
    drive(args.script, args.output)
    if args.factorial:
        factorial(args.output, args.factorial)
