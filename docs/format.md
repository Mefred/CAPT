# CAPTDSP3 stream contract

This implementation revises the proposed v2.1 offset-binary midpoint decoder. A decoder for the original midpoint proposal will interpret these fields incorrectly. All integers are unsigned and little-endian. Bit 0 is the least significant bit of byte 0. The 48-byte header consists of ASCII `CAPTDSP3` followed by ten 32-bit words in order.

| Word | Meaning |
| --- | --- |
| 0 | Mode, 0 Fidelity, 1 Balanced, 2 Strong |
| 1, 2 | 48000 samples/s, 120 samples/hop |
| 3, 4 | Atlas schema 0x2103 and target control interface 3 |
| 5 | Nonzero 32-bit xorshift seed, independent of source data |
| 6 | Stream epoch, default 1 |
| 7 | Number of nonempty packets |
| 8 | Number of real samples in final packet, 1–120 |
| 9 | Requested decay samples, 0–48000 |

Each record has a 32-bit zero-based consecutive hop index and a 32-byte payload. The payload rate is 102.4 kbit/s. File framing adds 12.8 kbit/s plus the header. A new file starts with zero oscillator, wave and control states. Do not concatenate files or switch precision inside a stream. A schema version does not identify a particular target or atlas build. Record the exact profile, build, options and atlas separately for reproducibility. Retargeting the same performance is allowed. There is no authentication or error correction.

| Bits inclusive | Field |
| --- | --- |
| 0–15 | Concurrent event flags |
| 16–20 | Place or gesture class |
| 21–23 | Phonation regime |
| 24–151 | 16 × 8 articulation, zero-based index j at 24 + 8j |
| 152–167 | Pitch |
| 168–169 | Pitch tag |
| 170–205 | 6 × 6 expression, zero-based index j at 170 + 6j |
| 206–213 | Release sequence modulo 256, zero when unflagged |
| 214–217 | Release offset, zero when unflagged |
| 218–221 | New phrase, gap, recovery, final packet |
| 222–225 | Uncertainty |
| 226–255 | Must be zero |

Event bits 0 through 13 mean constriction, seal, release, frication, aspiration, voice, nasal, lateral, rhotic, ballistic contact, vowel, silence, unknown and unresolved place. Bit 14 selects the reduced tube coordinates described below. Bit 15 is reserved. The selector requires at least one event and is forbidden on silence, unknown and seal packets. Older builds reject bit 14. Use `analyze --classic` to write packets for older readers. Silence and unknown are exclusive. A seal excludes release and oral frication. Unknown plus gap resets continuity. A release triggers once. The next flagged release must advance its counter by one, including 255 to 0. A gap clears this expectation. Only a release has sub-hop timing. Encode sample n with min(15, floor((16n+60)/120)), decode k with floor((120k+8)/16). Clamp to the last valid representative on partial hops. Maximum error over a full hop is six samples. Aspiration and voice changes take hop precision.

Classes 0–16 are neutral, open vowel, mid vowel, close vowel, labial, dental, alveolar, postalveolar, palatal, velar, uvular, pharyngeal, glottal, nasal, lateral, rhotic and multiple constrictions. Class 31 requires a deferred seal. Regimes 0–7 are unvoiced, modal, breathy, pressed, irregular, whispered, high-register and unknown. Regimes 1–4 and 6 require voice and a pitch tag. Only regime 4 uses tag 3. Phrase starts require tag 2.

With bit 14 clear, articulation coordinates are tongue body position and height, tip position and constriction, dorsum constriction, jaw opening, lip aperture and protrusion, nasal and lateral apertures, pharyngeal constriction, secondary location and depth, primary location and depth, and release opening. Expression carries intensity, emphasis, movement, effort, breathiness and irregularity. Both arrays have range [−1, 1]. Tag 0 means zero literal payload. Tag 1 covers ±8 normalized speech units, tag 2 ±48 semitones and tag 3 ±1 coarse irregular rate. Irregular rate is the clipped source semitone value relative to 100 Hz minus 6, divided by 18. It maps to the target reference minus 4 semitones plus four times the control.

## Reduced tube coordinates

The default analyzer sets bit 14 on active open-tract hops. The payload size, quantization, pitch tags and replay framing stay the same.

| Coordinates | Interpretation with bit 14 set |
| --- | --- |
| q0–q8 | Signed activations of the first nine longitudinal cosine modes of log area. The fixed basis and per-mode limits are in `articulation.hpp`. |
| q9 | Periodic drive confidence, −1 on unvoiced hops |
| q10 | Turbulent drive, −1 for none and +1 at maximum |
| q11 | Relative respiratory drive in 24 dB units below +1, with additional attenuation of weak sounds |
| q12–q15 | Atlas secondary depth, primary location, primary depth and release opening |

The renderer uses the primary location for jet injection and releases. The other three atlas values remain available to event analysis. A deferred closure keeps its masked neutral payload. Inactive hops and seals use the previous synthesis path for decay and closure handling. Replay selects the path from the packets, independently of the analysis command line.

## Nested integer quantization

| Field | Fidelity | Balanced | Strong |
| --- | ---: | ---: | ---: |
| Articulation | 8 | 6 | 4 |
| Expression | 6 | 4 | 2 |
| Pitch | 16 | 12 | 8 |
| Uncertainty | 4 | 2 | 0 |

For b signed bits let M = 2^(b−1)−1. Divide by range, clip to [−1,1], multiply by M and round half away from zero. Store k + M in the high b bits of its field. All lower bits are zero. The all-ones retained code is invalid. Decode by subtracting M and dividing by M before restoring the range. For the next smaller range m, use sign(k) floor((|k|m + floor(M/2))/M). Always pass through Balanced en route to Strong. Neutral remains exactly zero. No reverse projection exists. Uncertainty uses rounded 0–15 in Fidelity, high two bits divided by three in Balanced and unavailable (CSV −1) in Strong.

The packet header identifies the control interface. Target files use a separate version. The renderer accepts `CAPTVOICE3`, `CAPTVOICE4` and `CAPTVOICE5` files with this interface. Replaying a historical performance with updated software can change the sound. Preserve the original build and target to reproduce the exact waveform.

For q0 through q5, current Strong tube projection rounds the signed four-bit code to a three-bit signed grid and expands it back to the four-bit field. The seven stored signed values are −7, −5, −2, 0, 2, 5 and 7. Earlier 15-level streams remain readable. Already projected streams are never rewritten by same-mode projection.

Strong tube packets store neutral codes in q6, q7, q8, q12, q14 and q15. The first three are the finest spatial details, and the last three are unused atlas details. Projection removes them on the Balanced-to-Strong step. The reader rejects non-neutral values there. Regenerate experimental Strong tube streams created at `44ba6e0` from Fidelity or Balanced. Classic packets have no such requirement.

Inactive and deferred payloads use canonical neutral coordinates, neutral expression and zero uncertainty bits. Place-only deferral retains independently observable phonation and event timing. The default deferred posture holds the previous target geometry. Source-specific place details cannot enter through unused coordinates. Validation rejects nonfinite controls and malformed codes. See `tests/tests.cpp` for executable examples.

## Target phonation extension

A `CAPTVOICE5` profile inserts one line between the eleven timbre values and the three bank sizes of version 4. An unsigned count of accepted target vowel intervals starts this line. Zero ends the line and keeps version 4 behavior. Otherwise the count is 4–65,535, followed by pitch span (1–7 semitones), relative fundamental amplitude (0–0.8) and 256 samples of the normalized phase-aligned target excitation (each −16 to +16, nonzero variance). The loader builds the same band-limited tables as for the target pulse bank. Confidence rises from 0.4 at four intervals to 1 at ten. The format is whitespace delimited. No additional source data are stored in the profile or packets.
