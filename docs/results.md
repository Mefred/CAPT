# Verification report

The checks use synthetic waveforms and controlled gestures. No person supplied a voice profile, independent speech corpus, hardware loopback, human transcript or listener panel. Results describe this implementation in a shared Linux container with GCC 14.2, two CPU cores of cgroup quota and variable contention. They do not establish identity preservation, anonymity, intelligibility or human-level quality.

## Correctness

- C++ tests check all 256 bit positions, nested signed quantizers, zero, legal payloads, counter wrap, duplicate and dropped releases, every integer release offset, randomized replay, table bandwidth, saturation and malformed inputs.
- A constructed beam with 16 cheaper labial hypotheses and one velar hypothesis retains the velar competitor through a quota. A separate 99-hop quiet seal resolves on an alveolar burst. Deferred histories differing only in place-specific controls produce identical bytes and rendered samples.
- The static impulse response matches a separate frequency-domain transmission-line calculation within 0.003 absolute complex error at 120, 500, 1300, 2200 and 4700 Hz. Tests cover oral, nasal, lateral and simultaneous outlets. Another test changes geometry and seals for 10,000 steps and checks a per-step unforced energy bound.
- Integration tests calibrate from independent gesture labels, produce four distinct renderer outputs, delete the source and compare independent replay with direct conversion byte for byte. They also exercise malformed streams, every decoder policy, privacy nesting, partial blocks, EOF, privacy metrics and annotation diagnostics.
- The test suite passed under the normal build. The C++ core was also exercised with AddressSanitizer and UndefinedBehaviorSanitizer. The repository workflow repeats these checks on Linux.

## Pitch transition test

`python3 tools/pitch_probe.py` measures the selected pitch within 3% of the new frequency for 64 evenly spaced sinusoid phases. These are the earliest **sampled** deadlines at which all phases passed. Oracle reset starts a new observer at the known step. It has no access to later samples.

| Change | Observer | Oracle reset |
| --- | ---: | ---: |
| 120 → 200 Hz | 15 ms | 12.5 ms |
| 160 → 250 Hz | 15 ms | 12.5 ms |
| 180 → 90 Hz | 40 ms | 25 ms |
| 100 → 175 Hz | 25 ms | 12.5 ms |
| 160 Hz → silence | 5 ms | 5 ms |

None of the four pitch steps reached the 3% criterion at 7.5 ms. A fixed three-hop commit delay cannot guarantee immediate pitch recovery. Suppressing stale pitch on silence is easier than estimating a new period.

## Throughput

The stress harness cycles a 0.91-second synthetic trajectory through the full atlas, enrolled profile, logical input clock, worker and output adapter. Times are elapsed microseconds per hop. Two 720,000-hop development runs each represent 30 minutes of signal. They ran during other builds and tests, before final aspiration and spectral calibration changes. The final build was rechecked separately. The output adapter advances on a logical clock, so a slow CPU hop does not force an underrun in this experiment.

| Run | Mean | Median | p99 | p99.9 | Max | Above 2500 µs | RTF |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Development A | 487 | 94 | 2235 | 5982 | 71299 | 4119 | 0.195 |
| Development B | 530 | 105 | 2517 | 33387 | 64495 | 7389 | 0.212 |
| Final, 24,000 hops | 640 | 349 | 2377 | 4193 | 59220 | 167 | 0.256 |

The final one-minute logical run used 43,400 KiB peak resident memory. No queue loss was observed on that simulated clock. A separate three-second SDL2 dummy-device run under contention recorded 432 underflow samples, three late blocks and zero input overruns. The dummy driver does not reproduce device timing. These results support the average CPU budget on this workload and show that deadlines remain a risk. Do not treat the 15 ms scheduled sample offset as a measured capture-to-playback delay.

## Gesture recovery and known failures

For the final full-atlas sweep, use the demo's first recording object as the label file. These are development examples that influenced tuning. They are not held-out evidence.

```sh
make demo atlas
python3 -c 'import json; print(json.dumps(json.load(open("examples/enrollment.json"))["recordings"][0]))' > build/labels.json
python3 tools/sweep.py build/trajectory.wav build/full.atlas build/trial --annotations build/labels.json --profile build/demo.voice
```

| Gesture | Expected event bits observed | Correct coarse class |
| --- | ---: | ---: |
| s | 36/36 | 2/36 |
| i | 90/96 | 90/96 |
| a | 111/115 | 99/115 |
| n | 6/28 | 6/28 |

The t burst had one correctly placed release trigger. Its annotated sample interval spans seven hops. A single trigger is expected. Frication was detected reliably in this example but the place was usually postalveolar instead of alveolar. The short nasal gesture often retained the preceding vowel or switched to multiple constrictions. Vowel accuracy improved after reducing aspiration at high frequencies and adding the third glottal pole. That adjustment did not uniformly improve pitch and voicing metrics. An independent synthetic English utterance from eSpeak NG had about 75% measured voicing agreement and 0.25 relative pitch correlation in generic speech mode. The same observer analyzed both sides, so these are rough diagnostics.

On the demo, the screened and dense decoders agreed on event flags and place at all hops. Screen-only agreed at 95.9%. Partial without quotas also agreed at every hop. This small example cannot establish a perceptual advantage from diversity. The constructed beam counterexample tests the reason for retaining alternatives.

No blinded naturalness or similarity scores, physical latency, general-purpose transcription accuracy, cross-speaker privacy result or real enrollment fidelity is claimed. Before using CAPT as a voice converter, measure those outcomes independently and check the stop, nasal, frication, pitch and scheduling failure cases above.
