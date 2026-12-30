# Local voice conversion with Seed-VC Tiny

**[Compare the real target, Seed-VC v2 and Quality](../examples/listening/README.md#quality-and-fast)**. Use the Quality preset for a recording. Use Fast for shorter processing times. Both run a pretrained Seed-VC model locally. No target-specific training, gradients, transcription or online inference are involved.

The DSP engine still works independently with no ML dependencies. The optional engine uses features extracted from audio, so its output is outside the DSP packet, projection, privacy and deterministic replay contracts. Neither system guarantees that listeners cannot identify the source. Keep private reference audio local and label synthetic speech.

## Setup

From the repository root, with Python 3.11 or 3.12 in a virtual environment, run

```sh
python3 -m pip install -r requirements-quality.txt
python3 -m tools.quality install
python3 -m tools.quality convert examples/listening/question/original.wav out.wav --reference examples/listening/enrollment.json
```

The installer verifies the pinned manifest, each download part and all seven assembled graphs. It only downloads model data. The default location is `~/.cache/capt/seed-tiny-v1`. For a custom path put `--models DIRECTORY` before the subcommand in each command. The installer reuses files that pass verification. Conversion checks local files and never initiates a download.

For your own material, provide a clean WAV of the authorized target speaking different words. Aim for 5–10 seconds of continuous speech with little room noise. CAPT uses up to the first 12 seconds and requires at least one second. For an enrollment JSON it concatenates only the `train` recordings in order. DSP `.voice` files do not contain those recordings.

```sh
python3 -m tools.quality convert input.wav out.wav --reference target.wav
python3 -m tools.quality convert input.wav fast.wav --reference target.wav --preset fast
```

The reader accepts mono and multichannel WAVs from 8 to 192 kHz. It averages channels, converts to 48 kHz and preserves that sample count. Synthesis is at 22.05 kHz. The 48 kHz output WAV is mono PCM16. The file converter divides long audio into 10-second blocks by default.

## Faster inference

To build the optional CPU cache, install the extra ONNX tools and run the optimizer once after installing the models.

```sh
python3 -m pip install -r requirements-optimize.txt
python3 -m tools.quality optimize
python3 -m tools.quality convert input.wav fast.wav --reference target.wav --preset fast --device cpu-int8
```

The optimizer folds constant transposes and quantizes matrix products in the two XLS-R graphs and the flow estimator. It leaves the reference encoder, regulator, pitch estimator and vocoder at their original precision. The cache adds about 216 MiB and can change the output. It needs temporary working space during creation. Re-run `optimize` if a cache integrity check fails. `--threads` defaults to two.

For CUDA, use a separate environment with `requirements.txt` and `onnxruntime-gpu==1.23.2` in place of the CPU runtime, plus the matching CUDA and cuDNN libraries. Pass `--device cuda`. The command checks the execution provider when loading each graph. GPU performance is untested here.

## Streaming

The streaming command accepts raw mono signed PCM16 little-endian samples at 48 kHz on standard input. It emits the same format on standard output. It writes initialization and timing messages to standard error. A single process keeps all models and the encoded reference in memory.

```sh
python3 -m tools.quality stream --device cpu-int8 --reference target.wav --block-ms 800 < in.pcm > out.pcm
python3 -m tools.quality.benchmark --device cpu-int8 --block-ms 800
```

The default stream uses Fast with 800 ms blocks. You can set 160–12000 ms with `--block-ms`. Each block uses another 120 ms of future input and up to 240 ms of history. The vocoder skips redundant history. A normalized correlation search within 12 ms finds the splice, followed by a 40 ms crossfade. The stream emits the nominal number of samples regardless of the splice position and flushes the final partial block. Shorter blocks require more work per second and can introduce pitch changes and boundary artifacts.

### CPU measurements

The [continuous benchmark](stream-timing.json) used two CPU threads and the optimized cache. Nine source readings separated by 250 ms of silence lasted 20.16 seconds. [Listen to the entire converted stream](../examples/listening/continuous-fast.wav). Startup including the reference took 4.93 seconds. Conversion took 17.75 seconds, a real-time factor of 0.88. With a simulated capture clock, first output arrived after 1.64 seconds once initialized. Starting playback at 1.69 seconds would cover every observed block. The test excludes audio drivers and hardware. It does not establish reliable low-latency live performance.

The benchmark feeds 20 ms at a time without sleeping. It advances the simulated completion time by each call's elapsed time, starting at the later of the previous completion and the arrival of the last input sample in that call. The uninterrupted start estimate is the maximum of block completion time minus the block's nominal playback offset. Device load affects both figures.

On the shorter [Evening clip](../examples/listening/evening/stream-fast.wav), reducing the block from 800 to 480 ms reduced the estimated first output from 1.57 to 1.12 seconds but increased the warmed compute factor from 0.91 to 1.16. Above 1, unbounded input would accumulate faster than the converter can process it. The C++ DSP path remains available for interactive use.

## What the model does

The target passes once through the speaker encoder, content encoder and length regulator. The converter shifts the mean of each input block's XLS-R features 90% toward the reference mean, preserving frame-to-frame differences. This reduces a steady feature offset without training. It does not remove all source cues. The flow model predicts mel spectra. The pitch predictor and HiFT vocoder synthesize the waveform with seeded harmonic and noise excitation.

| Preset | Flow steps | Guidance | Reference prompt |
| --- | ---: | ---: | --- |
| Quality | 4 | 0.4 | Full reference up to 12 seconds |
| Fast | 3 | 0 | Most active contiguous 150 mel frames, about 1.74 seconds |

Fast still measures the speaker and feature mean over the whole reference. Both presets accept `--steps` from 1 to 50 and `--seed` (default 73). More steps increase cost and do not always improve the sound. Repeated runs depend on the runtime, device and model versions.

## Comparing with Seed-VC v2

The [full measurements](quality-measurements.json) include transcripts, file hashes, times and per-sentence scores. All three paired examples used the same 5.77 seconds of training audio and the same source WAVs. The target readings were held out of enrollment. These examples informed development. The benchmark uses the separate 30-step v2 export. **Quality and Fast use Seed-VC Tiny**, so this compares two versions of the same model family. It does not demonstrate that the non-neural engine matched v2.

| Three matched sentences | Whisper word errors / 22 | DNSMOS overall | Target cosine | Source cosine |
| --- | ---: | ---: | ---: | ---: |
| DSP Balanced | 4 | 2.645 | 0.025 | 0.215 |
| Fast | 0 | 3.142 | 0.416 | 0.151 |
| Quality | 0 | 3.095 | 0.528 | 0.162 |
| Seed-VC v2 | 0 | 3.092 | 0.426 | 0.002 |
| Human target | 0 | 3.108 | 0.664 | 0.150 |

Across all nine readings, the recognizer made 11 word errors out of 59 on DSP and one on Quality. The remaining substitution was “urge” for “urged.” It also made two errors on the original recordings. On the six primary files, Quality took 1.98 seconds of warmed computation per second of speech and Fast took 0.96. These file timings exclude model and reference initialization and use the standard CPU models.

- Whisper base.en runs locally in int8 with beam size 3 and no supplied transcript. The scorer normalizes case and punctuation and expands “20th” to “twentieth.” It counts word insertions, deletions and substitutions.
- WeSpeaker ResNet34 measures cosine similarity to the concatenated enrollment audio and to the corresponding original. Larger values indicate greater similarity to that recording. The larger source similarity in Quality than in v2 is a reason to test voice identity further. Cosines are not identification percentages. Matching words, recording conditions and short clips can affect them.
- DNSMOS P.835 estimates signal and overall quality. This test uses the first 9.01 seconds of cyclically repeated audio and the standard non-personalized calibration. It was designed for noise suppression. It is a weak proxy for natural voice conversion.

A single target, two source speakers and three paired sentences cannot establish parity. Accent, pronunciation and timing can still give away the source. There is no independent human preference test here.

### Reproduce

```sh
python3 -m tools.quality.examples
python3 -m pip install -r requirements-evaluation.txt
python3 -m tools.quality.evaluate --install --examples build/quality-examples > build/new-results.json
python3 -m tools.quality.evaluate > build/published-results.json
```

The first command renders Quality and Fast into `build/quality-examples` and logs timing. The evaluation installer fetches checksummed copies of [WeSpeaker](https://huggingface.co/onnx-community/wespeaker-voxceleb-resnet34-LM), [DNSMOS](https://github.com/microsoft/DNS-Challenge/tree/master/DNSMOS) and [Whisper](https://huggingface.co/Systran/faster-whisper-base.en) into `build/evaluation`. Only the evaluator uses them. It scores the published v2 audio and the selected Tiny outputs.

The v2 reference was generated separately with [Moonbox Seed-VC v2 FP16](https://huggingface.co/moonbox-dev/Seed-VC-v2-ONNX/tree/dc7f5b75ad555dfa5a9428e62f995bbef926aa08/fp16). The reference WAV concatenates the four files named in `examples/listening/enrollment.json` in manifest order. Use the export's pipeline on each original with 30 steps, guidance (0.7, 0.7), seed 73 and no style conversion. Save mono PCM16 at 22.05 kHz, resample to 48 kHz with SciPy polyphase resampling and pad the short final fraction of a frame with zeros to match source duration.

### Model credits and licenses

The installer uses [HistCast's ONNX export and source](https://huggingface.co/ariel6162/histcast-seedvc-onnx/tree/2ba755d0926a2b63fc9f1ca6c8e0ce1527e6c96e) of [Seed-VC Tiny](https://github.com/Plachtaa/seed-vc) and the [CosyVoice CAMPPlus graph](https://huggingface.co/FunAudioLLM/CosyVoice-300M/tree/24c40509c3c5ea6fe06b5f8790ff99e3714a6bee). The exporter identifies the Seed-VC regulator and estimator as GPL-3.0 and the XLS-R and CosyVoice components as Apache-2.0. Moonbox lists the v2 export as GPL-3.0. Review the upstream terms and corresponding source before redistributing any models or derived caches. Weights are excluded from this repository. [Speech credits and license texts](../examples/listening/README.md) accompany the recordings.
