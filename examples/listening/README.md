# Listen to CAPT

**Before and after** · [Night](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/night/before-after.wav) · [Question](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/question/before-after.wav) · [Evening](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/evening/before-after.wav)

These pairs play the Balanced output from [6931cbc](https://github.com/Mefred/CAPT/commit/6931cbc) first, pause for half a second, then play the new Balanced output. Each folder includes `previous.wav`, an unchanged copy of the earlier output. The same source, target training set, atlas and seed were used for both. The new version fits additional timbre controls. The original atlas-only conversion at `8a82873` is available as `classic.wav`.

Two source speakers, one target speaker and three English sentences. **Play a comparison** to hear the target speaker, the original speaker and the Balanced transformation, in that order. Each excerpt has one constant gain adjustment to match RMS levels, with half a second of silence between excerpts. Start at a low volume. The individual files retain their original levels.

| Sentence | Play a comparison | Individual recordings | Raw CAPT outputs |
| --- | --- | --- | --- |
| The night was calm and snowy. | [Listen](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/night/listen.wav) | [Target](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/night/target.wav) · [Original](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/night/original.wav) | [Balanced](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/night/transformation.wav) · [Fidelity](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/night/transformation-fidelity.wav) · [Strong](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/night/transformation-strong.wav) |
| Will we ever forget it. | [Listen](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/question/listen.wav) | [Target](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/question/target.wav) · [Original](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/question/original.wav) | [Balanced](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/question/transformation.wav) · [Fidelity](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/question/transformation-fidelity.wav) · [Strong](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/question/transformation-strong.wav) |
| For the twentieth time that evening the two men shook hands. | [Listen](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/evening/listen.wav) | [Target](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/evening/target.wav) · [Original](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/evening/original.wav) | [Balanced](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/evening/transformation.wav) · [Fidelity](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/evening/transformation-fidelity.wav) · [Strong](https://raw.githubusercontent.com/Mefred/CAPT/main/examples/listening/evening/transformation-strong.wav) |

## Offline player

From the repository root, run `make player` or `python3 tools/player.py` with Python 3.10 or later. Open `build/CAPT-listener.html` in a browser. The file contains the audio and credits and works without a network connection.

Press Space to play or pause. Use **A** and **B** to switch between the previous Balanced version and the current mode. Choose Balanced, Fidelity or Strong from the menu. Press **1** for the original voice or **2** for the target. Switching to or from the target restarts playback because it has its own timing. Use the waveform to seek and **Loop** to repeat the sentence.

**Blind test** randomly assigns the two versions to A and B. Both show the original waveform to hide visual clues. Press **Reveal versions** to see which one you preferred. All six recordings for each sentence are matched by RMS level. The player saves no responses.

To check playback locally, install the optional Python package `playwright` and run `python3 tests/player.py`. The check uses Chrome or Chromium from your path. If neither is present, install Chromium with `python3 -m playwright install chromium`.

## What each file contains

- `target.wav` is a real recording of the target speaker reading the sentence. It is held out of enrollment and never enters conversion.
- `original.wav` is the source speaker's recording in CAPT's input format. The speaker, pace and duration can differ from the target.
- `transformation.wav` is the direct Balanced output. The other two transformations use the same target and seed with Fidelity and Strong precision. All preserve the original sample count. No postprocessing was applied to these three outputs.
- `listen.wav` is the level-matched comparison. The other files can be played separately in each folder.

All files are 48 kHz mono PCM16 WAV. The [four enrollment clips](training/) are different sentences by the target speaker. The [manifest](enrollment.json) contains 34 manually selected acoustic regions with approximate gesture labels. The compiler accepted eight pulses and two bursts. The target profile and source packet streams are regenerated locally.

## Measurements

CAPT used a 32,768-node atlas, seed 73, speech pitch mapping and the default three-hop lookahead. Median estimated pitch across voiced frames is shown in Hz.

| Sentence | Original duration | Target | Original | Balanced | Fidelity | Strong |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Night | 1.625 s | 157.7 | 136.2 | 170.8 | 172.1 | 170.4 |
| Question | 1.295 s | 180.0 | 128.4 | 167.5 | 165.7 | 167.6 |
| Evening | 3.500 s | 169.7 | 127.1 | 158.3 | 156.4 | 157.1 |

The Balanced median for Evening moved from 150.6 to 158.3 Hz. CAPT's observer measured this table. Median pitch gives only one aspect of a voice.

| Sentence | Previous STOI | Current Balanced STOI | Previous voicing agreement | Current voicing agreement |
| --- | ---: | ---: | ---: | ---: |
| Night | 0.719 | 0.727 | 95.7% | 95.1% |
| Question | 0.721 | 0.699 | 94.4% | 94.6% |
| Evening | 0.765 | 0.747 | 89.6% | 90.2% |

These comparisons use the source recording as the time reference. Praat independently measured whether the source and output were voiced at the same times. STOI measures how closely the short-time speech envelopes track each other. The [full results](../../docs/results.md) include target spectral balance, additional sentences and source identification. Naturalness and anonymity remain unproven.

## Reproduce the test

From the repository root, with the dependencies in the [main guide](../../README.md) installed, run

```sh
make -j2
make atlas
OPENBLAS_NUM_THREADS=1 python3 tools/listening.py
```

This rebuilds the target profile, converts each original in all three modes and compares the results byte for byte with independent packet replay and the checked-in files. It regenerates `classic.wav` with `--classic`, verifies the SHA-256 digest of the previous release and checks both listening sequences. The `--write` switch preserves the historical WAVs. It writes intermediates to a temporary directory. The reference build used GCC 14.2, Python 3.12, NumPy 2.3.5 and SciPy 1.17.0 on x86-64 Linux. Floating-point differences between builds can affect the output. Use `--audio-only` to check the packaged audio without rebuilding the atlas. Use `--write` to intentionally replace the generated files.

For the [speech metrics](../../docs/results.md#speech-comparisons), install `pystoi==0.4.1` and run `python3 tools/speech_trial.py`. The optional `--smoke` check repeats conversion with the 512-node starter atlas. The 0.60 threshold on each example is a regression alarm for this implementation.

## Recording credits and permissions

**Sources** — CMU ARCTIC, John Kominek and Alan W. Black, Carnegie Mellon University, copyright 2003. The [CMU notice and disclaimer](CMU-LICENSE.txt) apply. These are modified copies. The 16 kHz recordings were resampled to 48 kHz with SciPy polyphase resampling and rounded to PCM16. Night and Question use the complete BDL clips. Evening uses the interval from 0.30 to 3.80 seconds of AWB, excluding surrounding room noise. The transformation files are CAPT resyntheses. The comparisons combine the recordings and outputs as described above.

| Folder | Speaker and prompt | Recording source |
| --- | --- | --- |
| Night | BDL a0473 | `bdl-a0473.wav` in the [BDL archive](https://huggingface.co/datasets/MikhailT/cmu-arctic/blob/b88ad416e092c4dfdffc6071f4b8e2d057a160f9/data/bdl-00000-of-00001-0c683a89629915f1.parquet) |
| Question | BDL a0005 | `bdl-a0005.wav` in the same archive |
| Evening | AWB a0003 | [CMU US AWB ARCTIC recording](https://github.com/NearLinHere/voxforge_cmu_us_awb_arctic/blob/3e7ed33cb1cfdc2cabe45b3139e599cdfab7f25f/wav/arctic_a0003.wav) |

**Target and enrollment** — [Rhasspy voice dataset, Kathleen](https://github.com/rhasspy/dataset-voice-kathleen/tree/c51cb971036a127359b43c621f26ca5081eab13e), released under [CC0 1.0](CC0-1.0.txt). The 48 kHz recordings were downmixed by averaging the two channels and rounding to PCM16. The original file names in the dataset's `data/` directory are listed below.

| Use | Original file | Prompt |
| --- | --- | --- |
| Night target | `arctic_a0473_1592704836.wav` | The night was calm and snowy. |
| Question target | `arctic_a0005_1592748459.wav` | Will we ever forget it. |
| Evening target | `arctic_a0003_1592748500.wav` | For the twentieth time that evening the two men shook hands. |
| Training | `arctic_a0329_1592709348.wav` | Ah, indeed. |
| Training | `arctic_a0102_1592746203.wav` | He will follow us soon. |
| Training | `arctic_a0098_1592746254.wav` | Shall I carry you. |
| Training | `arctic_a0333_1592709296.wav` | This is no place for you. |

These credits identify the source material. No endorsement is implied.
