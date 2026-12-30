# Kiolec

Kiolec (`KLC2`) is a compact, universal verbal language for robots that carries both exact speech and emotion.

Traditional robot speech renders heavy neural audio on a host computer and streams tens of kilobytes of sound per sentence, with no way for another machine to read the words back without speech recognition. Simple robot beeps and chirps stay small, but carry no real language at all.

Kiolec encodes arbitrary UTF-8 text and emotional delivery into tiny packets—usually **20 to 100 bytes**—that any receiver can both **speak aloud** and **decode losslessly** back into the exact original words. Phrases follow a Major Pentatonic scale with punctuation-driven pitch cadences, while emotional state shapes tempo, pitch contour, pauses, and brightness on the fly.

Like any spoken or sung language, Kiolec is not tied to one voice. The same packet can be voiced across different timbres, body sizes, and speech patterns—from the reference `16 kHz` formant synthesizer included here to other synthesizers or instruments—so it can run on any verbal robot platform.

[![Watch physical Ainekio V2 speaking Kiolec on the floor](./docs/v2-kiolec-floor-test-poster.webp)](https://ainek.io/gallery/v2-kiolec-floor-test.mp4)

*Hardware demo on [Ainekio V2](https://ainek.io): waking up on the floor and speaking `KLC2` through an onboard `ESP32-P4` speaker, shifting between quiet `[thinking]` murmurs and an outward greeting (`268 bytes` total across all three sentences). [Watch the 27-second MP4](https://ainek.io/gallery/v2-kiolec-floor-test.mp4).*

## Links

- **Live demo:** [greg-aster.github.io/kiolec](https://greg-aster.github.io/kiolec/) — encode phrases, test different voice registers, vocal-tract sizes, tempos, and emotional presets in the browser, and decode raw `KLC2` packets.
- **Design write-up:** [Kiolec article on `ainek.io`](https://ainek.io/posts/2026-12-28-kiolec/) — acoustic lineage, trade-offs, and how Ainekio deploys Kiolec on hardware.
- **Wire & DSP specification:** [`spec/KLC2_SPEC.md`](./spec/KLC2_SPEC.md) — `12-byte` header layout, 6-bit subword table, prosody rules, and reference formant math.

## In this repo

Reference codec and synthesizer implementations in embedded C11 (`c/`), zero-dependency TypeScript (`src/`), and Python `ctypes` (`python/`), plus canonical golden test vectors (`fixtures/`) and the static browser demo (`demo/`). Run `make test` to build and verify parity across all three.

## License

MIT — see [`LICENSE`](./LICENSE).
