# CAPT DSP 2.1

CAPT converts mono speech into a timed stream of articulatory gestures, pitch and expression. A separate synthesizer performs those gestures with either a generic tract or a calibrated target voice. The streaming path is C++20. Offline enrollment and evaluation use Python, NumPy and SciPy. There are no neural networks or downloaded voice models.

**Research software.** Expect synthetic speech and missed or misclassified sounds. The design is experimental. Intelligibility, naturalness, speaker similarity, anonymity and deadline reliability on real devices remain open questions. The build demo uses a synthetic target. The listening examples use licensed human speech. Only enroll people whose recordings you have permission to use for this purpose.

## Listen to real speech

**Hear the revision.** These level-matched clips play the previous Balanced output first, then the current output. Both use the same source, target training recordings, seed and atlas.

[The night was calm and snowy](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/night/before-after.wav) · [Will we ever forget it](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/question/before-after.wav) · [For the twentieth time](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/evening/before-after.wav)

Run `make player` and open `build/CAPT-listener.html` in a browser for an offline comparison. Press **A** and **B** to switch versions mid-word, **1** for the original and **2** for the target. **Blind test** shuffles the versions and hides their labels until you reveal them.

For the original voices, each comparison below plays **target → original → current CAPT transformation** with matched levels.

- [The night was calm and snowy.](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/night/listen.wav)
- [Will we ever forget it.](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/question/listen.wav)
- [For the twentieth time that evening the two men shook hands.](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/evening/listen.wav)

[Individual WAVs, all three modes, source licenses and reproduction steps](examples/listening/README.md)

The new profile fits vowel balance and consonant noise from the target's training audio. Across the three examples, the average difference in octave levels from the target fell from 3.08 to 2.14 dB. Average STOI, a speech clarity estimate, slipped from 0.735 to 0.724. These [measurements](docs/results.md#speech-comparisons) cannot establish naturalness or speaker resemblance.

## First run

On 64-bit Linux with GCC 12+, GNU Make and Python 3.10+:

```sh
make -j2
python3 -m pip install -r requirements.txt
make test
make demo
```

Listen to `build/trajectory.wav` for the hand-authored gestures and `build/demo.wav` for the analyzed and resynthesized version. The demo also produces four renderer comparisons and a synthetic target profile. A second gesture sequence in `build/held.wav` is excluded from fitting. Compare it with `build/held-demo.wav` to see how the fitted profile performs on a different synthetic sequence. Both sequences use the same source synthesizer.

## Convert a recording

Only the C++ executable is needed for conversion. Input must be a nonempty 48 kHz mono RIFF WAV, PCM16/24/32 or float32. Output is PCM16. For other formats, first use `ffmpeg -i input.flac -ac 1 -ar 48000 speech.wav`.

```sh
make atlas
build/capt convert speech.wav converted.wav --atlas build/full.atlas --mode balanced
```

The full atlas contains 32,768 nodes. Omitting `--atlas` builds a 512-node starter atlas in memory. The generic voice needs no enrollment. Add `--profile target.voice` to select a target. Add `--sing` to transport relative intervals anchored at the first voiced note of a phrase. Output has the original sample count unless you request decay with `--tail-ms 40`. The file timeline excludes live buffering.

The default path estimates continuous vocal tract movements and maintains voicing through short gaps. For the atlas-only version used before the revision, add `--classic` to `convert` or `analyze`. This build also renders older streams. Older decoders reject the new continuous controls.

### Save, project and replay

```sh
build/capt analyze speech.wav performance.capt --atlas build/full.atlas --mode fidelity --seed 73
build/capt project performance.capt balanced.capt --mode balanced
build/capt project balanced.capt strong.capt --mode strong
build/capt render strong.capt result.wav --profile target.voice
build/capt inspect strong.capt > controls.csv
```

Replay only needs the packet file, the same target and renderer settings. The stream header fixes the seed and mode. With the same build, hardware and floating-point environment, `convert` and separate `analyze` plus `render` produce byte-identical WAVs. The renderer has no input for source audio, source anatomy, residuals or source phase. File transport is ordered. Corrupt framing, gaps, extra packets and inconsistent releases are rejected. This is a versioned experimental format. See [the wire contract](docs/format.md).

**Privacy** — A [six-speaker test](docs/results.md#recorded-speech) identified the original speaker on 60% of Strong outputs and 67% on a second set of recordings. Chance was 16.7%. The three modes reduce control precision. Even Strong preserves timing, event classes and linguistic content. Neither packet projection nor replay proves that a person cannot be identified. Keep recordings, profiles, packets, control CSVs and private traces access-controlled. The target profile may contain identifiable fragments. The application performs no network operations.

### Guided enrollment

1. Record clean, unclipped, authorized 48 kHz mono material across sessions. Include sustained vowels, stops, fricatives, nasal and lateral sounds, transitions, continuous phrases, effort levels and registers you expect to use.
2. Use [the sample manifest](examples/enrollment.json) as a schema. Supply independent, manually checked sample boundaries and landmarks. Mark held-out recordings with `"split": "test"`. Set `authorized` to true only for material you are authorized to use.
3. Run `OPENBLAS_NUM_THREADS=1 python3 tools/enroll.py manifest.json target.voice`. Review the reported counts. Zero accepted pulses means the analytical oscillator will supply voicing. Re-enroll to fit the new timbre controls. Existing version 3 profiles load with defaults. See [calibration and experiments](docs/experiments.md) for the landmark inventory and fit.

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
