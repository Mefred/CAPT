# CAPT

CAPT has two local voice conversion paths. For natural-sounding recordings, start with **Quality**. It uses pretrained Seed-VC Tiny, a few seconds of reference speech and no speaker training. **Fast** uses the same model with a shorter prompt and fewer inference steps. The original **DSP** engine keeps the low-latency C++20 path, gesture packets and deterministic replay. It runs without model weights.

Use only voices you have permission to convert. The examples use licensed speech. All conversions are synthetic, and none of the modes guarantee anonymity.

## Listen first

[Will we ever forget it?](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/question/compare-v2.wav) · [The night was calm and snowy.](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/night/compare-v2.wav) · [For the twentieth time that evening…](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/evening/compare-v2.wav)

Each clip plays **the real target → Seed-VC v2 (30 steps) → CAPT Quality (Seed-VC Tiny, 4 steps)**. Both models use the same four reference recordings. The target reading of each test sentence is excluded from both conversions. The source's accent and timing can remain audible.

[Hear two sources converted to the same target](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/evening/quality-same-target.wav) · [Originals, targets and conversions](examples/listening/README.md) · [Measured results and limitations](docs/quality.md)

Run `make player` and open `build/CAPT-listener.html` or download the **CAPT-listener** artifact from [GitHub Actions](https://github.com/Mefred/CAPT/actions/workflows/test.yml). Compare DSP and Quality, Fast and Quality, or Seed-VC v2 and Quality. Switch mid-word with **A** and **B**, press **2** for the target, or use **Blind test** to hide the version labels.

## Convert a WAV with Quality

Use Python 3.11 or 3.12 in a virtual environment. Run these commands from the repository root. The one-time model install downloads about 526 MB of checksum-verified ONNX files. All subsequent processing is local.

```sh
python3 -m pip install -r requirements-quality.txt
python3 -m tools.quality install
python3 -m tools.quality convert examples/listening/question/original.wav result.wav --reference examples/listening/enrollment.json
```

For your own recordings, use a clean mono or stereo WAV of an authorized target speaker.

```sh
python3 -m tools.quality convert source.wav converted.wav --reference target.wav
python3 -m tools.quality convert source.wav faster.wav --reference target.wav --preset fast
```

The [runtime guide](docs/quality.md) covers CPU optimization, CUDA, stream input and latency. The optional model paths work directly from audio, outside the CAPT packet format. They do not use the DSP privacy projection.

## DSP listening examples

**Two speakers, one target** · [Night](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/night/same-target.wav) · [Question](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/question/same-target.wav) · [Evening](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/evening/same-target.wav)

Each file starts with Kathleen’s recording, followed by two Balanced conversions of the same sentence from different source speakers. Both use one profile fitted from separate recordings. In the offline player, select **Previous vs Balanced** for this comparison.

These clips compare [the previous release](https://github.com/Mefred/CAPT/commit/d3bd545) with the current engine in Balanced mode. Both use the same training recordings, atlas and seed. All comparison files are level matched.

| Sentence | Previous → current | Target → original → current |
| --- | --- | --- |
| The night was calm and snowy. | [Compare](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/night/before-after.wav) | [Listen](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/night/listen.wav) |
| Will we ever forget it? | [Compare](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/question/before-after.wav) | [Listen](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/question/listen.wav) |
| For the twentieth time that evening the two men shook hands. | [Compare](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/evening/before-after.wav) | [Listen](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/evening/listen.wav) |
| You must sleep, he urged. | [Compare](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/sleep/before-after.wav) | [Listen](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/sleep/listen.wav) |
| It was edged with ice. | [Compare](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/ice/before-after.wav) | [Listen](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/ice/listen.wav) |
| Get down and dig in. | [Compare](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/dig/before-after.wav) | [Listen](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/dig/listen.wav) |

The DSP profile estimates a shared excitation cycle and pitch span from the target’s voice. Across six comparisons, the average difference from the target in relative harmonic levels fell from 6.49 to 3.18 dB. Mean STOI, a speech clarity estimate relative to the source, fell from 0.756 to 0.740. These [measurements](docs/results.md#speech-comparisons) cannot establish how natural the voice sounds or whether a listener recognizes the target.

## First DSP run

On 64-bit Linux with GCC 12+, GNU Make and Python 3.10+:

```sh
make -j2
python3 -m pip install -r requirements.txt
make test
make demo
```

Listen to `build/trajectory.wav` for the hand-authored gestures and `build/demo.wav` for the analyzed and resynthesized version. The demo also produces four renderer comparisons and a synthetic target profile. A second gesture sequence in `build/held.wav` is excluded from fitting. Compare it with `build/held-demo.wav` to see how the fitted profile performs on a different synthetic sequence. Both sequences use the same source synthesizer.

## Convert a recording with DSP

Only the C++ executable is needed for conversion. Input must be a nonempty 48 kHz mono RIFF WAV, PCM16/24/32 or float32. Output is PCM16. For other formats, first use `ffmpeg -i input.flac -ac 1 -ar 48000 speech.wav`.

```sh
make atlas
build/capt convert speech.wav converted.wav --atlas build/full.atlas --mode balanced
```

The full atlas contains 32,768 nodes. Omitting `--atlas` builds a 512-node starter atlas in memory. The generic voice needs no enrollment. Add `--profile target.voice` to select a target. Add `--sing` to transport relative intervals anchored at the first voiced note of a phrase. Output has the original sample count unless you request decay with `--tail-ms 40`. The file timeline excludes live buffering.

The default path estimates continuous vocal tract movements and maintains voicing through short gaps. For the atlas-only version used before the revision, add `--classic` to `convert` or `analyze`. This build also renders older streams. Older decoders reject the new continuous controls.

To use the same licensed target voice as the listening examples, run these commands after building the full atlas and installing the Python dependencies.

```sh
OPENBLAS_NUM_THREADS=1 python3 tools/enroll.py examples/listening/enrollment.json build/kathleen.voice
build/capt convert speech.wav converted.wav --profile build/kathleen.voice --atlas build/full.atlas --mode balanced --seed 73
```

### Save, project and replay

```sh
build/capt analyze speech.wav performance.capt --atlas build/full.atlas --mode fidelity --seed 73
build/capt project performance.capt balanced.capt --mode balanced
build/capt project balanced.capt strong.capt --mode strong
build/capt render strong.capt result.wav --profile target.voice
build/capt inspect strong.capt > controls.csv
```

Replay only needs the packet file, the same target and renderer settings. The stream header fixes the seed and mode. With the same build, hardware and floating-point environment, `convert` and separate `analyze` plus `render` produce byte-identical WAVs. The renderer has no input for source audio, source anatomy, residuals or source phase. File transport is ordered. Corrupt framing, gaps, extra packets and inconsistent releases are rejected. This is a versioned experimental format. See [the wire contract](docs/format.md).

**Privacy** — A [six-speaker test](docs/results.md#recorded-speech) using the enrolled voice identified the source on 73.7% of Balanced and 70.3% of Strong outputs. Chance was 16.7%. The three modes reduce control precision. Even Strong preserves timing, event classes and linguistic content. Neither packet projection nor replay proves that a person cannot be identified. Keep recordings, profiles, packets, control CSVs and private traces access-controlled. The target profile may contain identifiable fragments. The application performs no network operations.

### Guided enrollment

1. Record clean, unclipped, authorized 48 kHz mono material across sessions. Include sustained vowels, stops, fricatives, nasal and lateral sounds, transitions, continuous phrases, effort levels and registers you expect to use.
2. Use [the sample manifest](examples/enrollment.json) as a schema. Supply independent, manually checked sample boundaries and landmarks. Mark held-out recordings with `"split": "test"`. Set `authorized` to true only for material you are authorized to use.
3. Run `OPENBLAS_NUM_THREADS=1 python3 tools/enroll.py manifest.json target.voice`. Review the reported counts. Check `voiced_intervals` for the number of vowel intervals contributing to target phonation. Zero indicates fallback. Re-enroll to fit the new cycle and pitch span. Existing version 3 and 4 profiles retain their earlier behavior. See [calibration and experiments](docs/experiments.md) for the landmark inventory and fit.

### Live audio

Use headphones to prevent feedback. With the SDL2 runtime installed and the default capture and playback devices supporting 48 kHz mono float audio, run:

```sh
build/capt live 30 --atlas build/full.atlas --profile target.voice
```

This opens the devices for 30 seconds. It prints callback losses, maximum queue age and fallback counts. The default timeline assigns 15 ms from the first represented sample, including one capture hop, three lookahead hops and two reserve hops. The playback adapter also primes four hops (10 ms) at startup. Driver buffers, pitch settling, computation and physical propagation can add delay. There is no hard scheduling guarantee. Precomputed integer-length responses keep online analysis independent of direct tract simulations. Rebuild any earlier atlas with `make atlas` after updating. No fallback passes source audio through.

## Project guide

| Component | Location |
| --- | --- |
| Filterbank, pitch, LPC and articulation | `include/capt/observe.hpp`, `spectrum.hpp`, `articulation.hpp` |
| Tract, atlas construction and bounded decoder | `tract.hpp`, `atlas.hpp`, `analyzer.hpp` in the same directory |
| Projection, validation and replay | `packet.hpp`, `profile.hpp`, `render.hpp` |
| Callback adapters and CLI | `include/capt/live.hpp`, `src/device.hpp`, `src/main.cpp` |
| Guided enrollment and independent control | `tools/enroll.py`, `tools/drive.py`, `src/calibration.cpp` |
| Metrics, stress and tests | `tools/evaluate.py`, `tools/digit_trial.py`, `tools/speech_trial.py`, `tools/pitch_probe.py`, `tools/stress.cpp`, `tests/` |

Read [implementation decisions](docs/design.md), [experiments](docs/experiments.md) and [test results](docs/results.md). Run `build/capt --help` for options. Build output, target profiles and private recordings are ignored by Git. Only the licensed listening examples are included.
