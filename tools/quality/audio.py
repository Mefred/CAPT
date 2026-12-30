"""Reference loading and bounded, duration-preserving 48 kHz conversion."""

import json

import numpy as np
from scipy import signal
from scipy.io import wavfile

from .engine import HOP, RATE, resample

FS = 48000


def read(path):
    rate, x = wavfile.read(path)
    if not 8000 <= rate <= 192000 or x.ndim not in (1, 2) or not len(x):
        raise ValueError(f"Expected a nonempty audio WAV, 8–192 kHz: {path}")
    if x.dtype == np.uint8:
        x = (x.astype(np.float32) - 128) / 128
    elif np.issubdtype(x.dtype, np.signedinteger):
        x = x.astype(np.float32) / float(-int(np.iinfo(x.dtype).min))
    else:
        x = x.astype(np.float32)
    if x.ndim == 2:
        x = x.mean(axis=1)
    if not np.isfinite(x).all():
        raise ValueError(f"Invalid samples in {path}")
    return resample(x, rate, FS)


def reference(path):
    if path.suffix.lower() == ".json":
        data = json.loads(path.read_text())
        if data.get("authorized") is not True:
            raise ValueError("Manifest requires authorized target recordings")
        clips = [
            read(path.parent / item["file"])
            for item in data["recordings"]
            if item.get("split") == "train"
        ]
        if not clips:
            raise ValueError("No training recordings")
        x = np.concatenate(clips)
    else:
        x = read(path)
    if len(x) < FS or x.std() < 1e-5:
        raise ValueError("Provide at least one second of audible reference speech")
    return x[: 12 * FS]


def pcm(x):
    if not np.isfinite(x).all():
        raise ValueError("Non-finite synthesis output")
    return np.clip(np.rint(x * 32768), -32768, 32767).astype("<i2")


def align(previous, x, start, search):
    """Choose a phase-compatible splice near the nominal time without accumulating drift."""
    if previous is None:
        return start
    width = len(previous)
    if start < search or len(x) < start + search + width or np.std(previous) < 1e-5:
        return start
    window = x[start - search : start + search + width].astype(np.float64)
    energy = np.r_[0.0, np.cumsum(window**2)]
    norm = np.sqrt(np.maximum(energy[width:] - energy[:-width], 1e-12))
    score = signal.correlate(window, previous, mode="valid", method="fft") / norm
    return start - search + int(np.argmax(score)) if score.max() > 0 else start


class Stream:
    """Accept arbitrary input sizes, retaining only left context and a pending overlap."""

    def __init__(self, engine, steps, cfg, seed, block_ms=10000):
        if (
            not 160 <= block_ms <= 12000
            or not 1 <= steps <= 50
            or not 0 <= cfg <= 2
            or seed < 0
        ):
            raise ValueError("Invalid chunk, steps, guidance or seed")
        self.engine = engine
        self.steps, self.cfg, self.seed = steps, cfg, seed
        self.block = block_ms * 48
        self.future = 120 * 48
        self.history = min(240, block_ms) * 48
        self.fade = 40 * 48
        self.search = 12 * 48
        self.pending = np.empty(0, np.float32)
        self.past = np.empty(0, np.float32)
        self.overlap = None
        self.index = 0
        self.done = False

    def _render(self, n):
        context = np.concatenate([self.past, self.pending[: n + self.future]])
        origin = len(self.past)
        # Give very short end blocks enough context for XLS-R and the vocoder.
        if len(context) < FS // 3:
            context = np.pad(context, (0, FS // 3 - len(context)))
        start_offset = 0
        if np.max(np.abs(context)) < 1e-5:
            y = np.zeros_like(context)
        else:
            skip = max(0, origin * RATE // (FS * HOP) - 6)
            raw = self.engine.render(
                context, FS, self.steps, self.cfg, self.seed + self.index, skip
            )
            start_offset = round(skip * HOP * FS / RATE)
            y = resample(raw, RATE, FS)
            if not np.isfinite(y).all():
                raise ValueError("Non-finite synthesis output")
        start = align(self.overlap, y, origin - start_offset, self.search)
        part = y[start : start + n + self.fade]
        if len(part) < n + self.fade:
            part = np.pad(part, (0, n + self.fade - len(part)))
        if self.overlap is not None:
            w = np.sin(np.linspace(0, np.pi / 2, self.fade)) ** 2
            part[: self.fade] = self.overlap * (1 - w) + part[: self.fade] * w
        self.overlap = part[n:].copy()
        self.past = context[max(0, origin + n - self.history) : origin + n].copy()
        self.pending = self.pending[n:]
        self.index += 1
        return part[:n].copy()

    def push(self, x, final=False):
        if self.done:
            raise ValueError("Stream already flushed")
        x = np.asarray(x, np.float32)
        if x.ndim != 1 or not np.isfinite(x).all():
            raise ValueError("Expected finite mono audio")
        self.pending = np.concatenate([self.pending, x])
        pieces = []
        while len(self.pending) >= self.block + self.future:
            pieces.append(self._render(self.block))
        if final:
            if len(self.pending):
                pieces.append(self._render(len(self.pending)))
            self.done = True
        self.pending = self.pending.copy()
        return np.concatenate(pieces) if pieces else np.empty(0, np.float32)
