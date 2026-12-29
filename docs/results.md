# Verification report

The [measurement file](measurements.json) contains the underlying scores. The tests used GCC 14.2 in a shared Linux environment with two CPU cores of quota. The speech engine is deterministic given the same build, floating-point environment, seed and profile. Timing and device outcomes vary with scheduling.

## Recorded speech

The Free Spoken Digit Dataset supplied six speakers. The [experiment guide](experiments.md#spoken-digit-trial) gives the exact dataset revision, license and commands. Each trial has 300 examples for fitting and 300 for testing. Ten-way classification has a 10% chance rate. The classifier was trained separately for each condition. The converter used the generic target and full atlas throughout.

The development split uses recording indices 5–9 for fitting and 0–4 for testing. It informed implementation choices. At the initial commit `46479e4`, Balanced digit accuracy was 67.0% for previously seen speakers and 44.7% for held-out speakers. On the same split, the revised engine reached 84.0% and 60.0%. The original recordings scored 95.7% and 79.0%. Changes include bandwidth masking, short spectral contrasts, place-dependent turbulence, pitch tracking and smoother synthesis.

The following table uses a separate set of recordings, indices 10–14 for training and 45–49 for testing. Each digit classifier in the held-out column excludes the test speaker from its training set. The identification experiment trains on all six speakers and attempts to recover their identities from converted audio.

| Condition | Digit accuracy, seen speaker | Digit accuracy, held-out speaker | Source identification | Verification EER |
| --- | ---: | ---: | ---: | ---: |
| Original speech | 95.3% | 76.0% | 87.0% | 8.7% |
| Fidelity | 84.0% | 64.0% | 49.3% | 28.3% |
| Balanced | 84.3% | 65.0% | 47.3% | 27.6% |
| Strong | 84.0% | 63.3% | 48.0% | 26.0% |

**All modes leak source identity.** Chance for identification is 16.7%. Reducing precision did not consistently reduce the classifier's accuracy. The six speakers share the same corpus and recording sessions are unknown. Balanced held-out digit accuracy ranged from 46% to 84% across speakers. These small differences between modes cannot establish a winner. Isolated-digit recognition measures recoverable acoustic information. It cannot establish human intelligibility in conversation.

## Guided calibration and synthesis

`make demo` uses a 512-node starter atlas for conversion. The compiler fit five training segments, accepted eight pulses and one burst, and created four residual buckets. Four segments of a second, differently ordered synthetic sequence were held out. Average spectral Huber losses were 0.471 for the default tract, 0.405 for the fitted tract and 0.396 after applying the local residuals. The test verifies that including the held-out recording does not change the profile bytes.

| Input and conversion | Energy correlation | Voicing agreement | Relative pitch correlation | Relative error, semitones |
| --- | ---: | ---: | ---: | ---: |
| Training sequence, fitted profile | 0.976 | 81.0% | 0.959 | 0.145 |
| Held-out sequence, fitted profile | 0.978 | 87.5% | 0.433 | 0.984 |
| Synthetic English, generic full atlas | 0.952 | 76.4% | 0.684 | 2.183 |

The English diagnostic was a 5.4-second eSpeak NG en-us utterance. All three comparisons use the same observer on both sides. Pitch is scored only where both sides are judged voiced. This can exclude missing voicing, and isolated octave errors or little pitch variation can have a large effect on correlation. The 0.95 research target did not hold across inputs. These tests used synthetic targets. The separate [listening examples](../examples/listening/README.md) use a human target from a CC0 speech dataset.

## Gesture recovery

Run the full-atlas sweep on the hand-authored training example after building the demo.

```sh
make demo atlas
python3 -c 'import json; print(json.dumps(json.load(open("examples/enrollment.json"))["recordings"][0]))' > build/labels.json
python3 tools/sweep.py build/trajectory.wav build/full.atlas build/trial --annotations build/labels.json --profile build/demo.voice
```

| Gesture | Expected event bits | Correct coarse class |
| --- | ---: | ---: |
| s | 36/36 | 24/36 |
| i | 93/96 | 93/96 |
| a | 112/115 | 108/115 |
| n | 10/28 | 10/28 |

The seven-hop t interval contained one release, correctly placed within 0.8 ms of the annotation. Nasal recognition was late by 45 ms. Twelve nasal hops retained the preceding vowel and six were labeled lateral. Twelve fricative hops were labeled dental. These examples were used for development.

The cached and direct reference searches produced byte-identical packet files. Relative to the default decoder, partial commitment without quotas agreed on flags and place on every hop. Fixed commitment agreed on 82.7% and greedy on 56.9%. The synthetic example alone cannot establish a perceptual advantage for diversity.

## Pitch transitions

`python3 tools/pitch_probe.py` uses 64 evenly spaced starting phases and a 3% pitch tolerance. The single-tone recurrence tracked all four clean steps at the first measured deadline of 5 ms. The harder test has three harmonics and added white noise. The entries count successful phases, with the last column giving the first sampled deadline with 64 successes when the change boundary is provided.

| Noisy step | 7.5 ms | 12.5 ms | 15 ms | 25 ms | Oracle reset |
| --- | ---: | ---: | ---: | ---: | ---: |
| 120 → 200 Hz | 0 | 55 | 64 | 64 | 12.5 ms |
| 160 → 250 Hz | 1 | 64 | 64 | 64 | 7.5 ms |
| 180 → 90 Hz | 0 | 0 | 0 | 64 | 25 ms |
| 100 → 175 Hz | 0 | 51 | 64 | 64 | 12.5 ms |
| 160 Hz → silence | 64 | 64 | 64 | 64 | 5 ms |

The three-hop lookahead cannot guarantee that a complex pitch change has settled when its first hop commits.

## Runtime

The [stress harness](../tools/stress.cpp) cycles the 0.91-second synthetic sequence with the 32,768-node atlas, a fitted target, variable callback sizes and a logical playback clock. The final run processed 30 minutes of signal, or 720,000 hops. Other tasks were running in the same environment during parts of the test.

| Mean | Median | p99 | p99.9 | Max | Over 2.5 ms | Real-time factor |
| ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 216 µs | 145 µs | 643 µs | 3531 µs | 54.9 ms | 1,449 | 0.086 |

Peak resident memory was 62,472 KiB. The logical run had no underruns, late blocks or drops. Its playback clock advances only when the harness calls it, so even a very long CPU stall does not simulate hardware underflow. On this workload the average processing cost was below the 0.5 target. Some hops exceeded their time budget.

A 10-second SDL2 dummy-device test with the full atlas and fitted target processed 4,975 hops with zero underflows, overruns, late blocks, hard jumps or drops. It made 90 single-sample clock corrections. The dummy driver has its own clock and no physical sound card. A prior test before the callback batching fix counted five late blocks. These short runs cannot guarantee reliability. The nominal 15 ms schedule and 10 ms startup reserve exclude driver buffers, pitch convergence, computing time and physical propagation.

## Correctness

- C++ tests check all 256 bit positions, nested signed quantizers, zero, legal payloads, counter wrap, duplicate and dropped releases, every integer release offset, randomized replay, table bandwidth, saturation and malformed inputs.
- A constructed beam with 16 cheaper labial hypotheses and one velar hypothesis retains the velar competitor through a quota. Quotas also protect released alternatives until their hop commits. A separate 99-hop quiet seal resolves on an alveolar burst. Deferred histories differing only in place-specific controls produce identical bytes and rendered samples.
- The static impulse response matches a separate frequency-domain transmission-line calculation within 0.003 absolute complex error at 120, 500, 1300, 2200 and 4700 Hz. Tests cover oral, nasal, lateral and simultaneous outlets. Another test changes geometry and seals for 10,000 steps and checks a per-step unforced energy bound.
- Integration tests calibrate from independent gesture labels, produce four distinct renderer outputs, delete the source and compare independent replay with direct conversion byte for byte. They also exercise malformed streams, every decoder policy, privacy nesting, partial blocks, EOF, privacy metrics and annotation diagnostics.
- Callback tests compare arbitrary playback partitions with direct rendering through a partial final block and exercise batch delivery and hard resynchronization.
- The test suite passed under the normal build. The C++ core was also exercised with AddressSanitizer and UndefinedBehaviorSanitizer. The repository workflow repeats these checks on Linux.

## Remaining research gates

Human listening scores, independently transcribed continuous speech, consented human enrollment, cross-session identity tests and physical capture-to-playback latency are still unverified. The implementation can be used for these experiments. It provides no anonymity, similarity or deadline guarantee.
