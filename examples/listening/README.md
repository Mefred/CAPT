# Listen to CAPT

## Quality and Fast

The new speech path uses Seed-VC Tiny. The independent benchmark uses the Moonbox export of Seed-VC v2. All references come from the same four separate Kathleen clips. Each file in the first column plays **target, original, Quality**. The last column plays **target, v2, Quality**. Each comparison has half a second of silence between level-matched excerpts.

| Target → original → Quality | Quality only | Fast only | Target → two conversions (BDL, AWB) | Compare to v2 |
| --- | --- | --- | --- | --- |
| [Question](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/question/quality-listen.wav) | [Quality](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/question/quality.wav) | [Fast](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/question/quality-fast.wav) | [Two sources](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/question/quality-same-target.wav) | [Listen](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/question/compare-v2.wav) |
| [Night](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/night/quality-listen.wav) | [Quality](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/night/quality.wav) | [Fast](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/night/quality-fast.wav) | [Two sources](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/night/quality-same-target.wav) | [Listen](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/night/compare-v2.wav) |
| [Evening](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/evening/quality-listen.wav) | [Quality](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/evening/quality.wav) | [Fast](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/evening/quality-fast.wav) | [Two sources](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/evening/quality-same-target.wav) | [Listen](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/evening/compare-v2.wav) |
| [Sleep](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/sleep/quality-listen.wav) | [Quality](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/sleep/quality.wav) | [Fast](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/sleep/quality-fast.wav) | — | — |
| [Ice](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/ice/quality-listen.wav) | [Quality](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/ice/quality.wav) | [Fast](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/ice/quality-fast.wav) | — | — |
| [Dig](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/dig/quality-listen.wav) | [Quality](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/dig/quality.wav) | [Fast](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/dig/quality-fast.wav) | — | — |

[Streamed Evening](evening/stream-fast.wav) uses the optimized CPU model with 800 ms blocks. [How to reproduce the comparisons](../../docs/quality.md) covers model versions, licenses, timing and automatic speech recognition. All models used different recordings for enrollment and testing. The individual 48 kHz files preserve source duration. The model synthesizes at 22.05 kHz and CAPT resamples to 48 kHz.

## DSP comparisons

**Two speakers, one target** · [Night](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/night/same-target.wav) · [Question](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/question/same-target.wav) · [Evening](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/evening/same-target.wav)

Each file plays Kathleen reading the sentence, then the current Balanced results for BDL and AWB. Each person reads at their own pace. Both conversions use the same voice profile and seed. Compare the vowels and the rise and fall of the pitch. The two sources retain different timing and pronunciation.

**Before and after** · [Night](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/night/before-after.wav) · [Question](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/question/before-after.wav) · [Evening](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/evening/before-after.wav) · [Sleep](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/sleep/before-after.wav) · [Ice](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/ice/before-after.wav) · [Dig](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/dig/before-after.wav)

Each pair plays the Balanced version at [d3bd545](https://github.com/Mefred/CAPT/commit/d3bd545) first, pauses for half a second, then plays the current version. Both use the same source, four target training recordings, atlas and seed. The earlier version uses its version 4 profile. The current version uses the version 5 profile with an additional target cycle and pitch span. `previous.wav` is the unchanged output from the previous release. `classic.wav` uses the atlas-only path. The [sentence list](sentences.json) records the source speakers and earlier WAV hashes.

Two source speakers read six sentences. The target is a third person. The six prompts have been used for development. Three additional source readings were converted after selecting the current settings. All six target readings are excluded from enrollment. Each **Listen** file plays the target speaker, the original speaker and the Balanced transformation in that order. Each excerpt uses a constant gain to match RMS levels, with half a second of silence between excerpts. Start at a low volume. Individual recordings retain their original levels.

| Sentence | Comparison | Human recordings | CAPT outputs |
| --- | --- | --- | --- |
| The night was calm and snowy. | [Listen](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/night/listen.wav) | [Target](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/night/target.wav) · [Original](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/night/original.wav) | [Balanced](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/night/transformation.wav) · [Fidelity](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/night/transformation-fidelity.wav) · [Strong](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/night/transformation-strong.wav) |
| Will we ever forget it? | [Listen](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/question/listen.wav) | [Target](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/question/target.wav) · [Original](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/question/original.wav) | [Balanced](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/question/transformation.wav) · [Fidelity](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/question/transformation-fidelity.wav) · [Strong](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/question/transformation-strong.wav) |
| For the twentieth time that evening the two men shook hands. | [Listen](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/evening/listen.wav) | [Target](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/evening/target.wav) · [Original](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/evening/original.wav) | [Balanced](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/evening/transformation.wav) · [Fidelity](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/evening/transformation-fidelity.wav) · [Strong](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/evening/transformation-strong.wav) |
| You must sleep, he urged. | [Listen](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/sleep/listen.wav) | [Target](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/sleep/target.wav) · [Original](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/sleep/original.wav) | [Balanced](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/sleep/transformation.wav) · [Fidelity](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/sleep/transformation-fidelity.wav) · [Strong](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/sleep/transformation-strong.wav) |
| It was edged with ice. | [Listen](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/ice/listen.wav) | [Target](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/ice/target.wav) · [Original](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/ice/original.wav) | [Balanced](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/ice/transformation.wav) · [Fidelity](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/ice/transformation-fidelity.wav) · [Strong](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/ice/transformation-strong.wav) |
| Get down and dig in. | [Listen](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/dig/listen.wav) | [Target](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/dig/target.wav) · [Original](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/dig/original.wav) | [Balanced](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/dig/transformation.wav) · [Fidelity](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/dig/transformation-fidelity.wav) · [Strong](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/dig/transformation-strong.wav) |

### Second readings

| Sentence | Second source | Original | Previous Balanced | Current Balanced | Target → BDL conversion → AWB conversion |
| --- | --- | --- | --- | --- | --- |
| Night | AWB | [Original](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/night/other-original.wav) | [Previous](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/night/other-previous.wav) | [Current](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/night/other-transformation.wav) | [Listen](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/night/same-target.wav) |
| Question | AWB | [Original](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/question/other-original.wav) | [Previous](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/question/other-previous.wav) | [Current](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/question/other-transformation.wav) | [Listen](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/question/same-target.wav) |
| Evening | BDL | [Original](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/evening/other-original.wav) | [Previous](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/evening/other-previous.wav) | [Current](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/evening/other-transformation.wav) | [Listen](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/evening/same-target.wav) |

## Offline player

Download the **CAPT-listener** artifact from a successful [CAPT checks run](https://github.com/Mefred/CAPT/actions/workflows/test.yml) and unzip it. To build it locally from the repository root, run `make player` or `python3 tools/player.py` with Python 3.10 or later. Open `CAPT-listener.html` in a browser. A local build places it under `build/`. The file contains the audio and credits and works without a network connection.

Press Space to play or pause. Choose a pair in **Compare**. Press **A** and **B** to switch while playing or **1** and **2** for the original and target. For Night, Question and Evening, press **3** for the second reading and **4** for its conversion. Pairs involving Quality use the second Quality conversion. Historical DSP pairs use Balanced. Switching readings restarts playback. Use the waveform to seek and **Loop** to repeat the sentence.

**Blind test** randomly assigns the two versions to A and B. Both show the original waveform to hide visual clues. Press **Reveal versions** to see which one you preferred. All tracks for each sentence are matched by RMS level. The second speaker is hidden during blind tests. The player saves no responses.

To check playback locally, install the optional Python package `playwright` and run `python3 tests/player.py`. The check uses Chrome or Chromium from your path. If neither is present, install Chromium with `python3 -m playwright install chromium`.

## What each file contains

- `target.wav` is a real recording of the target speaker reading the sentence. It is held out of enrollment and never enters conversion.
- `original.wav` is the source speaker's recording in CAPT's input format. The speaker, pace and duration can differ from the target.
- `transformation.wav` is the direct Balanced output. The other two transformations use the same target and seed with Fidelity and Strong precision. All preserve the original sample count. No postprocessing was applied to these three outputs.
- `listen.wav` is the level-matched comparison. The other files can be played separately in each folder.

All files are 48 kHz mono PCM16 WAV. The [four enrollment clips](training/) are different sentences by the target speaker. The [manifest](enrollment.json) contains 34 manually selected acoustic regions with approximate gesture labels. The compiler accepted eight pulses, two bursts and 17 vowel intervals for the aggregate excitation cycle. The target profile and source packet streams are regenerated locally.

## Measurements

CAPT used a 32,768-node atlas, seed 73, speech pitch mapping and the default three-hop lookahead. Median estimated pitch across voiced frames is shown in Hz.

| Sentence | Original duration | Target | Original | Balanced | Fidelity | Strong |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Night | 1.625 s | 157.7 | 136.2 | 168.5 | 167.8 | 168.6 |
| Question | 1.295 s | 180.0 | 128.4 | 166.1 | 165.4 | 166.4 |
| Evening | 3.500 s | 169.7 | 127.1 | 158.1 | 159.3 | 158.3 |
| Sleep | 1.735 s | 164.3 | 121.1 | 162.9 | 155.5 | 153.8 |
| Ice | 1.495 s | 158.2 | 127.5 | 161.2 | 161.2 | 161.0 |
| Dig | 1.485 s | 165.5 | 118.7 | 148.5 | 148.7 | 148.0 |

CAPT’s observer measured the pitch table. Median pitch gives only one aspect of a voice.

| Sentence | Previous STOI | Current Balanced STOI | Previous voicing agreement | Current voicing agreement |
| --- | ---: | ---: | ---: | ---: |
| Night | 0.737 | 0.724 | 93.2% | 95.4% |
| Question | 0.723 | 0.706 | 95.2% | 95.2% |
| Evening | 0.780 | 0.759 | 89.7% | 89.5% |
| Sleep | 0.794 | 0.775 | 97.5% | 97.5% |
| Ice | 0.828 | 0.815 | 90.4% | 89.5% |
| Dig | 0.672 | 0.659 | 89.1% | 89.6% |

These comparisons use the source recording as the time reference. Praat independently measured whether the source and output were voiced at the same times. STOI measures how closely the short-time speech envelopes track each other. The [full results](../../docs/results.md) include target spectral balance, additional sentences and source identification. Naturalness and anonymity remain unproven.

## Reproduce the DSP test

From the repository root, with the dependencies in the [main guide](../../README.md) installed, run

```sh
make -j2
make atlas
OPENBLAS_NUM_THREADS=1 python3 tools/listening.py
```

This rebuilds the target profile, converts each primary input in all three modes and each second source in Balanced and compares the results byte for byte with independent packet replay and the checked-in files. It regenerates `classic.wav` with `--classic`, verifies the SHA-256 digest of the previous release and checks both listening sequences. The `--write` switch preserves the historical WAVs. It writes intermediates to a temporary directory. The reference build used GCC 14.2, Python 3.12, NumPy 2.3.5 and SciPy 1.17.0 on x86-64 Linux. Floating-point differences between builds can affect the output. Use `--audio-only` to check the packaged audio without rebuilding the atlas. Use `--write` to intentionally replace the generated files.

For the [speech metrics](../../docs/results.md#speech-comparisons), install `pystoi==0.4.1` and run `python3 tools/speech_trial.py`. The optional `--smoke` check repeats conversion with the 512-node starter atlas. The 0.60 threshold on each example is a regression alarm for this implementation.

## Recording credits and permissions

**Sources** — CMU ARCTIC, John Kominek and Alan W. Black, Carnegie Mellon University, copyright 2003. The [CMU notice and disclaimer](CMU-LICENSE.txt) apply. These are modified copies. The 16 kHz recordings were resampled to 48 kHz with SciPy polyphase resampling and rounded to PCM16. Night, Question, Sleep, Ice and Dig use the complete BDL clips. The BDL second reading of Evening also uses the full clip. AWB recordings exclude surrounding room noise. The retained time ranges are 0.30–2.45 seconds for Night, 0.24–1.75 seconds for Question and 0.30–3.80 seconds for Evening. Files named `transformation*.wav` are DSP resyntheses. The Quality, Fast and v2 outputs use the optional models linked above. The comparisons combine the recordings and outputs as described above.

| Folder | Speaker and prompt | Recording source |
| --- | --- | --- |
| Night | BDL a0473 | `bdl-a0473.wav` in the [BDL archive](https://huggingface.co/datasets/MikhailT/cmu-arctic/blob/b88ad416e092c4dfdffc6071f4b8e2d057a160f9/data/bdl-00000-of-00001-0c683a89629915f1.parquet) |
| Question | BDL a0005 | `bdl-a0005.wav` in the same archive |
| Evening | AWB a0003 | [CMU US AWB ARCTIC recording](https://github.com/NearLinHere/voxforge_cmu_us_awb_arctic/blob/3e7ed33cb1cfdc2cabe45b3139e599cdfab7f25f/wav/arctic_a0003.wav) |
| Sleep | BDL a0100 | `bdl-a0100.wav` in the same BDL archive |
| Ice | BDL a0193 | `bdl-a0193.wav` in the same BDL archive |
| Dig | BDL a0346 | `bdl-a0346.wav` in the same BDL archive |
| Night, second reading | AWB a0476 | [CMU US AWB ARCTIC recording](https://github.com/NearLinHere/voxforge_cmu_us_awb_arctic/blob/3e7ed33cb1cfdc2cabe45b3139e599cdfab7f25f/wav/arctic_a0476.wav) |
| Question, second reading | AWB a0005 | [CMU US AWB ARCTIC recording](https://github.com/NearLinHere/voxforge_cmu_us_awb_arctic/blob/3e7ed33cb1cfdc2cabe45b3139e599cdfab7f25f/wav/arctic_a0005.wav) |
| Evening, second reading | BDL a0003 | `bdl-a0003.wav` in the same BDL archive |

**Target and enrollment** — [Rhasspy voice dataset, Kathleen](https://github.com/rhasspy/dataset-voice-kathleen/tree/c51cb971036a127359b43c621f26ca5081eab13e), released under [CC0 1.0](CC0-1.0.txt). The 48 kHz recordings were downmixed by averaging the two channels and rounding to PCM16. The original file names in the dataset's `data/` directory are listed below.

| Use | Original file | Prompt |
| --- | --- | --- |
| Night target | `arctic_a0473_1592704836.wav` | The night was calm and snowy. |
| Question target | `arctic_a0005_1592748459.wav` | Will we ever forget it. |
| Evening target | `arctic_a0003_1592748500.wav` | For the twentieth time that evening the two men shook hands. |
| Sleep target | `arctic_a0100_1592746234.wav` | You must sleep, he urged. |
| Ice target | `arctic_a0193_1592712891.wav` | It was edged with ice. |
| Dig target | `arctic_a0346_1592709005.wav` | Get down and dig in. |
| Training | `arctic_a0329_1592709348.wav` | Ah, indeed. |
| Training | `arctic_a0102_1592746203.wav` | He will follow us soon. |
| Training | `arctic_a0098_1592746254.wav` | Shall I carry you. |
| Training | `arctic_a0333_1592709296.wav` | This is no place for you. |

These credits identify the source material. No endorsement is implied.
