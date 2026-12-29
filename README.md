# Kiolec (`KLC2`)

**12-byte wire header + bijective 6-bit subword melodic-formant speech protocol and procedural synthesizer.**

[![Open Live Kiolec Studio](https://img.shields.io/badge/%E2%96%B6_Open_Live_Kiolec_Studio-Encoder_%E2%80%A2_16_kHz_Synth_%E2%80%A2_Packet_Decoder-10b981?style=for-the-badge)](https://greg-aster.github.io/kiolec/)
[![KLC2 Specification](https://img.shields.io/badge/Spec-KLC2_v2.0-38bdf8?style=for-the-badge)](./spec/KLC2_SPEC.md)
[![MIT License](https://img.shields.io/badge/License-MIT-f59e0b?style=for-the-badge)](./LICENSE)

[![Open Live Kiolec Encoder & Decoder Studio](./docs/kiolec-studio-preview.svg)](https://greg-aster.github.io/kiolec/)

Kiolec (`KLC2`) encodes arbitrary UTF-8 text and vocal expression metadata into compact binary packets (typically **20–55 bytes** per sentence—**600× to 1,600× smaller** than 16 kHz 16-bit mono PCM) that can be:
1. **Decoded losslessly** back into the exact original UTF-8 text on any receiver.
2. **Synthesized deterministically** into 16 kHz melodic-formant robotic speech in `< 0.2 ms` per utterance with **zero neural weights, zero external daemons, and zero heap allocation**.

---

## Architecture & Engineering Lineage

- **Bijective 6-Bit Subword & Escape Packing:** Maps 60 high-frequency lowercase letters, English digraphs/trigraphs (`the`, `ing`, `an`, `er`, `in`, `on`, `ou`, `th`, `ea`, `or`, `to`, `he`, `en`, `re`, `st`, `nd`), digits, and punctuation directly to 6-bit cells (`0..59`), paired with 4 canonical escapes (`SHIFT_UP=60`, `CAPS_LK=61`, `SYM_ASC=62`, `UTF8_RAW=63`) and strict trailing-bit zero validation. Every valid UTF-8 string round-trips byte-for-byte.
- **12-Byte `KLC2` Wire Header:** Carries protocol version, `affect_active` & `inner_mode` flags, quarter-semitone root MIDI pitch (`root_midi_q2`), Q6 speaking-rate multiplier (`tempo_scale_q6`), Q7 F2 brightness tilt (`warmth_tilt_q7`), 16-bit cell count (`0..680`), 4-bit face-expression preset + quantized valence/arousal slots (`expressive_state`), and Q6 vocal-tract size personality (`tract_scale_q6`).
- **Pentatonic Prosody & Receiver-Side Face Expression:** Draws from musical conlangs (*Solresol*) and procedural companion vocalization. Syllables land on an 8-degree Major Pentatonic lattice (`[0, 2, 4, 7, 9, 12, 14, 16]` st) shaped by lexical DJB2 hashes and clause punctuation (`?`, `!`, `,`, `.`). When encoded with `face = auto (0)`, the **receiving robot's live face state** (`neutral`, `happy`, `angry`, `curious`, `sleepy`, `confused`, `affectionate`, `focused`/`thinking`) dynamically reshapes prosody, pauses, pitch bend, and formant tilt on the exact same wire bytes.
- **Source-Filter 2-Biquad Formant DSP:** Classical Fant/Klatt parallel formant architecture using a band-limited PolyBLEP sawtooth + fundamental sine / detuned triangle glottal source, xorshift32 LFSR consonant frication/bursts, consonant-vowel locus coarticulation, and two Direct-Form II Transposed resonant biquads (`F1`, `F2`) on a 16-sample (1 ms) control grid—guaranteeing bit-identical streaming output across arbitrary buffer chunk sizes (`1`, `73`, or `320` samples).

Full binary wire & DSP specification: [`spec/KLC2_SPEC.md`](./spec/KLC2_SPEC.md).

---

## Repository Layout

```text
kiolec/
├── c/                        # Reference embedded C11 library + fast native CLI
│   ├── include/kiolec.h      # Public C11 header (zero malloc, < 7 KiB static state)
│   ├── src/kiolec.c          # Single-precision float32 codec + 16 kHz DSP (-Wdouble-promotion clean)
│   ├── tools/kiolec_cli.c    # Native `kiolec` CLI (encode / decode / render .wav)
│   ├── tests/test_kiolec.c   # Golden vectors, 500-case PRNG fuzz, corruption & chunk tests
│   ├── CMakeLists.txt        # Builds libkiolec.a, libkiolec.so/.dylib, kiolec CLI, test_kiolec
│   └── Makefile              # Zero-CMake POSIX Makefile alternative
├── src/                      # 100% pure TypeScript / ESM SDK & Node CLIs (zero runtime deps)
│   ├── presets.ts            # Voice presets (Oliver / C4, Alto / Bb3, ...) & face profiles
│   ├── codec.ts              # Pure-TS KLC2 encoder, validator, decoder, base64 & hex codecs
│   ├── coalescer.ts          # Float32 prosody coalescer & inspectKiolecPacket()
│   ├── synth.ts              # Float32 16 kHz formant synth (<= 1 LSB parity with C11) & WAV encoder
│   ├── cli.ts                # Node CLI (`kiolec`, `kiolec-encode`, `kiolec-decode`, `kiolec-render`)
│   └── test/kiolec.spec.ts   # Golden vectors + sample-by-sample C11 <= 1 LSB parity test suite
├── python/                   # Zero-dependency single-file Python ctypes wrapper
│   ├── kiolec.py             # encode(), decode(), inspect(), synthesize_pcm(), synthesize_wav()
│   └── test_kiolec.py        # Python unittest suite against canonical golden vectors
├── demo/                     # Static dark-mode browser Encoder + Web Audio Synth + Decoder workbench
│   ├── index.html            # Zero-backend static app (offline file:// & GitHub/Cloudflare Pages ready)
│   ├── styles.css
│   ├── app-src.js
│   └── bundle.js             # Generated from pure-TS engine via `pnpm run build`
├── fixtures/
│   └── kiolec-v2-vectors.json # Canonical 8 KLC2 golden test vectors
├── spec/
│   └── KLC2_SPEC.md          # Complete wire format & DSP specification
├── Makefile                  # Unified root build & test runner (C11 + TypeScript + Python + Demo)
└── LICENSE                   # MIT License — Copyright (c) 2026 Gregory Aster
```

---

## Quick Start

### 1. Build & Run All Tests (C11 + Pure TypeScript + Python)

```bash
make test
```

### 2. Native C11 Library & CLI (`c/`)

Build with CMake or Make:

```bash
cmake -S c -B c/build -DCMAKE_BUILD_TYPE=Release
cmake --build c/build -j4
./c/build/test_kiolec
```

Encode text into a `KLC2` packet with full wire ratio & 6-bit cell breakdown:

```bash
./c/build/kiolec encode "Hey there!" --face curious --voice oliver --hex
```

Render a 16 kHz 16-bit mono `.wav` directly from text—or from a raw `KLC2` hex payload:

```bash
./c/build/kiolec render "Hey there!" --face happy --voice oliver -o happy.wav
./c/build/kiolec render --hex 4b4c433220642e4608000040f1e057d05778 --face sleepy -o sleepy.wav
```

Losslessly decode & inspect any `KLC2` hex string, RFC 4648 base64 payload, or `.klc` file:

```bash
./c/build/kiolec decode 4b4c433220642e4608004040f1e057d05778
./c/build/kiolec decode S0xDMiBkLkYIAEBA8eBX0Fd4 --json
```

### 3. Pure TypeScript / JavaScript ESM SDK (`src/`)

Zero native compiler or `node-gyp` addon required; runs identically in Node, browsers, Web Workers, Deno, Bun, and Cloudflare Workers within `<= 1 LSB` of the C11 synthesizer.

```bash
pnpm install
pnpm test
```

```ts
import {
  encodeKiolec,
  decodeKiolec,
  inspectKiolecPacket,
  resolveKiolecHeaderOptions,
  synthesizeKiolecPcm,
  synthesizeKiolecSamples,
  encodeWav16kMono,
} from 'kiolec';

// Encode with Oliver voice preset + Curious expression + 1.05x compact vocal tract
const headerOpts = resolveKiolecHeaderOptions(
  { voice: 'oliver', facePreset: 'curious', tractScale: 1.05 },
  { innerMode: false },
);
const packet = encodeKiolec('Hey there! Ready for telemetry.', headerOpts);

// Lossless UTF-8 decode + full 12-byte header & cell inspection
const { text, header } = decodeKiolec(packet);
const inspection = inspectKiolecPacket(packet);
console.log(`${inspection.packetBytes} B KLC2 vs ${inspection.pcmBytes} B PCM (${inspection.compressionRatio}x smaller)`);

// Synthesize 16 kHz mono PCM / RIFF WAV
const pcmBytes = synthesizeKiolecPcm(packet);
const wavBytes = encodeWav16kMono(synthesizeKiolecSamples(packet));
```

### 4. Python `ctypes` Binding (`python/`)

Single-file zero-dependency wrapper around `libkiolec`:

```python
import sys
sys.path.insert(0, "python")
import kiolec

packet = kiolec.encode("Hey there!", voice="oliver", face="curious")
text, header = kiolec.decode(packet)
meta = kiolec.inspect(packet)
wav_bytes = kiolec.synthesize_wav(packet)
```

### 5. Interactive Browser Workbench (`demo/`)

`demo/` is a static zero-backend web application built directly from the pure-TypeScript `KLC2` module:
- **Encoder & Live Voice Studio:** Type any UTF-8 phrase, switch voice presets (`Oliver / C4`, `Alto / Bb3`, `Chibi Soprano / E4`, `Warm Baritone / D3`), click between **Face Expressions** (`Neutral`, `Happy`, `Angry`, `Curious`, `Sleepy`, `Confused`, `Affectionate`, `Thinking`, `Inner Murmur`), tune vocal tract personality (`0.80×–1.25×`), play live over Web Audio with a real-time waveform & F1/F2 formant oscilloscope, and export `.wav` or `.klc`.
- **Live Packet Decoder & Receiver Tester:** Paste any `KLC2` hex string or base64 payload—or drag-and-drop a `.klc` file—to inspect the lossless UTF-8 text, 12-byte header breakdown, and 6-bit cell table, and audition how the exact same packet changes delivery when the receiving robot's face changes.

Serve locally or deploy `demo/` directly to GitHub Pages or Cloudflare Pages (also works offline via `file://`):

```bash
python3 -m http.server 8080 -d demo
```

---

## License

MIT License — Copyright (c) 2026 Gregory Aster. See [`LICENSE`](./LICENSE).
