"""Independent measurement routines shared by enrollment and evaluation."""

import os
from ctypes import CDLL, c_char_p, c_int
from pathlib import Path

import numpy as np
from scipy.io import wavfile

ROOT = Path(__file__).resolve().parents[1]
lib = CDLL(str(ROOT / "build/libcapt.so"))
F = np.ctypeslib.ndpointer(dtype=np.float32, flags="C_CONTIGUOUS")
I = np.ctypeslib.ndpointer(dtype=np.int32, flags="C_CONTIGUOUS")
lib.capt_measure.argtypes = F, c_int, F
lib.capt_profile_query.argtypes = c_char_p, c_int, I, F, F
lib.capt_anchor.argtypes = c_int, F, I
lib.capt_ir.argtypes = F, c_int, F, F
lib.capt_vowel_response.argtypes = F, F, F
for fn in (lib.capt_measure, lib.capt_anchor, lib.capt_ir, lib.capt_vowel_response):
    fn.restype = None

LANDMARKS = [
    "neutral",
    "a",
    "mid",
    "i",
    "u",
    "e",
    "o",
    "open",
    "f",
    "th",
    "s",
    "sh",
    "palatal",
    "x",
    "uvular",
    "pharyngeal",
    "h",
    "close_p",
    "close_t",
    "close_k",
    "p",
    "t",
    "k",
    "m",
    "n",
    "ng",
    "l",
    "r",
    "double",
    "aspirate",
    "tap",
    "schwa",
]
LAGS = (0, 1, 2, 4, 8)
FS = 48000


def audio(path):
    rate, x = wavfile.read(path)
    if rate != FS or x.ndim != 1 or not len(x) or x.dtype.kind not in "if":
        raise ValueError("expected nonempty 48 kHz mono PCM or float audio")
    y = x.astype(np.float32)
    if x.dtype.kind == "i":
        y /= float(2 ** (8 * x.dtype.itemsize - 1))
    if not np.isfinite(y).all():
        raise ValueError("nonfinite audio")
    return y


def measure(x):
    y = np.zeros(((len(x) + 119) // 120, 48), "f")
    lib.capt_measure(np.ascontiguousarray(x, "f"), len(x), y)
    return y.astype(float)


def anchor(label):
    q = np.zeros(16, "f")
    m = np.zeros(2, "i")
    lib.capt_anchor(LANDMARKS.index(label), q, m)
    return q.astype(float), int(m[0]), int(m[1])


def vowel_response(x, params):
    if np.shape(x) != (1440,) or np.shape(params) != (6,) or not 19 <= params[0] <= 30:
        raise ValueError("invalid vowel response inputs")
    out = np.empty(1536, "f")
    lib.capt_vowel_response(
        np.ascontiguousarray(x, "f"), np.ascontiguousarray(params, "f"), out
    )
    return out.astype(float)


def impulse(q, flags, params):
    out = np.empty(1536, "f")
    p = np.ascontiguousarray(params, "f")
    q = np.ascontiguousarray(q, "f")
    if (
        q.shape != (16,)
        or p.shape != (6,)
        or not 19 <= p[0] <= 30
        or not np.isfinite(q).all()
    ):
        raise ValueError("invalid impulse arguments")
    lib.capt_ir(q, int(flags), p, out)
    return out.astype(float)


def profile_query(file, segments):
    meta = np.array(
        [[s["flags"], s["place"], s["mode"]] for s in segments], dtype="i"
    ).reshape(-1, 3)
    x = np.array([[*s["q"], s["effort"], s["f"]] for s in segments], dtype="f").reshape(
        len(segments), 18
    )
    out = np.empty((len(segments), 16), dtype="f")
    if lib.capt_profile_query(os.fsencode(file), len(segments), meta, x, out):
        raise ValueError("renderer rejected the compiled voice profile")
    return out.astype(float)


def covariance(z, lag):
    if len(z) <= lag:
        raise ValueError("insufficient within-segment pairs")
    x = z - z.mean(axis=0)
    return x[lag:].T @ x[: len(x) - lag] / (len(x) - lag)


def structural(z):
    return {l: covariance(z, l) for l in LAGS if l < len(z)}


def erb():
    f = np.fft.rfftfreq(2048, 1 / FS)
    edges = (
        np.expm1(np.linspace(*np.log1p(0.00437 * np.array([80, 20000])), 34)) / 0.00437
    )
    weights = np.array(
        [
            np.maximum(0, np.minimum((f - a) / (b - a), (c - f) / (c - b)))
            for a, b, c in zip(edges, edges[1:], edges[2:])
        ]
    )
    return weights / weights.sum(1, keepdims=True), f


W, FREQ = erb()
