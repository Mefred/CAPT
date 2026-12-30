"""Bundle the licensed speech comparisons as a single local HTML player."""

import base64
import html
import json
import sys
import wave
from array import array
from pathlib import Path

SAMPLES = Path(__file__).resolve().parents[1] / "examples/listening"
PROMPTS = json.loads((SAMPLES / "sentences.json").read_text(encoding="utf-8"))
FILES = {
    "quality": "quality",
    "fast": "quality-fast",
    "previous": "previous",
    "balanced": "transformation",
    "fidelity": "transformation-fidelity",
    "strong": "transformation-strong",
    "original": "original",
    "target": "target",
}


def pack(name):
    tracks = {}
    files = dict(FILES)
    if "other_speaker" in PROMPTS[name]:
        files.update(
            other="other-original",
            converted="other-quality",
            alternate="other-transformation",
            benchmark="seed-v2",
        )
    for key, stem in files.items():
        path = SAMPLES / name / f"{stem}.wav"
        with wave.open(str(path), "rb") as audio:
            if (audio.getframerate(), audio.getnchannels(), audio.getsampwidth()) != (
                48000,
                1,
                2,
            ):
                raise ValueError(f"Unexpected format in {path}")
            pcm = audio.readframes(audio.getnframes())
            if len(pcm) != 2 * audio.getnframes() or not pcm:
                raise ValueError(f"Incomplete track in {path}")
            samples = array("h", pcm)
        if sys.byteorder != "little":
            samples.byteswap()
        peak = max(map(abs, samples))
        rms = (sum(v * v for v in samples) / len(samples)) ** 0.5
        if rms < 1:
            raise ValueError(f"Silent track in {path}")
        tracks[key] = {
            "pcm": base64.b64encode(pcm).decode("ascii"),
            "peak": peak,
            "rms": rms,
            "frames": len(samples),
        }
    if (
        len(
            {
                v["frames"]
                for k, v in tracks.items()
                if (k in FILES and k != "target") or k == "benchmark"
            }
        )
        != 1
    ):
        raise ValueError(f"Unaligned tracks for {name}")
    if "other" in tracks and any(
        tracks["other"]["frames"] != tracks[k]["frames"]
        for k in ("converted", "alternate")
    ):
        raise ValueError(f"Unaligned second reading for {name}")
    level = min(min(v["rms"], 25000 * v["rms"] / v["peak"]) for v in tracks.values())
    for track in tracks.values():
        track["gain"] = level / track["rms"]
    return {
        "title": PROMPTS[name]["title"],
        "speaker": PROMPTS[name]["speaker"],
        "otherSpeaker": PROMPTS[name].get("other_speaker"),
        "tracks": tracks,
    }


def main():
    data = [pack(name) for name in PROMPTS]
    template = Path(__file__).with_name("player.html").read_text()
    notice = html.escape((SAMPLES / "CMU-LICENSE.txt").read_text())
    page = template.replace("__NOTICE__", notice).replace("__CLIPS__", json.dumps(data))
    output = SAMPLES.parents[1] / "build" / "CAPT-listener.html"
    output.parent.mkdir(exist_ok=True)
    output.write_text(page, encoding="utf-8")
    print(output)


if __name__ == "__main__":
    main()
