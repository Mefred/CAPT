# Verification report

The [latest measurements](clarity-measurements.json) compare engine `c85caa6` with `928a23e`. Tests ran on x86-64 Linux with GCC 14.2. Earlier reports cover [timbre](timbre-measurements.json), [speech](speech-measurements.json) and [initial evaluation](measurements.json).

## Speech comparisons

[Play the level-matched recordings](../examples/listening/README.md). Each pair plays the previous Balanced output first. Both versions use the same target profile fitted to four separate recordings, seed 73 and full atlas. None of the six target readings entered enrollment. The first three prompts informed development. The last three were converted after the engine settings were chosen.

| Sentence | Previous STOI | Current STOI | Previous onset error, dB | Current onset error, dB | Previous target error, dB | Current target error, dB |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Night | 0.727 | 0.737 | 6.35 | 2.13 | 2.68 | 2.32 |
| Question | 0.699 | 0.723 | 17.42 | 1.71 | 1.77 | 1.21 |
| Evening | 0.747 | 0.780 | 2.01 | 1.04 | 1.98 | 2.05 |
| Sleep | 0.780 | 0.794 | 4.95 | 0.87 | 1.86 | 2.15 |
| Ice | 0.823 | 0.828 | 1.24 | 1.14 | 2.21 | 2.16 |
| Dig | 0.707 | 0.672 | 10.64 | 1.43 | 5.23 | 4.37 |
| Mean | 0.747 | 0.756 | 7.10 | 1.39 | 2.62 | 2.38 |

The biggest change is at the start of “Will we ever forget it?” A brief pitch detection before the word could lower the level reference enough to amplify the next sound. The analyzer now waits for sustained quiet voicing and lowers the reference gradually. The renderer smooths voiced gain using a target pitch period. Onset error decreased on all six clips. Across all active windows the mean absolute level error fell from 1.65 to 1.21 dB. Both errors use file-relative levels, so turning an entire file up or down cannot improve the result.

Target error is the average absolute difference in relative level across seven octave bands. It increased on Evening and Sleep. This comparison ignores timing and cannot establish speaker resemblance. STOI estimates how closely short-time speech envelopes follow the source. Mean STOI rose from 0.724 to 0.747 on the three development clips. On the three new clips it fell from 0.770 to 0.765, driven by Dig. On Dig the pitch correlation with the source also fell from 0.563 to 0.476 on jointly voiced frames. These scores do not measure the words understood by a listener or how natural a voice sounds.

### Continuous recordings

Each row uses one continuous stream from BDL, with 350 ms inserted after each sentence. Both versions convert the entire stream independently. Scores exclude added silence. The [trial guide](experiments.md#continuous-speech-trial) gives the procedure.

| BDL prompts | Previous STOI | Current STOI | Sentences with higher STOI |
| --- | ---: | ---: | ---: |
| a0201–a0220, development | 0.714 | 0.725 | 19 of 20 |
| a0401–a0440, additional | 0.687 | 0.703 | 40 of 40 |

The additional 40 prompts were set aside before choosing the settings. All are from the same speaker as five published examples. Adaptation carries over between sentences in each stream. These are paired recordings from one speaker with shared history, so the counts do not represent independent listener judgments or evidence for other speakers.

## Recorded speech

The [spoken digit trial](experiments.md#spoken-digit-trial) covers the same six speakers in both splits. Each split has 300 training and 300 test recordings. The classifiers use the generic target and full atlas. Digit recognition is evaluated with the test speaker included in training and then excluded. The identification test asks which of six speakers produced the input. All classifiers are refitted separately per condition. See [the previous results](timbre-measurements.json) for baseline values.

### Repeated split

Train on indices 10–14 and test on 45–49.

| Condition | Digit accuracy, seen speaker | Digit accuracy, held-out speaker | Source identification | Verification EER |
| --- | ---: | ---: | ---: | ---: |
| Original speech | 95.3% | 76.0% | 87.0% | 8.7% |
| Previous Balanced | 90.7% | 70.3% | 69.0% | 16.3% |
| Current Balanced | 88.3% | 65.3% | 73.7% | 16.1% |
| Previous Strong | 91.0% | 71.3% | 60.0% | 23.0% |
| Current Strong | 90.0% | 67.0% | 58.3% | 23.0% |

### Additional split

Train on indices 30–34 and test on 20–24.

| Condition | Digit accuracy, seen speaker | Digit accuracy, held-out speaker | Source identification | Verification EER |
| --- | ---: | ---: | ---: | ---: |
| Original speech | 96.3% | 76.3% | 87.3% | 8.0% |
| Previous Balanced | 87.7% | 59.7% | 73.3% | 14.0% |
| Current Balanced | 86.0% | 56.0% | 77.3% | 14.0% |
| Previous Strong | 83.3% | 60.7% | 67.0% | 21.3% |
| Current Strong | 84.0% | 57.0% | 63.7% | 20.0% |

**Do not rely on any mode for anonymity.** Strong identification fell from 180 to 175 correct predictions on the repeated split and from 201 to 191 on the additional split. Random guessing would average 50. Balanced identification increased on both splits. Held-out digit accuracy fell for both modes on both splits. These tradeoffs make the clarity gains on longer sentences an unreliable guide to recognition on short, telephone-band digits. Recording channel, articulation and timing can all carry speaker information. Sessions are unknown.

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
