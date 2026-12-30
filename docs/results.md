# Verification report

For the optional pretrained path, see [Quality, Fast and the Seed-VC v2 comparison](quality.md). The tests below concern the non-neural DSP engine.

The [measurements](phonation-measurements.json) compare engine `55a83e0` with `d3bd545`. Earlier measurements cover [clarity](clarity-measurements.json), [timbre](timbre-measurements.json), [speech](speech-measurements.json) and [initial evaluation](measurements.json).

## Speech comparisons

[Listen to the same target from two sources](../examples/listening/README.md). Each comparison plays the real target, then the Balanced conversions of BDL and AWB. The new profile estimates a typical excitation cycle from 17 vowel intervals and maps spoken pitch to the target's register and range. Both releases use the same four training recordings, full atlas and seed 73. None of the six evaluation readings by Kathleen entered enrollment or conversion.

The second reading of Night in commit `a74876a` used AWB a0473, a different sentence from BDL a0473. We replaced it with AWB a0476, verified the spoken sentence and recomputed both three-reading comparisons below. The primary readings are unchanged.

The six primary readings informed development. A second speaker read three of those same sentences. Those additional recordings were converted after selecting settings. Because each person reads at a different pace, these measurements compare distributions of voiced sounds across each recording. Smaller differences indicate a closer acoustic match on that measure.

| Recordings compared | Pitch, Hz | Relative harmonics, dB | Voiced bands, dB | Harmonics-to-noise ratio, dB |
| --- | ---: | ---: | ---: | ---: |
| Six primary readings vs. target, previous → current | 13.06 → 10.32 | 6.49 → 3.18 | 4.61 → 2.94 | 2.98 → 2.54 |
| Three second readings vs. target, previous → current | 10.50 → 9.65 | 6.36 → 3.32 | 3.90 → 2.16 | 2.94 → 2.76 |
| Two conversions of the same sentence, previous → current | 5.94 → 5.06 | 1.21 → 1.24 | 1.40 → 1.38 | 0.94 → 1.13 |

Relative harmonic levels moved closer to the target for five of the six primary readings. On Night the difference increased from 3.70 to 3.82 dB. Across whole recordings the seven-band octave error fell from 2.38 to 2.10 dB. Differences *between* converted speakers grew on two of the four voiced measures. The target match on average can improve while the source speakers remain distinguishable. The sample includes only one target and two sources. There is no human listening result for naturalness or speaker similarity.

### Speech clarity

STOI measures how closely short-time speech envelopes follow the original speaker. Changing pitch and vocal tract can reduce STOI even if listeners still understand the words. Scores fell on all six primary readings and on both continuous streams.

| Recordings | Previous Balanced | Current Balanced |
| --- | ---: | ---: |
| Six primary readings | 0.756 | 0.740 |
| BDL a0201–a0220 | 0.725 | 0.709 |
| BDL a0401–a0440 | 0.703 | 0.689 |

Each BDL stream carries adaptation between sentences. Both sets have been used in previous experiments. See the [trial guide](experiments.md#continuous-speech-trial) for reproduction instructions.

## Recorded speech

The [spoken digit trial](experiments.md#spoken-digit-trial) uses the enrolled Kathleen profile for all six speakers. It trains on indices 30–34 and tests on 20–24, with 300 recordings in each split. The same engine runs both versions of the target profile. Each condition gets its own classifier. The held-out digit test excludes the test speaker from training. In the identification test all speakers are in training, and the classifier tries to recover the source from the converted audio. [Earlier trials](clarity-measurements.json) used the generic voice.

| Condition | Digit accuracy, seen speaker | Digit accuracy, held-out speaker | Source identification | Verification EER |
| --- | ---: | ---: | ---: | ---: |
| Original speech | 96.3% | 76.3% | 87.3% | 8.0% |
| Previous Balanced | 86.0% | 56.3% | 73.7% | 15.4% |
| Current Balanced | 87.7% | 61.3% | 73.7% | 15.0% |
| Previous Strong | 83.7% | 58.7% | 71.7% | 17.6% |
| Current Strong | 85.3% | 57.3% | 70.3% | 16.3% |

**Do not rely on any mode for anonymity.** The classifier recovered 221 of 300 sources in Balanced and 211 in Strong. Guessing would average 50. Timing, articulation and recording conditions can all carry identifying information. The experiment measures one classifier on a small dataset. It cannot tell us how often listeners would hear the target as the speaker.

## Streaming check

The full atlas and updated profile processed 60 seconds of Evening in the stress harness. Over 24,000 hops the median was 0.412 ms, p99 was 1.605 ms and the longest was 23.10 ms. There were 114 hops over 2.5 ms and no simulated underflows or drops. The harness uses a logical playback clock. A physical audio device could still underrun.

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
