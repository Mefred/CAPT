# Verification report

The [latest measurements](timbre-measurements.json) use engine `48750e3` and the preceding release at `6931cbc`. The [previous speech measurements](speech-measurements.json) and [earlier measurements](measurements.json) remain available. Tests ran on x86-64 Linux with GCC 14.2.

## Speech comparisons

[Play the level-matched comparisons](../examples/listening/README.md). Each pair plays the previous Balanced output first and the current Balanced output second. Both use the same four target training recordings, seed 73 and full atlas. The current build also estimates the target's vowel balance and fricative characteristics from the training recordings. The target readings of the example sentences are excluded from fitting.

| Material | Previous STOI | New STOI | Previous target error, dB | New target error, dB |
| --- | ---: | ---: | ---: | ---: |
| Night | 0.719 | 0.727 | 3.49 | 2.68 |
| Question | 0.721 | 0.699 | 2.47 | 1.77 |
| Evening | 0.765 | 0.747 | 3.29 | 1.98 |
| Mean | 0.735 | 0.724 | 3.08 | 2.14 |

The new output comes closer to the target's long-term frequency balance in all three examples. The error is the average absolute difference in relative octave levels across seven frequency bands. It ignores timing and word identity. A smaller error alone cannot establish that the result sounds like the target speaker.

STOI compares short-term speech envelopes against the original source recording. A target voice with different pitch or timbre can score lower. The score fell on Question and Evening. On 20 additional BDL prompts, mean STOI fell from 0.722 to 0.714. For context, the older atlas-only engine (`--classic`) scored 0.356 on the three examples and 0.336 on the additional prompts. The [trial guide](experiments.md#continuous-speech-trial) gives the method and limitations. These development measurements cannot determine naturalness or the fraction of words a person understands.

Praat pitch correlations on jointly voiced frames changed from 0.741 to 0.760 for Night, 0.889 to 0.892 for Question and 0.875 to 0.886 for Evening. The sets of jointly voiced frames differ. This analysis covers the 70–400 Hz range.

## Recorded speech

The [digit trial](experiments.md#spoken-digit-trial) uses six speakers from the Free Spoken Digit Dataset. Each split contains 300 training and 300 test recordings. A digit classifier is fit with all speakers and then with the test speaker excluded. A separate classifier attempts to identify the original speaker in a closed set of six. All conditions use independently fit classifiers. Conversion uses the generic target and full atlas.

### Repeated split

Train on indices 10–14 and test on 45–49. This split informed development.

| Condition | Digit accuracy, seen speaker | Digit accuracy, held-out speaker | Source identification | Verification EER |
| --- | ---: | ---: | ---: | ---: |
| Original speech | 95.3% | 76.0% | 87.0% | 8.7% |
| Previous Fidelity | 90.7% | 70.7% | 68.3% | 18.0% |
| Current Fidelity | 89.7% | 70.0% | 71.0% | 16.4% |
| Previous Balanced | 91.7% | 69.3% | 69.7% | 17.3% |
| Current Balanced | 90.7% | 70.3% | 69.0% | 16.3% |
| Previous Strong | 90.3% | 73.7% | 65.7% | 18.7% |
| Current Strong | 91.0% | 71.3% | 60.0% | 23.0% |

### Additional split

Train on indices 30–34 and test on 20–24. Both releases were evaluated after the current code changes. These recordings are disjoint from the repeated split and the 0–9 development split. The same six people are present.

| Condition | Digit accuracy, seen speaker | Digit accuracy, held-out speaker | Source identification | Verification EER |
| --- | ---: | ---: | ---: | ---: |
| Original speech | 96.3% | 76.3% | 87.3% | 8.0% |
| Previous Balanced | 85.7% | 61.0% | 73.0% | 14.3% |
| Current Balanced | 87.7% | 59.7% | 73.3% | 14.0% |
| Previous Strong | 85.7% | 63.3% | 67.7% | 19.6% |
| Current Strong | 83.3% | 60.7% | 67.0% | 21.3% |

**Source identity remains recoverable.** Strong now uses seven levels per retained spatial coordinate, down from fifteen. On the repeated split the classifier identified the speaker on 180 of 300 clips, down from 197. On the additional split it identified 201, down from 203. Random guessing would average 50. These results give little evidence of a dependable privacy gain, and held-out digit accuracy decreased in Strong on both splits. Timing, recording channel, articulation and prosody can all carry identity. Sessions are unknown and the corpus is small. Do not rely on any mode for anonymity.

## Earlier engine results

The calibration, gesture, pitch transition and runtime measurements that follow were collected before the continuous articulation update. The timing results do not characterize the new default renderer.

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
