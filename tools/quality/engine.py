"""Seed-VC Tiny inference for local speech. The reference is encoded once."""

from time import perf_counter

import numpy as np
from scipy import signal

from .models import missing
from .optimize import optimized

RATE = 22050
HOP = 256


def resample(x, src, dst):
    if src == dst:
        return np.asarray(x, dtype=np.float32)
    return signal.resample_poly(np.asarray(x, dtype=np.float32), dst, src).astype(
        np.float32
    )


def slaney():
    # Piecewise linear / logarithmic scale, area-normalized triangular bands.
    top = 15 + 27 * np.log(8) / np.log(6.4)
    m = np.linspace(0, top, 82)
    edges = np.where(m < 15, m * 1000 / 15, 1000 * 6.4 ** ((m - 15) / 27))
    f = np.fft.rfftfreq(1024, 1 / RATE)
    ramps = f[None] - edges[:, None]
    d = np.diff(edges)[:, None]
    tri = np.maximum(0, np.minimum(ramps[:-2] / d[:-1], -ramps[2:] / d[1:]))
    return (2 * tri / (d[:-1] + d[1:])).astype(np.float32)


def mel(x):
    frames = np.lib.stride_tricks.sliding_window_view(
        np.pad(x, 384, mode="reflect"), 1024
    )[::HOP]
    spectrum = np.fft.rfft(frames * signal.windows.hann(1024, sym=False))
    power = np.abs(spectrum) ** 2
    return np.log(np.maximum(1e-5, slaney() @ np.sqrt(power.T + 1e-9)))[None].astype(
        np.float32
    )


def fbank(x, window="povey"):
    # Kaldi's snipped 25 ms frames with a 10 ms step.
    y = np.lib.stride_tricks.sliding_window_view(x, 400)[::160].astype(float)
    y -= y.mean(1, keepdims=True)
    y -= 0.97 * np.pad(y, ((0, 0), (1, 0)), mode="edge")[:, :-1]
    w = np.hanning(400) ** 0.85 if window == "povey" else np.hamming(400)
    p = np.abs(np.fft.rfft(y * w, n=512)) ** 2
    grid = np.log1p(np.fft.rfftfreq(512, 1 / 16000) / 700)
    edges = np.linspace(np.log1p(20 / 700), grid[-1], 82)
    filters = np.maximum(0, 1 - abs(grid - edges[1:-1, None]) / (edges[1] - edges[0]))
    feat = np.log(np.maximum(p @ filters.T, np.finfo(np.float32).eps))
    return (feat - feat.mean(0))[None].astype(np.float32)


class Engine:
    input_type = np.float16

    def __init__(self, folder, threads=2, device="cpu"):
        import onnxruntime as ort

        absent = missing(folder)
        if absent:
            raise ValueError(
                f"Missing or corrupt {absent[0]}. Run the model installer first."
            )
        if (
            device == "cuda"
            and "CUDAExecutionProvider" not in ort.get_available_providers()
        ):
            raise ValueError("CUDA requires onnxruntime-gpu and a compatible GPU")
        providers = (
            ["CUDAExecutionProvider", "CPUExecutionProvider"]
            if device == "cuda"
            else ["CPUExecutionProvider"]
        )
        opt = ort.SessionOptions()
        opt.intra_op_num_threads = threads
        opt.log_severity_level = 3
        opt.add_session_config_entry("session.intra_op.allow_spinning", "0")
        paths = optimized(folder) if device == "cpu-int8" else {}
        if paths:
            self.input_type = np.float32
        self.models = {}
        self.stats = {}
        for k in [
            "xlsr12_A_fp16",
            "xlsr12_B_fp16",
            "campplus",
            "lenreg",
            "dit",
            "f0net",
            "hift_body",
        ]:
            model = ort.InferenceSession(
                str(paths.get(k, folder / (k + ".onnx"))), opt, providers=providers
            )
            if model.get_providers()[0] != providers[0]:
                raise ValueError(f"{device} unavailable for {k}")
            self.models[k] = model

    def run(self, name, **feeds):
        t = perf_counter()
        out = self.models[name].run(None, feeds)[0]
        self.stats[name] = self.stats.get(name, 0) + perf_counter() - t
        return out

    def features(self, x):
        norm = (x - x.mean()) / np.sqrt(x.var() + 1e-7)
        h = self.run("xlsr12_A_fp16", input_values=norm[None].astype(self.input_type))
        h = self.run("xlsr12_B_fp16", h_in=h)
        return h.astype(np.float32)

    def regulate(self, h, length):
        return self.run("lenreg", x=h, ylens=np.array([length], np.int64))

    def enroll(self, ref, sr, fast=False):
        target = resample(ref, sr, RATE)
        x = resample(target, RATE, 16000)
        self.prompt = mel(target)
        features = self.features(x)
        self.center = features.mean(axis=1, keepdims=True)
        self.condition = self.regulate(features, self.prompt.shape[-1])
        # Cache a contiguous stretch of active target speech for the short prompt.
        # Style and feature centering still use the complete reference.
        if fast and self.prompt.shape[-1] > 150:
            loudness = self.prompt.mean(axis=1)[0]
            start = int(np.argmax(np.convolve(loudness, np.ones(150), mode="valid")))
            self.prompt = self.prompt[:, :, start : start + 150].copy()
            self.condition = self.condition[:, start : start + 150].copy()
        self.style = self.run("campplus", input=fbank(x))
        self.stats.clear()

    def flow(self, source, steps, cfg, rng):
        cond = np.concatenate([self.condition, source], axis=1)
        n = cond.shape[1]
        p = self.prompt.shape[2]
        count = 2 if cfg else 1
        prompt = np.zeros((count, 80, n), np.float32)
        prompt[0, :, :p] = self.prompt[0]
        style = self.style
        if cfg:
            cond = np.concatenate([cond, np.zeros_like(cond)])
            style = np.concatenate([style, np.zeros_like(style)])
        z = rng.standard_normal((1, 80, n), dtype=np.float32)
        z[:, :, :p] = 0
        for i in range(steps):
            delta = self.run(
                "dit",
                x=np.repeat(z, count, axis=0),
                prompt_x=prompt,
                x_lens=np.array([n], np.int64),
                t=np.full(count, i / steps, np.float32),
                style=style,
                mu=cond,
            )
            v = delta[:1] + cfg * (delta[:1] - delta[1:]) if cfg else delta
            z[:, :, p:] += v[:, :, p:] / steps
        return np.ascontiguousarray(z[:, :, p:])

    def synth(self, m, rng):
        f = self.run("f0net", mel=m)
        hz = np.repeat(f, HOP, axis=1)
        phase = np.cumsum(hz, dtype=np.float64, axis=1) / RATE
        theta = (np.arange(1, 10)[:, None] * phase % 1 * (2 * np.pi)).astype(
            np.float32
        )[None]
        offset = rng.uniform(-np.pi, np.pi, (1, 9, 1)).astype(np.float32)
        offset[:, 0] = 0
        return self.run(
            "hift_body",
            mel=m,
            theta=theta,
            uv=(hz[:, None] > 10).astype(np.float32),
            phase_ini=offset,
            noise1=rng.standard_normal(theta.shape, dtype=np.float32),
        ).ravel()

    def render(self, x, sr, steps=4, cfg=0.4, seed=73, skip=0):
        self.stats.clear()
        rng = np.random.default_rng(seed)
        frames = round(len(x) * RATE / (sr * HOP))
        h = self.features(resample(x, sr, 16000))
        # Shift the running block's long-term feature bias toward the reference
        # while leaving the differences between successive speech frames intact.
        h += 0.9 * (self.center - h.mean(axis=1, keepdims=True))
        content = self.regulate(h, frames)
        m = self.flow(content, steps, cfg, rng)
        # The vocoder only needs a few extra frames to settle at the seam.
        # Avoid regenerating all the left context on each streaming call.
        return self.synth(np.ascontiguousarray(m[:, :, skip:]), rng)
