# KLC2 Wire Format & Procedural Formant Synthesis Specification

**Protocol:** Kiolec Version 2 (`KLC2`)  
**Status:** Canonical Reference v2.0  
**License:** MIT (`Copyright (c) 2026 Gregory Aster`)

---

## 1. Scope & Design Constraints

`KLC2` is a self-contained binary wire format and deterministic procedural speech synthesizer designed for resource-constrained robotic links (UART, SPI, CAN-FD, BLE, ESP-NOW) and browser/host telemetry parity.

A single `KLC2` packet (12 to 522 bytes) serves simultaneously as:
1. **A lossless UTF-8 text transport:** Every valid UTF-8 byte sequence up to 680 6-bit symbol cells decodes back into the exact original UTF-8 bytes with zero collisions.
2. **A deterministic melodic-formant synthesis score:** Any compliant receiver renders 16 kHz, 16-bit signed little-endian mono PCM directly from the packet without neural weights, external daemons, or heap allocation (`sizeof(kiolec_synth_t) < 7 KiB`, single-precision IEEE-754 `float32`).

### Engineering Lineage
- **Subword & Escape Coding:** 6-bit (`0..63`) bijective lookup table combining single ASCII characters, 16 high-frequency English digraphs/trigraphs (`the`, `ing`, `an`, `er`, `in`, `on`, `ou`, `th`, `ea`, `or`, `to`, `he`, `en`, `re`, `st`, `nd`), case-state escapes, and raw UTF-8 bit slicing.
- **Musical Prosody:** 8-degree Major Pentatonic pitch lattice (`[0, 2, 4, 7, 9, 12, 14, 16]` semitones) drawing from musical auxiliary languages (*Solresol*) and procedural game/companion vocalization systems, where lexical hashes and punctuation drive repeatable melodic contours rather than attempting uncanny human cloning.
- **Acoustic Synthesis:** Classical Fant/Klatt parallel source-filter model combining a band-limited PolyBLEP sawtooth + chest-sine/triangle glottal excitation and xorshift32 LFSR consonant noise with two parallel Direct-Form II Transposed resonant formant biquads (`F1`, `F2`) and locus-based consonant-vowel coarticulation.

---

## 2. Wire Packet Layout

Every `KLC2` packet consists of a fixed **12-byte header** followed by `ceil(cell_count * 6 / 8)` bytes of MSB-first bit-packed 6-bit cells.

```text
 0                   1                   2                   3
 0 1 2 3 4 5 6 7 8 9 0 1 2 3 4 5 6 7 8 9 0 1 2 3 4 5 6 7 8 9 0 1
+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
|      'K'      |      'L'      |      'C'      |      '2'      |  Bytes 0..3
+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
|  ver  | flags | root_midi_q2  |tempo_scale_q6 |warmth_tilt_q7 |  Bytes 4..7
+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
|        cell_count (LE16)      |  face |val|aro|tract_scale_q6 |  Bytes 8..11
+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
|          MSB-first packed 6-bit cells (0..510 bytes)         ... Bytes 12..N
+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
```

### 2.1 Header Fields (Bytes 0..11)

| Offset | Field | Type | Valid Range | Default | Semantics |
| :--- | :--- | :--- | :--- | :--- | :--- |
| `0..3` | `magic` | `char[4]` | `"KLC2"` (`4B 4C 43 32`) | `"KLC2"` | Protocol identifier; non-matching bytes fail with `ERR_HEADER`. |
| `4` | `version_flags` | `uint8` | `ver == 2`, `flags in 0..3` | `0x20` | Bits `7..4`: version (`2`). Bit `0`: `AFFECT_ACTIVE`. Bit `1`: `INNER_MODE`. Bits `3..2`: reserved (`0`). |
| `5` | `root_midi_q2` | `uint8` | `0..160` | `88` | Quarter-semitones above MIDI 36 (`C2`, 65.41 Hz). `84` = A3 (220.00 Hz); `88` = Bb3 (233.08 Hz); `96` = C4 (261.63 Hz). $f_{\text{root}} = 220 \cdot 2^{(q_2 - 84)/48}\text{ Hz}$. |
| `6` | `tempo_scale_q6` | `uint8` | `32..128` | `64` | Speaking rate in Q6 fixed-point (`32` = 0.50×, `64` = 1.00×, `128` = 2.00×). |
| `7` | `warmth_tilt_q7` | `uint8` | `0..128` | `64` | Second-formant (`F2`) gain tilt in Q7 (`0` = mellow/dark, `64` = nominal, `128` = bright). |
| `8..9` | `cell_count` | `uint16 LE` | `0..680` | `0` | Total number of 6-bit cells in payload. Packet length MUST equal `12 + ceil(cell_count * 6 / 8)`. |
| `10` | `expressive_state` | `uint8` | `0x00..0x8F` | `0x00` | Bits `7..4`: face preset (`0..8`). Bits `3..2`: quantized valence slot (`0..3`). Bits `1..0`: quantized arousal slot (`0..3`). |
| `11` | `tract_scale_q6` | `uint8` | `51..80` | `64` | Vocal tract formant multiplier in Q6 (`51` ≈ 0.80× deeper tract, `64` = 1.00× unity, `80` = 1.25× compact tract). |

### 2.2 MSB-First 6-Bit Cell Packing & Canonical Padding

Given `N = cell_count` cells $c_0, c_1, \dots, c_{N-1} \in [0, 63]$:
- Cell $c_i$ occupies bit offset $6i \dots 6i+5$, packed most-significant-bit first within each payload byte starting at offset `12`.
- Every 4 cells pack into 3 bytes:
  - `byte[0] = (c0 << 2) | (c1 >> 4)`
  - `byte[1] = ((c1 & 0x0F) << 4) | (c2 >> 2)`
  - `byte[2] = ((c2 & 0x03) << 6) | c3`
- When `N mod 4 != 0`, the remaining `tail_bits = 8 * ceil(6N / 8) - 6N` (`2`, `4`, or `6` low bits of the final byte) **MUST** be zero. Decoders MUST reject non-zero trailing padding bits with `ERR_CORRUPT`.

---

## 3. Bijective 6-Bit Token & Escape Table

Each 6-bit cell `c` has grid coordinates `row = (c >> 3) & 7` and `col = c & 7`:

| Row \ Col | `0` | `1` | `2` | `3` | `4` | `5` | `6` | `7` |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| **Row 0 (`00..07`)** | `a` (0) | `e` (1) | `i` (2) | `o` (3) | `u` (4) | `the` (5) | `m` (6) | `n` (7) |
| **Row 1 (`08..15`)** | `an` (8) | `er` (9) | `in` (10) | `on` (11) | `ou` (12) | `th` (13) | `l` (14) | `r` (15) |
| **Row 2 (`16..23`)** | `b` (16) | `ea` (17) | `ing` (18) | `or` (19) | `to` (20) | `he` (21) | `w` (22) | `y` (23) |
| **Row 3 (`24..31`)** | `c` (24) | `en` (25) | `d` (26) | `f` (27) | `g` (28) | `re` (29) | `h` (30) | `j` (31) |
| **Row 4 (`32..39`)** | `k` (32) | `p` (33) | `q` (34) | `s` (35) | `t` (36) | `st` (37) | `v` (38) | `nd` (39) |
| **Row 5 (`40..47`)** | `x` (40) | `z` (41) | `0` (42) | `1` (43) | `2` (44) | `3` (45) | `4` (46) | `5` (47) |
| **Row 6 (`48..55`)** | `6` (48) | `7` (49) | `8` (50) | `9` (51) | `' '` (52) | `.` (53) | `,` (54) | `?` (55) |
| **Row 7 (`56..63`)** | `!` (56) | `'` (57) | `-` (58) | `\n` (59) | `SHIFT_UP` (60) | `CAPS_LK` (61) | `SYM_ASC` (62) | `UTF8_RAW` (63) |

### 3.1 Greedy Encoder Rules & Bijection Invariants

1. **Lowercase N-gram Matching (`a..z`):** At any lowercase ASCII byte, greedily match 3-byte trigraphs (`the`, `ing`) across contiguous lowercase ASCII letters, then 2-byte digraphs (`an`, `er`, `in`, `on`, `ou`, `th`, `ea`, `or`, `to`, `he`, `en`, `re`, `st`, `nd`), falling back to the single-letter cell.
2. **Uppercase Runs (`A..Z`):**
   - Run of length `1` (e.g. `Hello`): emit `SHIFT_UP (60)` followed by the single lowercase letter cell.
   - Run of length `>= 2` (e.g. `HTMLParser`, `USA.`): emit `CAPS_LK (61)`, followed by single-letter cells for each uppercase letter. If the byte immediately following the run is lowercase ASCII (`a..z`, as in `HTMLParser`), emit a closing `CAPS_LK (61)` to toggle caps off. Any non-letter cell (`42..59`, `62`, `63`) automatically clears `caps_lock` on decode.
   - Multi-letter n-grams and `SHIFT_UP` inside active `caps_lock`, or a trailing `SHIFT_UP` at end-of-packet, are illegal (`ERR_CORRUPT`).
3. **Extended ASCII Punctuation (`SYM_ASC = 62`):** Followed by one 6-bit index `0..27` into the sorted 28-byte table:
   `[\t, \r, ", #, $, %, &, (, ), *, +, /, :, ;, <, =, >, @, [, \, ], ^, _, `, {, |, }, ~]`. Indices `>= 28` fail with `ERR_CORRUPT`.
4. **Arbitrary UTF-8 & Control Bytes (`UTF8_RAW = 63`):** Validates the 1..4-byte UTF-8 sequence (rejecting overlong encodings, UTF-16 surrogates `U+D800..U+DFFF`, and codepoints `> U+10FFFF` with `ERR_UTF8`) and packs its bytes MSB-first into 6-bit payload cells with zeroed low padding bits:
   - 1-byte (`0x00..0x7F` control bytes not in `0..59` or `SYM_ASC`): 2 payload cells (8 data bits + 4 zero pad bits).
   - 2-byte (`U+0080..U+07FF`): 3 payload cells (16 data bits + 2 zero pad bits).
   - 3-byte (`U+0800..U+FFFF`): 4 payload cells (24 data bits, 0 pad bits).
   - 4-byte (`U+10000..U+10FFFF`): 6 payload cells (32 data bits + 4 zero pad bits).

---

## 4. Deterministic Prosody Coalescer

Coalescing transforms `cell_count` 6-bit cells into `cell_count` `kiolec_syllable_t` frames (`pitch_degree`, `formant`, `cell`, `flags`, `ms`, `bend`, `pause`) in two deterministic passes:

1. **Lexical & Punctuation Pass (`plan`):**
   - Classifies cells into `VOWEL` nuclei (vowels, vowel-bearing n-grams, digits, and non-prevocalic `y`), `CONSONANT` articulators, `SIGN` transitions (spaces, escapes), `PAYLOAD` escape arguments, and `BREAK` clause boundaries (`.`, `,`, `?`, `!`, `\n`).
   - Assigns pentatonic degrees (`0..7`) using a 16-bit DJB2 word hash (`hash = (hash * 33 + c) & 0xFFFF`), syllable beat index, and accent boosts (`SHIFT_UP`, `CAPS_LK`, or digits add `+1` scale degree and `+16 ms` base duration).
   - Clause-final punctuation shapes the preceding vowel nucleus: `?` → degree `5` (`+12 st` octave), `!` → degree `4` (`+9 st`), `,` → degree `2` (`+4 st`), `.` / `\n` → degree `0` (root).
   - Scales base durations by `tempo_scale_q6`: `ms = (base_ms * 64 + tempo_q6 / 2) / tempo_q6`.
   - Propagates vowel pitch backward onto onset consonants and forward onto word-final `CODA` consonants so clusters share smooth pitch targets.

2. **Expressive Phrase Pass (`phrase`):**
   - Resolves face preset `0..8`:
     - `0 = auto` (defaults to `neutral` unless overridden live by the receiver's display state via `kiolec_synth_face`),
     - `1 = neutral`, `2 = happy`, `3 = angry`, `4 = curious`, `5 = sleepy`, `6 = confused`, `7 = affectionate`, `8 = focused` (`thinking`).
   - Applies per-clause valence, energy, warmth, restlessness (`ask`), cognitive load (`load`), and `INNER_MODE` murmur offsets to vowel pacing, mid-clause hesitation pauses, terminal pitch inflections, and per-frame `bend`.
   - Pads the final frame's `pause` by `(20 - total_ms % 20) % 20` so every non-empty utterance has an exact multiple of **20 ms** (320 samples @ 16 kHz).

---

## 5. 16 kHz Source-Filter Formant DSP Engine

### 5.1 16-Sample (1 ms) Control Grid & Chunk Invariance
Filter coefficients (`F1`, `BW1`, `F2`, `BW2`) update strictly when `(syllable_sample_pos & 15) == 0`, and chunk boundaries never cross a 16-sample sub-block. Consequently, calling `kiolec_synth_render()` with `max_samples = 320` (20 ms I2S DMA frame), `73` (prime), or `1` produces **bit-identical** `int16_t` samples.

### 5.2 Signal Path (Single-Precision `float32`)
1. **Pitch & Vibrato:** Exponential portamento (`pitch_alpha`) toward `root_hz * k_pentatonic_ratios[pitch_degree] * bend`, modulated after 90 ms (1,440 samples) of sustained voicing by a ramp-in 5.4 Hz sine vibrato (`±0.7%`).
2. **Voiced Glottal Source:**
   - Oscillator 1: Band-limited PolyBLEP sawtooth at $f_{\text{inst}}$.
   - Oscillator 2: Fundamental sine at $f_{\text{inst}}$ plus `0.35×` detuned triangle at $1.0035 \cdot f_{\text{inst}}$.
3. **Consonant Frication & Plosive Bursts:** 32-bit xorshift LFSR (`seed = 0xA1E410C1`) filtered through two one-pole states (`low`, `mid`) to synthesize manner-specific air turbulence (`STOP`, `BUZZ`, `HISS`, `DENTAL`, `BREATH`, `PALATAL`) and coarticulated `F1`/`F2` locus glides (`loci[42]`).
4. **Parallel Formant Resonators:** Two Direct-Form II Transposed biquads driven by `0.55 * osc_saw + 0.45 * osc_warm + 1.6 * air`, with `fc` scaled by `tract_scale_q6 / 64.0f` and clamped to `[120, 3600] Hz`.
5. **Soft-Clip & Quantization:**
   - `voiced_mix = env * gain_scale * (1.15 * y1 + g2 * y2 + 0.20 * fund_sin) + gain_scale * air`
   - Rational soft clipper: `clipped = (1.45 * voiced_mix) / (1 + 0.45 * |1.45 * voiced_mix|)`
   - Quantized via `lroundf(clipped * 28000.0f)` with a 112-sample (7 ms) terminal linear fade-out to eliminate end-of-utterance clicks.

### 5.3 Cross-Language Parity Requirement
Compliant implementations (such as the pure-TypeScript `Math.fround` synthesizer in `src/synth.ts`) MUST match the reference C11 implementation (`c/src/kiolec.c`):
- **Bit-exact (`0` byte difference)** on all encoded `KLC2` packets, base64 encodings, decoded UTF-8 strings, and coalesced `kiolec_syllable_t` structs.
- **Within `<= 1 LSB`** (`|pcm_ts[n] - pcm_c11[n]| <= 1` on 16-bit signed `[-32768, 32767]` samples) across the entire golden vector suite (`fixtures/kiolec-v2-vectors.json`).
