/*
 * Kiolec v2 ("KLC2") — Bijective Melodic-Formant Speech Protocol & Synthesizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Gregory Aster
 */

#ifndef KIOLEC_H
#define KIOLEC_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Wire packet layout (12-byte fixed header + MSB-first 6-bit cell payload):
 *   Offset 0..3 : ASCII magic "KLC2" (0x4B, 0x4C, 0x43, 0x32)
 *   Offset 4    : version_flags (bits 7..4 = version 2; bit 0 = affect_active;
 *                 bit 1 = inner_mode; bits 3..2 = reserved 0)
 *   Offset 5    : root_midi_q2 (0..160 quarter-semitones above MIDI 36 C2;
 *                 default 88 -> MIDI 58.0 Bb3 = 233.08 Hz)
 *   Offset 6    : tempo_scale_q6 (32..128 -> 0.50x..2.00x; default 64 = 1.00x)
 *   Offset 7    : warmth_tilt_q7 (0..128 F2 brightness tilt; default 64)
 *   Offset 8..9 : cell_count (uint16_t little-endian, 0..680)
 *   Offset 10   : expressive_state (bits 7..4 = face preset 0..8;
 *                 bits 3..2 = valence slot 0..3; bits 1..0 = arousal slot 0..3)
 *   Offset 11   : tract_scale_q6 (51..80 -> 0.80x..1.25x; unity 64 = 1.00x)
 *   Offset 12.. : ceil(cell_count * 6 / 8) MSB-first bit-packed 6-bit cells
 *                 (unused trailing bits in the final byte MUST be 0).
 *
 * Cell coordinate convention for each 6-bit cell c in [0..63]:
 *   - row = (c >> 3) & 0x07 is the reversible token row ID (0..7) in the
 *     bijective 8x8 lookup table (NOT the sung pitch).
 *   - v   = c & 0x07 is the vowel/nasal formant affinity column (0..7).
 *   - Sung pentatonic pitch degree (0..7, Major Pentatonic [0,2,4,7,9,12,14,16] st)
 *     comes deterministically from the syllable-prosody coalescer.
 */

#define KIOLEC_VERSION 2U
#define KIOLEC_HEADER_BYTES 12U
#define KIOLEC_MAX_CELLS 680U
#define KIOLEC_MAX_PACKED_BYTES ((KIOLEC_MAX_CELLS * 6U + 7U) / 8U)
#define KIOLEC_MAX_PACKET_BYTES (KIOLEC_HEADER_BYTES + KIOLEC_MAX_PACKED_BYTES)
#define KIOLEC_MAX_BASE64_CHARS (((KIOLEC_MAX_PACKET_BYTES + 2U) / 3U) * 4U)
#define KIOLEC_MAX_SYLLABLES 680U

#define KIOLEC_SAMPLE_RATE_HZ 16000U
#define KIOLEC_BLOCK_MS 20U
#define KIOLEC_BLOCK_SAMPLES 320U

#define KIOLEC_FLAG_AFFECT_ACTIVE (1U << 0)
#define KIOLEC_FLAG_INNER_MODE (1U << 1)
#define KIOLEC_KNOWN_FLAGS (KIOLEC_FLAG_AFFECT_ACTIVE | KIOLEC_FLAG_INNER_MODE)

#define KIOLEC_DEFAULT_ROOT_MIDI_Q2 88U
#define KIOLEC_MAX_ROOT_MIDI_Q2 160U
#define KIOLEC_DEFAULT_TEMPO_Q6 64U
#define KIOLEC_MIN_TEMPO_Q6 32U
#define KIOLEC_MAX_TEMPO_Q6 128U
#define KIOLEC_DEFAULT_WARMTH_Q7 64U
#define KIOLEC_MAX_WARMTH_Q7 128U
#define KIOLEC_DEFAULT_TRACT_Q6 64U
#define KIOLEC_MIN_TRACT_Q6 51U
#define KIOLEC_MAX_TRACT_Q6 80U

#define KIOLEC_CELL_SHIFT_UP 60U
#define KIOLEC_CELL_CAPS_LK 61U
#define KIOLEC_CELL_SYM_ASC 62U
#define KIOLEC_CELL_UTF8_RAW 63U

typedef enum {
    KIOLEC_OK = 0,
    KIOLEC_ERR_ARG,
    KIOLEC_ERR_CAPACITY,
    KIOLEC_ERR_UTF8,
    KIOLEC_ERR_HEADER,
    KIOLEC_ERR_CORRUPT,
} kiolec_result_t;

typedef enum {
    KIOLEC_AUTO = 0,
    KIOLEC_NEUTRAL = 1,
    KIOLEC_HAPPY = 2,
    KIOLEC_ANGRY = 3,
    KIOLEC_CURIOUS = 4,
    KIOLEC_SLEEPY = 5,
    KIOLEC_CONFUSED = 6,
    KIOLEC_AFFECTIONATE = 7,
    KIOLEC_FOCUSED = 8,
} kiolec_preset_t;

typedef enum {
    KIOLEC_SYL_VOWEL = 1,
    KIOLEC_SYL_CONSONANT = 2,
    KIOLEC_SYL_SIGN = 4,
    KIOLEC_SYL_BREAK = 8,
    KIOLEC_SYL_STRESS = 16,
    KIOLEC_SYL_END = 32,
    KIOLEC_SYL_CODA = 64,
    KIOLEC_SYL_PAYLOAD = 128,
} kiolec_syllable_flag_t;

typedef struct {
    uint8_t flags;
    uint8_t root_midi_q2;
    uint8_t tempo_scale_q6;
    uint8_t warmth_tilt_q7;
    uint16_t cell_count;
    uint8_t expressive_state;
    uint8_t tract_scale_q6;
} kiolec_header_t;

typedef struct {
    uint8_t pitch_degree;
    uint8_t formant;
    uint8_t cell;
    uint8_t flags;
    uint16_t ms;
    int8_t bend;
    uint8_t pause;
} kiolec_syllable_t;

typedef struct {
    kiolec_header_t header;
    uint16_t syllable_count;
    uint16_t current_syllable;
    uint32_t syllable_sample_pos;
    uint32_t total_samples_rendered;
    uint32_t lfsr;
    bool initialized_voice;
    bool finished;

    uint8_t live_preset;
    uint8_t packed[KIOLEC_MAX_PACKED_BYTES];
    float tract, edge, pitch_alpha, low, mid, attack;
    float root_hz;
    float warmth_scale;
    float gain_scale;

    float phase1;
    float phase2;
    float vib_phase;
    float current_f0;
    float current_f1;
    float current_bw1;
    float current_f2;
    float current_bw2;
    float current_g2;
    float current_env;

    float b0_1, a1_1, a2_1, z1_1, z2_1;
    float b0_2, a1_2, a2_2, z1_2, z2_2;

    kiolec_syllable_t syllables[KIOLEC_MAX_SYLLABLES];
} kiolec_synth_t;

/* Return default KLC2 header options (Bb3 233.1 Hz, 1.00x tempo, 50% warmth, 1.00x tract). */
kiolec_header_t kiolec_default_header(void);

/* Encode valid UTF-8 text into a self-contained KLC2 binary packet. */
kiolec_result_t kiolec_encode(
    const char *utf8_text,
    size_t text_len,
    const kiolec_header_t *options,
    uint8_t *out_packet,
    size_t packet_capacity,
    size_t *out_packet_len
);

/* Validate a KLC2 packet header, cell stream, escapes, and trailing zero-padding bits. */
kiolec_result_t kiolec_validate(
    const uint8_t *packet,
    size_t packet_len,
    kiolec_header_t *out_header
);

/* Losslessly decode a KLC2 packet back into exact UTF-8 text. */
kiolec_result_t kiolec_decode(
    const uint8_t *packet,
    size_t packet_len,
    char *out_utf8,
    size_t out_capacity,
    size_t *out_text_len,
    kiolec_header_t *out_header
);

/* Deterministically coalesce KLC2 cells into sung syllable frames. */
kiolec_result_t kiolec_coalesce(
    const uint8_t *packet,
    size_t packet_len,
    kiolec_syllable_t *out_syllables,
    size_t max_syllables,
    size_t *out_syllable_count,
    uint32_t *out_duration_ms
);

/* Compute exact deterministic playback duration in milliseconds (always a multiple of 20 ms). */
kiolec_result_t kiolec_duration_ms(
    const uint8_t *packet,
    size_t packet_len,
    uint32_t *out_duration_ms
);

/* Strictly decode standard RFC 4648 base64 into raw bytes (no whitespace). */
kiolec_result_t kiolec_base64_decode(
    const char *b64,
    size_t b64_len,
    uint8_t *out_bytes,
    size_t out_capacity,
    size_t *out_len
);

/* Encode raw bytes into standard RFC 4648 base64 (NUL-terminated). */
kiolec_result_t kiolec_base64_encode(
    const uint8_t *bytes,
    size_t len,
    char *out_b64,
    size_t out_capacity,
    size_t *out_b64_len
);

/* Size in bytes of kiolec_synth_t for FFI / stack / static allocation. */
size_t kiolec_synth_sizeof(void);

/* Initialize malloc-free streaming 16 kHz formant synthesizer from a KLC2 packet. */
kiolec_result_t kiolec_synth_init(
    kiolec_synth_t *synth,
    const uint8_t *packet,
    size_t packet_len
);

/*
 * Apply a live receiver face expression ("neutral", "happy", "angry", "curious",
 * "sleepy", "confused", "affectionate", "focused"/"thinking", or "talk_*" aliases).
 * Automatic packets (preset == KIOLEC_AUTO) follow the receiver's face; packets
 * encoded with an explicit non-zero preset stay pinned to their encoded preset.
 */
void kiolec_synth_face(kiolec_synth_t *synth, const char *expression);

/*
 * Render up to `max_samples` of 16 kHz mono s16le PCM into `out_pcm`.
 * Returns the number of samples written (0 when synthesis is complete).
 * Chunk-size invariant across arbitrary read sizes due to the 16-sample (1 ms) control grid.
 */
size_t kiolec_synth_render(
    kiolec_synth_t *synth,
    int16_t *out_pcm,
    size_t max_samples
);

/* Inspection & diagnostic helpers (zero heap allocation). */
uint8_t kiolec_unpack_cell(const uint8_t *packet, size_t packet_len, size_t cell_index);
const char *kiolec_cell_token(uint8_t cell);
uint8_t kiolec_sym_ascii_byte(uint8_t sym_index);
const char *kiolec_preset_name(uint8_t preset);
bool kiolec_preset_parse(const char *name, kiolec_preset_t *out_preset);
const char *kiolec_result_str(kiolec_result_t res);
float kiolec_root_hz(uint8_t root_midi_q2);

#ifdef __cplusplus
}
#endif

#endif /* KIOLEC_H */
