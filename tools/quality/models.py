"""Explicit installer for pinned model data. No remote Python is loaded."""

import hashlib
import json
import time
from pathlib import Path
from tempfile import NamedTemporaryFile
from urllib.request import urlopen

TINY = "https://huggingface.co/ariel6162/histcast-seedvc-onnx/resolve/2ba755d0926a2b63fc9f1ca6c8e0ce1527e6c96e/"
MANIFEST = "0725b45a8b12ea6f38fcd3911e2dfaa51bf0c6af6331af9e92ac93aab26a1fc8"
DEFAULT = Path.home() / ".cache" / "capt" / "seed-tiny-v1"
# Pin final files separately to allow fully offline startup.
HASHES = {
    "campplus.onnx": "a6ac6a63997761ae2997373e2ee1c47040854b4b759ea41ec48e4e42df0f4d73",
    "xlsr12_A_fp16.onnx": "bac3d1fe6671c055e6b489b0f0ae272461efa546236d811cce1a53e7f2994438",
    "xlsr12_B_fp16.onnx": "66cb5440d1cb67fd492571f7711f368b52d699a4ea0c923a8ff556dee284a841",
    "lenreg.onnx": "cec453b61c0e71e8609671cabb9b0ef2860401b4bd7fe2641c1d121986260d38",
    "dit.onnx": "c6a6d69457ae6f2d8a8d7ad686d36210d99da0543918d964bcb7cc8b54f8c3f4",
    "f0net.onnx": "32201241e1f1ed3f61b607163d82303f9e059f9370dab65a99fe16e76e0afd5b",
    "hift_body.onnx": "2a3beece417d479607e2faf5b90070e64ee1c74170c7838d42b7ddb72f4e9b1a",
}


def digest(path):
    h = hashlib.sha256()
    with path.open("rb") as src:
        for block in iter(lambda: src.read(1024 * 1024), b""):
            h.update(block)
    return h.hexdigest()


def missing(folder):
    return [
        name
        for name, h in HASHES.items()
        if not (folder / name).is_file() or digest(folder / name) != h
    ]


def download(url, sha, limit):
    for attempt in range(3):
        try:
            with urlopen(url, timeout=90) as response:
                data = response.read(limit + 1)
            if len(data) > limit or hashlib.sha256(data).hexdigest() != sha:
                raise ValueError(f"Corrupt download from {url}")
            return data
        except OSError:
            if attempt == 2:
                raise
            time.sleep(1 + attempt)


def install(folder):
    folder.mkdir(exist_ok=True, parents=True)
    need = missing(folder)
    if not need:
        return
    index = json.loads(download(TINY + "model-manifest.json", MANIFEST, 65536))
    for m in index["models"]:
        name = m["name"]
        if name not in need:
            continue
        print(f"Downloading {name} ({m['bytes'] / 1e6:.1f} MB)", flush=True)
        with NamedTemporaryFile(dir=folder, delete=False) as tmp:
            path = Path(tmp.name)
        try:
            with path.open("wb") as out:
                for part in m.get("parts", [m]):
                    url = part.get("url") or TINY + part["file"]
                    out.write(download(url, part["sha256"], part["bytes"]))
            if digest(path) != HASHES[name]:
                raise ValueError(f"Corrupt {name}")
            path.replace(folder / name)
        finally:
            path.unlink(missing_ok=True)
    if missing(folder):
        raise ValueError("Incomplete model installation")
