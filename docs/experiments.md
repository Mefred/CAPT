# Calibration and experiments

## Reproducible synthetic material

`make demo` builds a 364-hop training script and a separate 368-hop test script, renders them, compiles a guided target, generates four comparison signals, converts the original waveform through packets and scores the result. No corpus, external music or microphone input is needed. Use a different directory for personal recordings. Keep the `build/` directory disposable.

## Target manifest

Use the JSON structure in [examples/enrollment.json](../examples/enrollment.json). Each recording path is relative to the manifest. Use 48 kHz mono audio. Segments must be in increasing order, with integer inclusive start and exclusive end in samples. Gaps break coarticulation history. Only `split: test` is held out. Use separate, independently recorded utterances. Use one entry per recording. The compiler rejects duplicate paths, symlinks or hard links to the same input, unrecognized split labels and output paths that alias an input. Distinct copies of the same recording still need manual exclusion. Hold out speakers, prompts and sessions separately when testing generalization.

Each segment has a landmark label. It can also have `q` with exactly 16 coordinates in [−1,1], a numeric `regime` from 0 through 6, and a normalized `effort` annotation in [−1,1]. For whispers specify regime 5. Regime 4 widens admissible GCI intervals. Labels provide the same initial conditions for enrollment and independent control. The table in `anchor()` is the frozen mapping. These names denote approximations to gestures, with no claim of language-independent phoneme equivalence.

| Region | Labels |
| --- | --- |
| Reference and vowels | neutral, a, mid, i, u, e, o, open, schwa |
| Frication | f, th, s, sh, palatal, x, uvular, pharyngeal, h |
| Oral seals | close_p, close_t, close_k |
| Complete radiated releases | p, t, k |
| Other gestures | m, n, ng, l, r, double, aspirate, tap |

The compiler skips saturated and near-constant annotations. It requires clean material of at least 25 ms for the global fit. In practice provide multiple periods and several longer contexts. Mark only the isolated release as a burst, excluding any following vowel. The stored radiated snippet is tapered and limited to 40 ms. Pulses need at least 50 ms of input with periodic evidence, three interior cycles and acceptable cycle consistency. Inspect the accepted counts.

### What is fitted

New profiles are plain text beginning with `CAPTVOICE5`. The reader accepts versions 3 and 4. Older targets keep their previous synthesis behavior. The six tract values are section count, back and front log-area offsets, nasal scale, damping and terminal reflection. A bounded coordinate search minimizes a Huber spectral loss plus a physical prior, using up to six contexts per label. Twelve further global values describe pitch reference and spread, lower and upper range, gain, open fraction, jitter, shimmer, time constant, speed, effort slope and residual breath. Range and speed use fixed defaults. The generic target uses fixed defaults throughout.

The timbre line introduced in version 4 holds eleven numbers. The first three control low-frequency weight, upper vowel tilt and high-frequency breath level. They are fit from the median relative powers of voiced vowel segments at 80–350, 1,250–4,500 and 6,900–15,000 Hz. The weight and tilt corrections use bounded gains. With fewer than six usable vowels they shrink toward neutral. The breath level is limited to 0.018 of the target level. Four pairs of centroid and RMS width in Hz follow, ordered by labial, dental, alveolar and postalveolar place. Welch spectra use 20 ms Hann windows at a 5 ms step. Only frication with enough high-frequency support can update a place. Missing places use broad defaults. All estimates use only the accepted training segments. These are descriptive properties of the recorded target and may include microphone coloration.

Local coordinate descent fits only mechanism-specific residuals with shrinkage. The compiler fits the time constant on successive gestures using within-segment log-band covariance at 0, 1, 2, 4 and 8 updates of 5 ms. The predicted trajectory uses the calibrated tract and a ten-hop moving average over up to 24 observations. Lags without pairs are omitted. The report counts all available within-segment pairs. Set `--structural-weight 0` for the ablation. The objective uses a staged approximate fit. No cross-recording pairs or test examples participate. The compiler loads the serialized target into the C++ renderer before replacing an existing profile. For each clean held-out segment with a spectral observation, excluding seals and releases, it computes spectral Huber losses for three predictions. The default tract uses the annotated coordinates. The fitted base tract uses the same coordinates. The local result additionally uses the production residual lookup at the measured register and annotated effort. Lower values indicate a closer spectral fit. These static diagnostics omit dynamics and pulse matching. The report separates skipped, held-out and scored segment counts. Integration tests confirm that adding the held-out recording leaves every byte of the profile unchanged.

The excitation estimate uses regularized inversion of the calibrated, radiated impulse response with a flat microphone assumption. Supply recordings corrected for known microphone coloration. A low-pass filter stabilizes negative derivative peak extraction. A bounded dynamic program searches up to 12 predecessor peaks, with modal intervals 0.65–1.35 periods and irregular intervals 0.4–2.0. Accepted cycles are aligned, resampled by Fourier interpolation to 256 values, normalized and quality-ranked by similarity to their segment mean. The profile stores up to eight per regime, each with four scalars and its phase table. The loader precomputes nine bandwidth variants. One pulse occupies 9,232 bytes of table and metadata in memory. There are at most 256 mechanism buckets of 16 entries. Each entry contains 34 scalars. The loader bounds all quantities. File size and accepted counts are printed by the compiler.

### Fitting the voiced excitation

Mark several clean, sustained examples across at least two vowel labels. The compiler uses only training intervals. It takes up to 32 windows of 45 ms per eligible vowel with a 10 ms base step. It requires a local correlation peak above 0.5 near the annotated interval’s estimated pitch (70–450 Hz) and a supported fundamental. Each window supplies harmonics below 4.6 kHz. A 1% peak-power regularizer limits inversion of deep tract nulls. The [design notes](design.md#target-phonation-and-speech-range) explain alignment and synthesis. The pitch span uses the 10th–90th percentile range of reliable voiced target pitch in semitones divided by 1.65. Four usable intervals, two different labels and 16 reliable pitch frames are the minimum. The compiler reports `voiced_intervals` as zero if this fit is unavailable. Existing profiles need re-enrollment to use the extension.

## Independent analyzer checks

```sh
build/capt analyze source.wav test.capt --atlas build/full.atlas --trace test.private.csv
python3 tools/evaluate.py events test.capt test.private.csv labels.json
python3 tools/pitch_probe.py
```

Use a single recording object containing a `segments` array for labels. Optional integer `flags` overrides the landmark's expected bits, for example 32 to isolate voicing. The analyzer compares the represented hop start against each interval. Proposal, screen and beam columns report place and event unions separately. They cannot establish that a single candidate carried every bit simultaneously. Committed results include per-place confusion, deferral fraction and nearest event timing. Test labial, alveolar and velar releases separately from the deferred interval. Independently verify boundaries for contrasts such as sip/ship, pat/bat, cap/cat, bit/beat and light/right.

Trace state codes in order from 0 are warmup, active, uncertain, unknown, silence, clipped, degraded, discontinuity, recovery and flush. Clipping and CPU flags are separate. A partial file ends on the last real sample. These traces contain private diagnostic data and are never needed by the renderer.

## Independent renderer checks

```sh
python3 tools/drive.py examples/trajectory.json build/controls.capt --factorial build/demo.voice
```

Each event specifies hops, label and optional flags, class-derived coordinates `q`, six expression values `e`, regime, pitch, pitch tag, phrase start, deferred place and release offset code. `silence` is an additional script label. Use exactly one hop for each release. Files A/B use analytical excitation and C/D permit enrolled pulses and bursts. A/C use parallel resonators, B/D use scattering. Verify that the selected profile actually has compatible primitives. Compare loudness-matched copies under randomized blind labels alongside a real target reference and an unrelated speaker. Keep the original files for acoustic measurements.

## Sweeps and metrics

```sh
python3 tools/sweep.py source.wav build/full.atlas build/trial --profile target.voice --annotations labels.json
python3 tools/evaluate.py compare source.wav converted.wav
python3 tools/evaluate.py leakage enrollment.wav converted.wav
python3 tools/evaluate.py ratings panel.csv
python3 tools/evaluate.py privacy cohort.csv
```

Use a fresh destination directory, since matching filenames are overwritten. The sweep exports `comparison.json`, WAVs, packets and private diagnostics. It holds the seed and lag constant. Greedy retains one path, fixed retains 16 without partial commitment, partial defers without quotas and diverse adds quotas. The screen ablation interpolates neighboring slices instead of selecting the closest length. Dense rescoring independently simulates every distinct proposed shape before pruning and can exceed live limits. Renderer switches isolate primitives, posture smoothing, microstructure, residuals, turbulence ports and filters. Pure primitive mode still falls back to the analytical base if the bank is empty or incompatible. For physical-only tests omit the profile or use a global-only calibrated profile. Compare separate atlas builds with and without `--geometry-only`.

The paired comparison analyzes equal-length prefixes. It reports relative pitch after removing median transposition, interval errors on adjacent voiced pairs, voicing agreement, nearest run boundaries, energy and high-band correlations, structural distances and available LPC formants. These are engineering diagnostics. For independent assessments use manually aligned notes, transcripts and listener judgments. A leakage scan removes the local mean in both windows and tests up to 64 normalized 50 ms fragments for exact or near-exact reuse. It cannot rule out reconstruction attacks.

Use a ratings CSV with columns `listener,speaker,utterance,naturalness,similarity,abx`. The first two ratings are 1–5 and ABX is 0 or 1. Optional `words,words_hyp,phones,phones_hyp` contain whitespace-separated references and hypotheses. Results include separate cluster bootstrap intervals over listeners, speakers and utterances and mean per-utterance edit rates. Analyze one condition at a time.

For closed-set identification use `speaker,session,split,wav,packets` with paths relative to the CSV and splits train/test. The same speakers must occur on both sides with disjoint recording sessions. Supply balanced trials. A recording or packet file used on both splits is rejected even when the session labels differ. Check separately for copies under new filenames. The ridge classifiers fit only on training examples. They examine converted acoustic summaries, prosody, timing, place frequencies, packet summaries and the joint representation. The output includes identification, pooled multi-utterance accuracy, sampled ROC and approximate equal-error rate. Run content-matched and unrestricted material separately, once per privacy mode and target. Stronger adaptive attacks, listening tests and external comparison systems require independent study.

## Runtime

```sh
make build/stress
build/stress build/full.atlas build/trajectory.wav 1800 build/demo.voice
SDL_AUDIODRIVER=dummy build/capt live 3 --atlas build/full.atlas
```

The first command after compilation processes 720,000 hops as fast as possible through a logical capture and playback clock with varying callback partitions. Timings include the queue adapter, analyzer, projection and renderer. The final flush is outside hop timings. Simulated callback progress cannot reveal hardware underflow. The second command uses asynchronous dummy devices and no microphone. To assess real devices, use headphones, run `live 1800` on an idle system and under contention, log the reported losses and independently measure physical delay with loopback. A hop longer than 2.5 ms can consume reserve without necessarily missing its playback deadline.

## Spoken digit trial

For a repeatable small vocabulary test, use the [Free Spoken Digit Dataset by Jakobovski and contributors](https://github.com/Jakobovski/free-spoken-digit-dataset) under [CC BY-SA 4.0](https://creativecommons.org/licenses/by-sa/4.0/). Fetch the corpus separately. Keep the checkout and recordings local.

```sh
make -j2 all
make atlas
git clone https://github.com/Jakobovski/free-spoken-digit-dataset.git build/fsdd
git -C build/fsdd checkout 26eb9aaf76e81b692f806f9140c2d2777410d7a1
OPENBLAS_NUM_THREADS=1 python3 tools/digit_trial.py build/fsdd build/full.atlas > build/digits.json
```

The default run uses six speakers, ten digits, indices 0–4 for testing and 5–9 for training. Increase the latter with `--train 45`. To use disjoint recording indices for a second trial, add `--test-start 45 --train-start 10` to the default command. The additional split uses `--test-start 20 --train-start 30`. The current report uses `--modes balanced strong` for both splits. Test and training ranges must not overlap. Input is resampled from 8 to 48 kHz. A fixed shuffle (seed 736) orders each speaker and split separately. Examples are separated by 320 ms of silence within a stream. The decoder resets between streams. Generic rendering uses three projections of the same packet sequence. Temporary audio is deleted on completion.

Both input and output are evaluated at 8 kHz with 13 cepstral coefficients from 24 triangular bands, summarized in 1, 3 and 8 temporal bins. Each condition trains its own kernel ridge digit classifier with all training speakers or all except the test speaker. A separate linear ridge classifier tries to identify the source speaker in the closed set, with all six speakers on both sides. Scores can reflect channel, duration, trimming and adaptation. Sessions are unknown. This trial measures neither transcription in conversation nor cross-session anonymity.

To evaluate an enrolled voice, add `--profile path/to/target.voice` to the digit trial. The same voice is used on both sides of each split. Keep the generic and enrolled trials separate.

## Continuous speech trial

The [listening set](../examples/listening/README.md) includes reference originals and targets from different people. `tools/speech_trial.py` uses the original source as the time-aligned reference for short-time objective intelligibility (STOI). The target speaker reads at a different rate, which makes that take unsuitable as a time-aligned reference. The score uses full 48 kHz mono signals, divided by 32768, passed to the standard non-extended algorithm in pystoi. No time alignment or per-case optimization is applied.

Run these commands after `make -j2` and `make atlas`. The last command takes a local copy of the [CMU ARCTIC BDL Parquet archive](https://huggingface.co/datasets/MikhailT/cmu-arctic/blob/b88ad416e092c4dfdffc6071f4b8e2d057a160f9/data/bdl-00000-of-00001-0c683a89629915f1.parquet).

```sh
OPENBLAS_NUM_THREADS=1 python3 tools/listening.py
python3 -m pip install pystoi==0.4.1
OPENBLAS_NUM_THREADS=1 python3 tools/speech_trial.py --smoke
make demo
python3 -m pip install praat-parselmouth==0.4.7
OPENBLAS_NUM_THREADS=1 python3 tools/speech_trial.py --praat
python3 -m pip install pyarrow
OPENBLAS_NUM_THREADS=1 python3 tools/speech_trial.py --bdl /path/to/bdl.parquet
```

The BDL trial selects a0201 through a0220 for development and a0401 through a0440 for a separate check, each in numeric order. Each set starts with fresh analyzer and renderer state. It converts 16 kHz PCM to 48 kHz with polyphase resampling, rounds to PCM16 and inserts 350 ms of silence after each recording. Each condition processes the same continuous stream, keeping adaptation across the gaps. Each sentence is scored separately without the inserted silence and given equal weight. The comparison uses the same four target training recordings, full atlas, Balanced mode and seed 73 throughout. The speaker is the same as in five published examples. All six primary examples and both BDL streams have been used in development or previous evaluations.

To compare releases, fit the same four training recordings with each version's compiler. The previous build reads version 4 profiles. The latest build also reads version 5. The digit comparison uses the current engine with each profile in turn.

```sh
git worktree add --detach build/previous-release d3bd545
make -C build/previous-release -j2 build/capt
export OPENBLAS_NUM_THREADS=1
python3 build/previous-release/tools/enroll.py examples/listening/enrollment.json build/previous.voice
python3 tools/enroll.py examples/listening/enrollment.json build/kathleen.voice
python3 tools/speech_trial.py --smoke --praat --bdl /path/to/bdl.parquet --previous-binary build/previous-release/build/capt --previous-profile build/previous.voice
python3 tools/target_trial.py
for voice in build/previous.voice build/kathleen.voice
do
  python3 tools/digit_trial.py build/fsdd build/full.atlas --profile "$voice" --test-start 20 --train-start 30 --modes balanced strong
done
```

The level comparison uses 20 ms rectangular windows at a 5 ms step. Each window is measured in dB relative to the whole file's mean square, with a floor of −80 dB. Active level error is the mean absolute source-to-output difference where the source lies within 30 dB of its loudest window. Onset error averages the first seven consecutive windows beginning with the first active window, spanning 50 ms. Both metrics ignore overall file gain. The starter atlas smoke test checks for at least 0.60 STOI and at most 5 dB onset error on each of the six examples. These are regression checks for the included files.

STOI was developed for degraded speech with a matching reference voice. Pitch, voice and vocal tract changes can lower it even for clear words. A high score can also reward keeping characteristics of the original speaker. Interpret it alongside listening, source identification and recognition tests. It gives no percentage of correctly understood words.

The optional pitch check uses Praat autocorrelation between 70 and 400 Hz, sampling every 2.5 ms. It compares voicing decisions at every measured frame and computes Pearson correlation of the estimated frequencies in Hz only where both clips were judged voiced. These are diagnostic estimates. Different pitch trackers can disagree at onsets, offsets and transitions.

The report also compares long-term spectral balance with the separately recorded target sentence. It integrates Welch power in seven octave bands centered on 125 Hz through 8 kHz, divides each energy by the sum across those bands, converts to dB and averages absolute deviations. This measurement ignores timing and gain. It can improve through spectral coloration alone and does not establish perceptual similarity. The packaged examples use `classic.wav` for the original atlas-only system and `previous.wav` for the output at `d3bd545`. The BDL trial regenerates classic and current conversions and optionally the previous conversions. See [the archived report](clarity-measurements.json) for measurements from the previous build.

## Comparing two sources with one target

`tools/target_trial.py` compares all six primary readings with the target and repeats the comparison on Night, Question and Evening using the other speaker. It also compares the two sources directly before and after conversion. The script reads the published WAVs. The independent readings need no time alignment.

Praat estimates pitch by autocorrelation from 70 to 380 Hz every 5 ms. We retain voiced 37.5 ms frames within 23 dB of the loudest frame. The pitch summary uses the 10th, 50th and 90th percentiles. The harmonics-to-noise ratio uses the 25th, 50th and 75th percentiles of Praat's cross-correlation estimate on the same frames.

For each Hann-windowed frame we find peak spectral power within 0.35 times the fundamental frequency of each of the first nine harmonics. The harmonic summary uses the median level of each of harmonics 2–9 relative to the first harmonic in dB. The band summary averages log power in 14 fixed bands from 90 Hz to 15 kHz after normalizing by the total power in those bands per frame. We take the mean absolute difference between each pair of summaries and weight each sentence equally. The [raw report](phonation-measurements.json) lists the exact band edges and per-sentence differences.
