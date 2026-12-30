"""Independent checks on published WAVs. Evaluation models never enter conversion."""

import argparse
import json
import re
from functools import lru_cache
from pathlib import Path

import numpy as np

from .audio import FS, read, reference
from .engine import fbank, resample
from .examples import EXAMPLES
from .models import digest, download

# The converter never calls this installer.
SPEAKER = "https://huggingface.co/onnx-community/wespeaker-voxceleb-resnet34-LM/resolve/6a61a1833ff2583aabeba044f5c8221f00b67ceb/onnx/model.onnx"
DNS = "https://raw.githubusercontent.com/microsoft/DNS-Challenge/82f1b17e7776a43eee395d0f45bae8abb700ad00/DNSMOS/DNSMOS/sig_bak_ovr.onnx"
ASR = "https://huggingface.co/Systran/faster-whisper-base.en/resolve/3d3d5dee26484f91867d81cb899cfcf72b96be6c/"
ASSETS = {
    "wespeaker.onnx": (
        SPEAKER,
        "3955447b0499dc9e0a4541a895df08b03c69098eba4e56c02b5603e9f7f4fcbb",
    ),
    "dns.onnx": (
        DNS,
        "269fbebdb513aa23cddfbb593542ecc540284a91849ac50516870e1ac78f6edd",
    ),
    "whisper/config.json": (
        ASR + "config.json",
        "f3bc3821e9fc76a27bae538e11ae5b677dcdd352b4600429ce7951d398569aeb",
    ),
    "whisper/model.bin": (
        ASR + "model.bin",
        "2a166925539a16005f14ff328359f9b9adb9dc4fb631bb3b227526862e93e2ef",
    ),
    "whisper/vocabulary.txt": (
        ASR + "vocabulary.txt",
        "ff77588746d3a2595d32ab5b69ffd7b95ce2441ac57533cb66fc3eb575a115cf",
    ),
    "whisper/tokenizer.json": (
        ASR + "tokenizer.json",
        "929c5252409436dce1b38a75d1abbcb5e132d170d8e324e4e04ed915fa2d22df",
    ),
}


def assets(folder, install):
    for name, (url, sha) in ASSETS.items():
        path = folder / name
        if path.is_file() and digest(path) == sha:
            continue
        if not install:
            raise ValueError(
                f"Missing or corrupt {name}. Use --install to fetch checksummed evaluation models."
            )
        path.parent.mkdir(exist_ok=True, parents=True)
        path.write_bytes(download(url, sha, 155000000))


def words(text):
    return re.findall("[a-z0-9']+", text.lower().replace("20th", "twentieth"))


def distance(a, b):
    row = list(range(len(b) + 1))
    for i, x in enumerate(a, 1):
        nxt = [i]
        for j, y in enumerate(b, 1):
            nxt.append(min(row[j] + 1, nxt[-1] + 1, row[j - 1] + int(x != y)))
        row = nxt
    return row[-1]


def summary(rows):
    result = {}
    for mode in sorted(set.intersection(*(set(row) for row in rows))):
        records = [row[mode] for row in rows]
        result[mode] = {
            k: round(float(np.mean([r[k] for r in records])), 4)
            for k in (
                "target_cosine",
                "source_cosine",
                "dnsmos_overall",
                "dnsmos_signal",
            )
        }
        result[mode]["word_errors"] = sum(r["errors"] for r in records)
        result[mode]["words"] = sum(r["words"] for r in records)
    return result


def measure(folder, examples):
    import onnxruntime as ort
    from faster_whisper import WhisperModel

    opt = ort.SessionOptions()
    opt.intra_op_num_threads = 1

    def session(name):
        return ort.InferenceSession(
            str(folder / name), opt, providers=["CPUExecutionProvider"]
        )

    speaker = session("wespeaker.onnx")
    dns = session("dns.onnx")
    whisper = WhisperModel(
        str(folder / "whisper"),
        device="cpu",
        compute_type="int8",
        cpu_threads=1,
        local_files_only=True,
    )

    def embedding(x):
        features = fbank(x * 32768, "hamming")
        v = speaker.run(None, {"input_features": features})[0][0]
        return v / np.linalg.norm(v)

    def load(path):
        return resample(read(path), FS, 16000)

    ref = embedding(resample(reference(EXAMPLES / "enrollment.json"), FS, 16000))

    @lru_cache(maxsize=128)
    def metrics(path):
        x = load(path)
        # Deterministic first 9.01 s of cyclic audio, even for short samples.
        s, _, o = dns.run(None, {"input_1": np.resize(x, 144160)[None]})[0][0]
        segments, _ = whisper.transcribe(
            np.pad(x, 4000),
            language="en",
            beam_size=3,
            temperature=0,
            without_timestamps=True,
            condition_on_previous_text=False,
        )
        text = "".join(seg.text for seg in segments).strip()
        return (
            embedding(x),
            text,
            float(np.polyval([-0.08397278, 1.22083953, 0.0052439], s)),
            float(np.polyval([-0.06766283, 1.11546468, 0.04602535], o)),
        )

    rows = {}
    for name, meta in json.loads((EXAMPLES / "sentences.json").read_text()).items():
        for alt in (False, True) if "other_speaker" in meta else (False,):
            prefix = "other-" if alt else ""
            orig = EXAMPLES / name / (prefix + "original.wav")
            target = EXAMPLES / name / "target.wav"
            source = metrics(orig)[0]
            row = {}
            files = {
                "original": orig,
                "target": target,
                "DSP": EXAMPLES / name / (prefix + "transformation.wav"),
                "Quality": examples / name / (prefix + "quality.wav"),
            }
            if not alt:
                files["Fast"] = examples / name / "quality-fast.wav"
                if "other_speaker" in meta:
                    files["Seed-VC v2"] = EXAMPLES / name / "seed-v2.wav"
            for mode, path in files.items():
                v, transcript, sig, ovr = metrics(path)
                ref_words = words(meta["title"])
                row[mode] = {
                    "transcript": transcript,
                    "errors": distance(ref_words, words(transcript)),
                    "words": len(ref_words),
                    "target_cosine": float(v @ ref),
                    "source_cosine": float(v @ source),
                    "dnsmos_signal": sig,
                    "dnsmos_overall": ovr,
                    "sha256": digest(path),
                }
            rows[name + ("-other" if alt else "")] = row
    return {
        "three_matched": summary([v for v in rows.values() if "Seed-VC v2" in v]),
        "six_primary": summary([v for v in rows.values() if "Fast" in v]),
        "all_nine": summary(list(rows.values())),
        "cases": rows,
    }


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--models", type=Path, default=Path("build/evaluation"))
    parser.add_argument("--examples", type=Path, default=EXAMPLES)
    parser.add_argument(
        "--install", action="store_true", help="fetch missing evaluation models"
    )
    args = parser.parse_args()
    assets(args.models, args.install)
    print(json.dumps(measure(args.models, args.examples), indent=2, allow_nan=False))
