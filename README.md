# Kiolec

Kiolec (`KLC2`) is a tiny, reversible robot dialect built for [Ainekio](https://ainek.io)'s inner thoughts.

Spoken English works well when a robot is talking *to* you, and poorly when you want to hear it thinking to itself. Neural speech models eat gigabytes of memory, stream heavy audio over Wi-Fi, and turn a quiet room into a two-sided monologue where you cannot tell whether the robot is addressing you or muttering to itself.

Kiolec packs text and facial expression into a small binary packet—usually **20 to 100 bytes**—and synthesizes a `16 kHz` voice directly on a microcontroller with zero neural weights and zero heap allocation. Syllables land on a Major Pentatonic scale shaped by two vocal-tract formant filters (`F1` and `F2`), and any receiver can decode the exact original UTF-8 text back out of the packet with zero loss.

On the robot, outward conversation stays in plain English while internal thoughts drop into quiet, face-coupled Kiolec murmurs.

[![Watch physical Ainekio V2 speaking Kiolec on the floor](./docs/v2-kiolec-floor-test-poster.webp)](https://greg-aster.github.io/kiolec/v2-kiolec-floor-test.mp4)

*Physical Ainekio V2 waking up on the floor and speaking `KLC2` through its onboard `ESP32-P4` speaker—two quiet `[thinking]` murmurs around an outward greeting (`268 bytes` total across all three sentences). [Watch the 27-second MP4](https://greg-aster.github.io/kiolec/v2-kiolec-floor-test.mp4).*

## Links

- **Live demo:** [greg-aster.github.io/kiolec](https://greg-aster.github.io/kiolec/) — encode phrases, switch voice and face presets, play `16 kHz` audio in the browser, and decode raw `KLC2` packets.
- **Article & background:** [Kiolec: A Fast, Tiny Robot Language for Ainekio's Inner Thoughts](https://ainek.io/posts/2026-12-28-kiolec/) on `ainek.io`.
- **Wire & DSP specification:** [`spec/KLC2_SPEC.md`](./spec/KLC2_SPEC.md) — `12-byte` header layout, 6-bit subword table, prosody rules, and biquad formant math.

## In this repo

Reference implementations in embedded C11 (`c/`), zero-dependency TypeScript (`src/`), and Python `ctypes` (`python/`), plus canonical golden test vectors (`fixtures/`) and the static browser demo (`demo/`). Run `make test` to build and verify parity across all three.

## License

MIT — see [`LICENSE`](./LICENSE).
