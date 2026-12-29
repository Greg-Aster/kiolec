/*
 * Kiolec v2 ("KLC2") — Bijective Melodic-Formant Speech Protocol & Synthesizer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Gregory Aster
 */

#include "kiolec.h"

#include <math.h>
#include <string.h>

#define KIOLEC_PI_F 3.14159265358979323846F

static const char *const k_primary_tokens[60] = {
    /* Row 0 (00..07) */ "a",   "e",   "i",   "o",  "u",  "the", "m",  "n",
    /* Row 1 (08..15) */ "an",  "er",  "in",  "on", "ou", "th",  "l",  "r",
    /* Row 2 (16..23) */ "b",   "ea",  "ing", "or", "to", "he",  "w",  "y",
    /* Row 3 (24..31) */ "c",   "en",  "d",   "f",  "g",  "re",  "h",  "j",
    /* Row 4 (32..39) */ "k",   "p",   "q",   "s",  "t",  "st",  "v",  "nd",
    /* Row 5 (40..47) */ "x",   "z",   "0",   "1",  "2",  "3",   "4",  "5",
    /* Row 6 (48..55) */ "6",   "7",   "8",   "9",  " ",  ".",   ",",  "?",
    /* Row 7 (56..59) */ "!",   "'",   "-",   "\n",
};

/*
 * Sorted ASCII table for cell 62 (SYM_ASC): covers \t (0x09), \r (0x0D), and
 * all 26 printable ASCII punctuation bytes (0x21..0x7E) not in cells 00..58.
 */
static const uint8_t k_sym_ascii[28] = {
    0x09U, /*  0: \t */
    0x0DU, /*  1: \r */
    0x22U, /*  2: "  */
    0x23U, /*  3: #  */
    0x24U, /*  4: $  */
    0x25U, /*  5: %  */
    0x26U, /*  6: &  */
    0x28U, /*  7: (  */
    0x29U, /*  8: )  */
    0x2AU, /*  9: *  */
    0x2BU, /* 10: +  */
    0x2FU, /* 11: /  */
    0x3AU, /* 12: :  */
    0x3BU, /* 13: ;  */
    0x3CU, /* 14: <  */
    0x3DU, /* 15: =  */
    0x3EU, /* 16: >  */
    0x40U, /* 17: @  */
    0x5BU, /* 18: [  */
    0x5CU, /* 19: \  */
    0x5DU, /* 20: ]  */
    0x5EU, /* 21: ^  */
    0x5FU, /* 22: _  */
    0x60U, /* 23: `  */
    0x7BU, /* 24: {  */
    0x7CU, /* 25: |  */
    0x7DU, /* 26: }  */
    0x7EU, /* 27: ~  */
};

typedef struct {
    float f1_hz;
    float bw1_hz;
    float f2_hz;
    float bw2_hz;
    float g2_gain;
} formant_preset_t;

static const formant_preset_t k_formants[8] = {
    /* 0: /a/ ("ah") */ {730.0F, 90.0F, 1090.0F, 110.0F, 0.65F},
    /* 1: /e/ ("eh") */ {530.0F, 80.0F, 1840.0F, 120.0F, 0.58F},
    /* 2: /i/ ("ee") */ {290.0F, 70.0F, 2250.0F, 130.0F, 0.50F},
    /* 3: /o/ ("oh") */ {450.0F, 80.0F, 850.0F,  100.0F, 0.55F},
    /* 4: /u/ ("oo") */ {320.0F, 75.0F, 890.0F,  100.0F, 0.42F},
    /* 5: /@/ ("uh") */ {500.0F, 85.0F, 1500.0F, 120.0F, 0.52F},
    /* 6: /m/ (hum)  */ {280.0F, 65.0F, 1150.0F, 140.0F, 0.22F},
    /* 7: /n/ (glide)*/ {320.0F, 70.0F, 1620.0F, 140.0F, 0.28F},
};

/* Major Pentatonic semitone offsets across 1.33 octaves: [0,2,4,7,9,12,14,16] */
static const float k_pentatonic_ratios[8] = {
    1.00000000F, /* +0  st */
    1.12246205F, /* +2  st */
    1.25992105F, /* +4  st */
    1.49830708F, /* +7  st */
    1.68179283F, /* +9  st */
    2.00000000F, /* +12 st */
    2.24492410F, /* +14 st */
    2.51984210F, /* +16 st */
};

kiolec_header_t kiolec_default_header(void)
{
    kiolec_header_t h = {
        .flags = 0U,
        .root_midi_q2 = KIOLEC_DEFAULT_ROOT_MIDI_Q2,
        .tempo_scale_q6 = KIOLEC_DEFAULT_TEMPO_Q6,
        .warmth_tilt_q7 = KIOLEC_DEFAULT_WARMTH_Q7,
        .cell_count = 0U,
        .expressive_state = 0U,
        .tract_scale_q6 = KIOLEC_DEFAULT_TRACT_Q6,
    };
    return h;
}

float kiolec_root_hz(uint8_t root_midi_q2)
{
    return 220.0F * powf(2.0F, ((float)root_midi_q2 - 84.0F) / 48.0F);
}

static bool is_ascii_upper(uint8_t b)
{
    return b >= (uint8_t)'A' && b <= (uint8_t)'Z';
}

static bool is_ascii_lower(uint8_t b)
{
    return b >= (uint8_t)'a' && b <= (uint8_t)'z';
}

static int find_single_lower_cell(uint8_t ch)
{
    for (uint8_t c = 0U; c < 42U; ++c) {
        const char *tok = k_primary_tokens[c];
        if (tok[0] == (char)ch && tok[1] == '\0') {
            return (int)c;
        }
    }
    return -1;
}

static bool is_single_lower_cell(uint8_t cell)
{
    return cell < 42U && k_primary_tokens[cell][1] == '\0';
}

static int find_direct_nonletter_cell(uint8_t b)
{
    for (uint8_t c = 42U; c < 60U; ++c) {
        if ((uint8_t)k_primary_tokens[c][0] == b && k_primary_tokens[c][1] == '\0') {
            return (int)c;
        }
    }
    return -1;
}

static int find_sym_ascii_index(uint8_t b)
{
    for (uint8_t i = 0U; i < 28U; ++i) {
        if (k_sym_ascii[i] == b) {
            return (int)i;
        }
    }
    return -1;
}

static int match_lowercase_ngram(const uint8_t *s, size_t remaining, size_t *matched_len)
{
    if (remaining >= 3U && is_ascii_lower(s[0]) && is_ascii_lower(s[1]) && is_ascii_lower(s[2])) {
        if (memcmp(s, "the", 3U) == 0) {
            *matched_len = 3U;
            return 5;
        }
        if (memcmp(s, "ing", 3U) == 0) {
            *matched_len = 3U;
            return 18;
        }
    }
    if (remaining >= 2U && is_ascii_lower(s[0]) && is_ascii_lower(s[1])) {
        static const uint8_t k_digraph_cells[14] = {
            8U, 9U, 10U, 11U, 12U, 13U, 17U, 19U, 20U, 21U, 25U, 29U, 37U, 39U,
        };
        for (size_t i = 0U; i < sizeof(k_digraph_cells); ++i) {
            const uint8_t c = k_digraph_cells[i];
            if ((uint8_t)k_primary_tokens[c][0] == s[0] &&
                (uint8_t)k_primary_tokens[c][1] == s[1]) {
                *matched_len = 2U;
                return (int)c;
            }
        }
    }
    *matched_len = 1U;
    return find_single_lower_cell(s[0]);
}

static bool validate_utf8_sequence(const uint8_t *bytes, size_t remaining, size_t *seq_len)
{
    if (remaining == 0U) return false;
    const uint8_t b0 = bytes[0];
    if (b0 < 0x80U) {
        *seq_len = 1U;
        return true;
    }
    if ((b0 & 0xE0U) == 0xC0U) {
        if (remaining < 2U) return false;
        const uint8_t b1 = bytes[1];
        if ((b1 & 0xC0U) != 0x80U) return false;
        const uint32_t cp = ((uint32_t)(b0 & 0x1FU) << 6U) | (uint32_t)(b1 & 0x3FU);
        if (cp < 0x80U) return false;
        *seq_len = 2U;
        return true;
    }
    if ((b0 & 0xF0U) == 0xE0U) {
        if (remaining < 3U) return false;
        const uint8_t b1 = bytes[1];
        const uint8_t b2 = bytes[2];
        if ((b1 & 0xC0U) != 0x80U || (b2 & 0xC0U) != 0x80U) return false;
        const uint32_t cp = ((uint32_t)(b0 & 0x0FU) << 12U) |
                            ((uint32_t)(b1 & 0x3FU) << 6U) |
                            (uint32_t)(b2 & 0x3FU);
        if (cp < 0x800U || (cp >= 0xD800U && cp <= 0xDFFFU)) return false;
        *seq_len = 3U;
        return true;
    }
    if ((b0 & 0xF8U) == 0xF0U) {
        if (remaining < 4U) return false;
        const uint8_t b1 = bytes[1];
        const uint8_t b2 = bytes[2];
        const uint8_t b3 = bytes[3];
        if ((b1 & 0xC0U) != 0x80U || (b2 & 0xC0U) != 0x80U || (b3 & 0xC0U) != 0x80U) return false;
        const uint32_t cp = ((uint32_t)(b0 & 0x07U) << 18U) |
                            ((uint32_t)(b1 & 0x3FU) << 12U) |
                            ((uint32_t)(b2 & 0x3FU) << 6U) |
                            (uint32_t)(b3 & 0x3FU);
        if (cp < 0x10000U || cp > 0x10FFFFU) return false;
        *seq_len = 4U;
        return true;
    }
    return false;
}

static bool push_cell(uint8_t *cells, size_t *count, uint8_t cell)
{
    if (*count >= KIOLEC_MAX_CELLS) return false;
    cells[(*count)++] = (uint8_t)(cell & 0x3FU);
    return true;
}

static uint8_t unpack_cell(const uint8_t *packed, size_t index)
{
    const size_t bit_offset = index * 6U;
    const size_t byte_idx = bit_offset >> 3U;
    const unsigned shift = (unsigned)(bit_offset & 7U);
    if (shift <= 2U) {
        return (uint8_t)((packed[byte_idx] >> (2U - shift)) & 0x3FU);
    }
    const unsigned hi_bits = 8U - shift;
    const unsigned lo_bits = 6U - hi_bits;
    const uint8_t hi = (uint8_t)(packed[byte_idx] & ((1U << hi_bits) - 1U));
    const uint8_t lo = (uint8_t)(packed[byte_idx + 1U] >> (8U - lo_bits));
    return (uint8_t)((hi << lo_bits) | lo);
}

uint8_t kiolec_unpack_cell(const uint8_t *packet, size_t packet_len, size_t cell_index)
{
    if (packet == NULL || packet_len < KIOLEC_HEADER_BYTES) return 0U;
    const uint16_t count = (uint16_t)((uint16_t)packet[8] | ((uint16_t)packet[9] << 8U));
    if (cell_index >= count) return 0U;
    const size_t needed = KIOLEC_HEADER_BYTES + (((size_t)count * 6U + 7U) / 8U);
    if (packet_len < needed) return 0U;
    return unpack_cell(packet + KIOLEC_HEADER_BYTES, cell_index);
}

const char *kiolec_cell_token(uint8_t cell)
{
    if (cell < 60U) return k_primary_tokens[cell];
    switch (cell) {
    case KIOLEC_CELL_SHIFT_UP: return "SHIFT_UP";
    case KIOLEC_CELL_CAPS_LK:  return "CAPS_LK";
    case KIOLEC_CELL_SYM_ASC:  return "SYM_ASC";
    case KIOLEC_CELL_UTF8_RAW: return "UTF8_RAW";
    default: return "?";
    }
}

uint8_t kiolec_sym_ascii_byte(uint8_t sym_index)
{
    return sym_index < 28U ? k_sym_ascii[sym_index] : 0U;
}

const char *kiolec_preset_name(uint8_t preset)
{
    switch (preset) {
    case KIOLEC_AUTO:         return "auto";
    case KIOLEC_NEUTRAL:      return "neutral";
    case KIOLEC_HAPPY:        return "happy";
    case KIOLEC_ANGRY:        return "angry";
    case KIOLEC_CURIOUS:      return "curious";
    case KIOLEC_SLEEPY:       return "sleepy";
    case KIOLEC_CONFUSED:     return "confused";
    case KIOLEC_AFFECTIONATE: return "affectionate";
    case KIOLEC_FOCUSED:      return "focused";
    default:                  return "unknown";
    }
}

const char *kiolec_result_str(kiolec_result_t res)
{
    switch (res) {
    case KIOLEC_OK:           return "ok";
    case KIOLEC_ERR_ARG:      return "invalid argument";
    case KIOLEC_ERR_CAPACITY: return "capacity exceeded";
    case KIOLEC_ERR_UTF8:     return "invalid UTF-8 sequence";
    case KIOLEC_ERR_HEADER:   return "invalid KLC2 header";
    case KIOLEC_ERR_CORRUPT:  return "corrupt KLC2 cell stream";
    default:                  return "unknown error";
    }
}

static void pack_cells(const uint8_t *cells, size_t cell_count, uint8_t *out_packed)
{
    const size_t packed_bytes = (cell_count * 6U + 7U) / 8U;
    if (packed_bytes > 0U) {
        memset(out_packed, 0, packed_bytes);
    }
    for (size_t i = 0U; i < cell_count; ++i) {
        const uint8_t val = (uint8_t)(cells[i] & 0x3FU);
        const size_t bit_offset = i * 6U;
        const size_t byte_idx = bit_offset >> 3U;
        const unsigned shift = (unsigned)(bit_offset & 7U);
        if (shift <= 2U) {
            out_packed[byte_idx] |= (uint8_t)(val << (2U - shift));
        } else {
            const unsigned hi_bits = 8U - shift;
            const unsigned lo_bits = 6U - hi_bits;
            out_packed[byte_idx] |= (uint8_t)(val >> lo_bits);
            out_packed[byte_idx + 1U] |= (uint8_t)(val << (8U - lo_bits));
        }
    }
}

kiolec_result_t kiolec_encode(
    const char *utf8_text,
    size_t text_len,
    const kiolec_header_t *options,
    uint8_t *out_packet,
    size_t packet_capacity,
    size_t *out_packet_len
)
{
    if ((utf8_text == NULL && text_len > 0U) || out_packet == NULL || out_packet_len == NULL) {
        return KIOLEC_ERR_ARG;
    }
    const kiolec_header_t hdr = options != NULL ? *options : kiolec_default_header();
    if ((hdr.expressive_state >> 4U) > KIOLEC_FOCUSED ||
        hdr.tract_scale_q6 < KIOLEC_MIN_TRACT_Q6 ||
        hdr.tract_scale_q6 > KIOLEC_MAX_TRACT_Q6 ||
        (hdr.flags & ~KIOLEC_KNOWN_FLAGS) != 0U ||
        hdr.root_midi_q2 > KIOLEC_MAX_ROOT_MIDI_Q2 ||
        hdr.tempo_scale_q6 < KIOLEC_MIN_TEMPO_Q6 ||
        hdr.tempo_scale_q6 > KIOLEC_MAX_TEMPO_Q6 ||
        hdr.warmth_tilt_q7 > KIOLEC_MAX_WARMTH_Q7) {
        return KIOLEC_ERR_HEADER;
    }

    uint8_t cells[KIOLEC_MAX_CELLS];
    size_t cell_count = 0U;
    const uint8_t *bytes = (const uint8_t *)utf8_text;
    size_t i = 0U;

    while (i < text_len) {
        const uint8_t b = bytes[i];
        if (is_ascii_upper(b)) {
            size_t run = 1U;
            while (i + run < text_len && is_ascii_upper(bytes[i + run])) {
                ++run;
            }
            if (run >= 2U) {
                if (!push_cell(cells, &cell_count, KIOLEC_CELL_CAPS_LK)) return KIOLEC_ERR_CAPACITY;
                for (size_t k = 0U; k < run; ++k) {
                    const int lc = find_single_lower_cell((uint8_t)(bytes[i + k] + 32U));
                    if (lc < 0 || !push_cell(cells, &cell_count, (uint8_t)lc)) {
                        return KIOLEC_ERR_CAPACITY;
                    }
                }
                i += run;
                if (i < text_len && is_ascii_lower(bytes[i])) {
                    if (!push_cell(cells, &cell_count, KIOLEC_CELL_CAPS_LK)) {
                        return KIOLEC_ERR_CAPACITY;
                    }
                }
            } else {
                const int lc = find_single_lower_cell((uint8_t)(b + 32U));
                if (lc < 0 ||
                    !push_cell(cells, &cell_count, KIOLEC_CELL_SHIFT_UP) ||
                    !push_cell(cells, &cell_count, (uint8_t)lc)) {
                    return KIOLEC_ERR_CAPACITY;
                }
                ++i;
            }
            continue;
        }

        if (is_ascii_lower(b)) {
            size_t matched = 1U;
            const int cell = match_lowercase_ngram(bytes + i, text_len - i, &matched);
            if (cell < 0 || !push_cell(cells, &cell_count, (uint8_t)cell)) {
                return KIOLEC_ERR_CAPACITY;
            }
            i += matched;
            continue;
        }

        const int direct = find_direct_nonletter_cell(b);
        if (direct >= 0) {
            if (!push_cell(cells, &cell_count, (uint8_t)direct)) return KIOLEC_ERR_CAPACITY;
            ++i;
            continue;
        }

        const int sym_idx = find_sym_ascii_index(b);
        if (sym_idx >= 0) {
            if (!push_cell(cells, &cell_count, KIOLEC_CELL_SYM_ASC) ||
                !push_cell(cells, &cell_count, (uint8_t)sym_idx)) {
                return KIOLEC_ERR_CAPACITY;
            }
            ++i;
            continue;
        }

        size_t utf8_len = 0U;
        if (!validate_utf8_sequence(bytes + i, text_len - i, &utf8_len)) {
            return KIOLEC_ERR_UTF8;
        }
        if (!push_cell(cells, &cell_count, KIOLEC_CELL_UTF8_RAW)) return KIOLEC_ERR_CAPACITY;
        if (utf8_len == 1U) {
            const uint8_t b0 = bytes[i];
            if (!push_cell(cells, &cell_count, (uint8_t)(b0 >> 2U)) ||
                !push_cell(cells, &cell_count, (uint8_t)((b0 & 0x03U) << 4U))) {
                return KIOLEC_ERR_CAPACITY;
            }
        } else if (utf8_len == 2U) {
            const uint8_t b0 = bytes[i], b1 = bytes[i + 1U];
            if (!push_cell(cells, &cell_count, (uint8_t)(b0 >> 2U)) ||
                !push_cell(cells, &cell_count, (uint8_t)(((b0 & 0x03U) << 4U) | (b1 >> 4U))) ||
                !push_cell(cells, &cell_count, (uint8_t)((b1 & 0x0FU) << 2U))) {
                return KIOLEC_ERR_CAPACITY;
            }
        } else if (utf8_len == 3U) {
            const uint8_t b0 = bytes[i], b1 = bytes[i + 1U], b2 = bytes[i + 2U];
            if (!push_cell(cells, &cell_count, (uint8_t)(b0 >> 2U)) ||
                !push_cell(cells, &cell_count, (uint8_t)(((b0 & 0x03U) << 4U) | (b1 >> 4U))) ||
                !push_cell(cells, &cell_count, (uint8_t)(((b1 & 0x0FU) << 2U) | (b2 >> 6U))) ||
                !push_cell(cells, &cell_count, (uint8_t)(b2 & 0x3FU))) {
                return KIOLEC_ERR_CAPACITY;
            }
        } else {
            const uint8_t b0 = bytes[i], b1 = bytes[i + 1U], b2 = bytes[i + 2U], b3 = bytes[i + 3U];
            if (!push_cell(cells, &cell_count, (uint8_t)(b0 >> 2U)) ||
                !push_cell(cells, &cell_count, (uint8_t)(((b0 & 0x03U) << 4U) | (b1 >> 4U))) ||
                !push_cell(cells, &cell_count, (uint8_t)(((b1 & 0x0FU) << 2U) | (b2 >> 6U))) ||
                !push_cell(cells, &cell_count, (uint8_t)(b2 & 0x3FU)) ||
                !push_cell(cells, &cell_count, (uint8_t)(b3 >> 2U)) ||
                !push_cell(cells, &cell_count, (uint8_t)((b3 & 0x03U) << 4U))) {
                return KIOLEC_ERR_CAPACITY;
            }
        }
        i += utf8_len;
    }

    const size_t packed_bytes = (cell_count * 6U + 7U) / 8U;
    const size_t total_bytes = KIOLEC_HEADER_BYTES + packed_bytes;
    if (packet_capacity < total_bytes) {
        return KIOLEC_ERR_CAPACITY;
    }

    out_packet[0] = (uint8_t)'K';
    out_packet[1] = (uint8_t)'L';
    out_packet[2] = (uint8_t)'C';
    out_packet[3] = (uint8_t)'2';
    out_packet[4] = (uint8_t)((KIOLEC_VERSION << 4U) | (hdr.flags & KIOLEC_KNOWN_FLAGS));
    out_packet[5] = hdr.root_midi_q2;
    out_packet[6] = hdr.tempo_scale_q6;
    out_packet[7] = hdr.warmth_tilt_q7;
    out_packet[8] = (uint8_t)(cell_count & 0xFFU);
    out_packet[9] = (uint8_t)((cell_count >> 8U) & 0xFFU);
    out_packet[10] = hdr.expressive_state;
    out_packet[11] = hdr.tract_scale_q6;
    pack_cells(cells, cell_count, out_packet + KIOLEC_HEADER_BYTES);

    *out_packet_len = total_bytes;
    return KIOLEC_OK;
}

static kiolec_result_t decode_internal(
    const uint8_t *packet,
    size_t packet_len,
    char *out_utf8,
    size_t out_capacity,
    size_t *out_text_len,
    kiolec_header_t *out_header,
    bool write_output
)
{
    if (packet == NULL || packet_len < KIOLEC_HEADER_BYTES) {
        return KIOLEC_ERR_HEADER;
    }
    if (packet[0] != (uint8_t)'K' || packet[1] != (uint8_t)'L' ||
        packet[2] != (uint8_t)'C' || packet[3] != (uint8_t)'2') {
        return KIOLEC_ERR_HEADER;
    }
    const uint8_t ver = (uint8_t)(packet[4] >> 4U);
    const uint8_t flags = (uint8_t)(packet[4] & 0x0FU);
    if (ver != KIOLEC_VERSION || (flags & ~KIOLEC_KNOWN_FLAGS) != 0U) {
        return KIOLEC_ERR_HEADER;
    }
    const uint8_t root_midi_q2 = packet[5];
    const uint8_t tempo_q6 = packet[6];
    const uint8_t warmth_q7 = packet[7];
    if ((packet[10] >> 4U) > KIOLEC_FOCUSED ||
        packet[11] < KIOLEC_MIN_TRACT_Q6 || packet[11] > KIOLEC_MAX_TRACT_Q6 ||
        root_midi_q2 > KIOLEC_MAX_ROOT_MIDI_Q2 ||
        tempo_q6 < KIOLEC_MIN_TEMPO_Q6 ||
        tempo_q6 > KIOLEC_MAX_TEMPO_Q6 ||
        warmth_q7 > KIOLEC_MAX_WARMTH_Q7) {
        return KIOLEC_ERR_HEADER;
    }
    const uint16_t cell_count = (uint16_t)((uint16_t)packet[8] | ((uint16_t)packet[9] << 8U));
    if (cell_count > KIOLEC_MAX_CELLS) {
        return KIOLEC_ERR_HEADER;
    }
    const size_t packed_bytes = ((size_t)cell_count * 6U + 7U) / 8U;
    if (packet_len != KIOLEC_HEADER_BYTES + packed_bytes) {
        return KIOLEC_ERR_HEADER;
    }
    const uint8_t *packed = packet + KIOLEC_HEADER_BYTES;
    const unsigned tail_bits = (unsigned)((packed_bytes * 8U) - ((size_t)cell_count * 6U));
    if (tail_bits > 0U && packed_bytes > 0U) {
        const uint8_t mask = (uint8_t)((1U << tail_bits) - 1U);
        if ((packed[packed_bytes - 1U] & mask) != 0U) {
            return KIOLEC_ERR_CORRUPT;
        }
    }

    bool shift_next = false;
    bool caps_lock = false;
    size_t out_pos = 0U;
    size_t idx = 0U;

    while (idx < cell_count) {
        const uint8_t cell = unpack_cell(packed, idx++);
        if (shift_next) {
            if (!is_single_lower_cell(cell)) return KIOLEC_ERR_CORRUPT;
            const char ch = (char)(k_primary_tokens[cell][0] - 32);
            if (write_output) {
                if (out_pos + 1U > out_capacity) return KIOLEC_ERR_CAPACITY;
                out_utf8[out_pos] = ch;
            }
            ++out_pos;
            shift_next = false;
            continue;
        }
        if (cell == KIOLEC_CELL_SHIFT_UP) {
            if (caps_lock) return KIOLEC_ERR_CORRUPT;
            shift_next = true;
            continue;
        }
        if (cell == KIOLEC_CELL_CAPS_LK) {
            caps_lock = !caps_lock;
            continue;
        }
        if (cell < 42U) {
            if (caps_lock) {
                if (!is_single_lower_cell(cell)) return KIOLEC_ERR_CORRUPT;
                const char ch = (char)(k_primary_tokens[cell][0] - 32);
                if (write_output) {
                    if (out_pos + 1U > out_capacity) return KIOLEC_ERR_CAPACITY;
                    out_utf8[out_pos] = ch;
                }
                ++out_pos;
            } else {
                const char *tok = k_primary_tokens[cell];
                const size_t tlen = strlen(tok);
                if (write_output) {
                    if (out_pos + tlen > out_capacity) return KIOLEC_ERR_CAPACITY;
                    memcpy(out_utf8 + out_pos, tok, tlen);
                }
                out_pos += tlen;
            }
            continue;
        }
        if (cell < 60U) {
            caps_lock = false;
            const char ch = k_primary_tokens[cell][0];
            if (write_output) {
                if (out_pos + 1U > out_capacity) return KIOLEC_ERR_CAPACITY;
                out_utf8[out_pos] = ch;
            }
            ++out_pos;
            continue;
        }
        if (cell == KIOLEC_CELL_SYM_ASC) {
            caps_lock = false;
            if (idx >= cell_count) return KIOLEC_ERR_CORRUPT;
            const uint8_t sym = unpack_cell(packed, idx++);
            if (sym >= 28U) return KIOLEC_ERR_CORRUPT;
            if (write_output) {
                if (out_pos + 1U > out_capacity) return KIOLEC_ERR_CAPACITY;
                out_utf8[out_pos] = (char)k_sym_ascii[sym];
            }
            ++out_pos;
            continue;
        }
        /* cell == KIOLEC_CELL_UTF8_RAW */
        caps_lock = false;
        if (idx + 2U > cell_count) return KIOLEC_ERR_CORRUPT;
        const uint8_t s0 = unpack_cell(packed, idx++);
        const uint8_t s1 = unpack_cell(packed, idx++);
        const uint8_t b0 = (uint8_t)((s0 << 2U) | (s1 >> 4U));
        uint8_t raw[4];
        size_t raw_len = 0U;
        if (b0 < 0x80U) {
            if ((s1 & 0x0FU) != 0U) return KIOLEC_ERR_CORRUPT;
            raw[0] = b0;
            raw_len = 1U;
        } else if ((b0 & 0xE0U) == 0xC0U) {
            if (idx + 1U > cell_count) return KIOLEC_ERR_CORRUPT;
            const uint8_t s2 = unpack_cell(packed, idx++);
            if ((s2 & 0x03U) != 0U) return KIOLEC_ERR_CORRUPT;
            raw[0] = b0;
            raw[1] = (uint8_t)(((s1 & 0x0FU) << 4U) | (s2 >> 2U));
            raw_len = 2U;
        } else if ((b0 & 0xF0U) == 0xE0U) {
            if (idx + 2U > cell_count) return KIOLEC_ERR_CORRUPT;
            const uint8_t s2 = unpack_cell(packed, idx++);
            const uint8_t s3 = unpack_cell(packed, idx++);
            raw[0] = b0;
            raw[1] = (uint8_t)(((s1 & 0x0FU) << 4U) | (s2 >> 2U));
            raw[2] = (uint8_t)(((s2 & 0x03U) << 6U) | s3);
            raw_len = 3U;
        } else if ((b0 & 0xF8U) == 0xF0U) {
            if (idx + 4U > cell_count) return KIOLEC_ERR_CORRUPT;
            const uint8_t s2 = unpack_cell(packed, idx++);
            const uint8_t s3 = unpack_cell(packed, idx++);
            const uint8_t s4 = unpack_cell(packed, idx++);
            const uint8_t s5 = unpack_cell(packed, idx++);
            if ((s5 & 0x0FU) != 0U) return KIOLEC_ERR_CORRUPT;
            raw[0] = b0;
            raw[1] = (uint8_t)(((s1 & 0x0FU) << 4U) | (s2 >> 2U));
            raw[2] = (uint8_t)(((s2 & 0x03U) << 6U) | s3);
            raw[3] = (uint8_t)((s4 << 2U) | (s5 >> 4U));
            raw_len = 4U;
        } else {
            return KIOLEC_ERR_CORRUPT;
        }
        size_t checked_len = 0U;
        if (!validate_utf8_sequence(raw, raw_len, &checked_len) || checked_len != raw_len) {
            return KIOLEC_ERR_CORRUPT;
        }
        if (write_output) {
            if (out_pos + raw_len > out_capacity) return KIOLEC_ERR_CAPACITY;
            memcpy(out_utf8 + out_pos, raw, raw_len);
        }
        out_pos += raw_len;
    }

    if (shift_next) {
        return KIOLEC_ERR_CORRUPT;
    }
    if (write_output && out_pos < out_capacity) {
        out_utf8[out_pos] = '\0';
    }
    if (out_text_len != NULL) {
        *out_text_len = out_pos;
    }
    if (out_header != NULL) {
        *out_header = (kiolec_header_t){
            .flags = flags,
            .root_midi_q2 = root_midi_q2,
            .tempo_scale_q6 = tempo_q6,
            .warmth_tilt_q7 = warmth_q7,
            .cell_count = cell_count,
            .expressive_state = packet[10],
            .tract_scale_q6 = packet[11],
        };
    }
    return KIOLEC_OK;
}

kiolec_result_t kiolec_validate(
    const uint8_t *packet,
    size_t packet_len,
    kiolec_header_t *out_header
)
{
    return decode_internal(packet, packet_len, NULL, 0U, NULL, out_header, false);
}

kiolec_result_t kiolec_decode(
    const uint8_t *packet,
    size_t packet_len,
    char *out_utf8,
    size_t out_capacity,
    size_t *out_text_len,
    kiolec_header_t *out_header
)
{
    if (out_utf8 == NULL || out_text_len == NULL) {
        return KIOLEC_ERR_ARG;
    }
    return decode_internal(packet, packet_len, out_utf8, out_capacity, out_text_len, out_header, true);
}

/* --- Cell articulation and phrase prosody --- */

static bool is_nucleus_cell(uint8_t cell, uint8_t *out_formant, uint8_t *out_base_blocks)
{
    switch (cell) {
    case 0U:  /* "a"   */ *out_formant = 0U; *out_base_blocks = 4U; return true;
    case 1U:  /* "e"   */ *out_formant = 1U; *out_base_blocks = 4U; return true;
    case 2U:  /* "i"   */ *out_formant = 2U; *out_base_blocks = 4U; return true;
    case 3U:  /* "o"   */ *out_formant = 3U; *out_base_blocks = 4U; return true;
    case 4U:  /* "u"   */ *out_formant = 4U; *out_base_blocks = 4U; return true;
    case 5U:  /* "the" */ *out_formant = 5U; *out_base_blocks = 3U; return true;
    case 8U:  /* "an"  */ *out_formant = 0U; *out_base_blocks = 5U; return true;
    case 9U:  /* "er"  */ *out_formant = 1U; *out_base_blocks = 5U; return true;
    case 10U: /* "in"  */ *out_formant = 2U; *out_base_blocks = 5U; return true;
    case 11U: /* "on"  */ *out_formant = 3U; *out_base_blocks = 5U; return true;
    case 12U: /* "ou"  */ *out_formant = 4U; *out_base_blocks = 5U; return true;
    case 17U: /* "ea"  */ *out_formant = 1U; *out_base_blocks = 5U; return true;
    case 18U: /* "ing" */ *out_formant = 2U; *out_base_blocks = 5U; return true;
    case 19U: /* "or"  */ *out_formant = 3U; *out_base_blocks = 5U; return true;
    case 20U: /* "to"  */ *out_formant = 4U; *out_base_blocks = 3U; return true;
    case 21U: /* "he"  */ *out_formant = 5U; *out_base_blocks = 4U; return true;
    case 23U: /* "y"   */ *out_formant = 2U; *out_base_blocks = 4U; return true;
    case 25U: /* "en"  */ *out_formant = 1U; *out_base_blocks = 5U; return true;
    case 29U: /* "re"  */ *out_formant = 5U; *out_base_blocks = 4U; return true;
    default: return false;
    }
}

enum {
    STOP, BUZZ, NASAL, LIQUID, HISS, BREATH, DENTAL, PALATAL
};

typedef struct {
    uint16_t f1, f2;
    uint8_t ms, manner;
} tract_t;

static const tract_t loci[42] = {
    [6]  = {255,  930, 26, NASAL},
    [7]  = {310, 1750, 24, NASAL},
    [13] = {435, 1540, 24, DENTAL},
    [14] = {405, 1210, 26, LIQUID},
    [15] = {465, 1430, 28, LIQUID},
    [16] = {310,  760, 22, BUZZ},
    [22] = {325,  690, 24, LIQUID},
    [23] = {290, 2410, 24, PALATAL},
    [24] = {420, 2150, 22, STOP},
    [26] = {330, 1830, 18, BUZZ},
    [27] = {460, 1130, 24, DENTAL},
    [28] = {360, 2040, 26, BUZZ},
    [30] = {660, 1350, 28, BREATH},
    [31] = {365, 2290, 26, PALATAL},
    [32] = {380, 1960, 26, STOP},
    [33] = {285,  690, 20, STOP},
    [34] = {450, 1580, 28, STOP},
    [35] = {355, 2600, 26, HISS},
    [36] = {350, 1800, 16, STOP},
    [37] = {330, 2350, 28, HISS},
    [38] = {385, 1050, 22, DENTAL},
    [39] = {290, 1650, 28, NASAL},
    [40] = {430, 2230, 24, HISS},
    [41] = {350, 2450, 22, HISS},
};

static int embedded(uint8_t c, bool end)
{
    if (end) {
        switch (c) {
        case 8: case 10: case 11: case 25: return 7;
        case 18: return 39;
        case 9: case 19: return 15;
        default: return -1;
        }
    }
    switch (c) {
    case 5:  return 13;
    case 20: return 36;
    case 21: return 30;
    case 29: return 15;
    default: return -1;
    }
}

static void plan(const uint8_t *p, kiolec_header_t h, kiolec_syllable_t *out)
{
    unsigned hash = 5381U, beat = 0U, raw = 0U;
    int vowel = -1, word = 0;
    bool caps = false, stress = false;

    for (int i = 0; i < (int)h.cell_count; i++) {
        uint8_t c = unpack_cell(p, (size_t)i), f = 5U, b = 0U;
        kiolec_syllable_t *x = out + i;
        *x = (kiolec_syllable_t){
            .cell = c, .formant = 5U, .pitch_degree = 1U
        };
        int ms;
        if (raw) {
            raw--;
            x->flags = KIOLEC_SYL_PAYLOAD;
            ms = 8 + (int)(c % 5U);
        } else if (c >= 60U) {
            x->flags = KIOLEC_SYL_SIGN;
            ms = c == 61U ? 18 : 12;
            if (c == 60U) {
                stress = true;
            }
            if (c == 61U) {
                caps = !caps;
            }
            if (c == 62U) {
                raw = 1U;
            }
            if (c == 63U) {
                unsigned lead = unpack_cell(p, (size_t)(i + 1));
                raw = lead < 48U ? 2U : lead < 56U ? 3U : lead < 60U ? 4U : 6U;
            }
        } else if (c >= 52U) {
            caps = stress = false;
            bool pause = (c >= 53U && c <= 56U) || c == 59U;
            x->flags = pause ? KIOLEC_SYL_BREAK : KIOLEC_SYL_SIGN;
            ms = pause ? (c == 54U ? 92 : c == 59U ? 212 : c == 56U ? 146 : 170)
                       : c == 52U ? 14 : c == 57U ? 9 : 20;
            for (int j = i - 1; j >= word && !(out[j].flags & KIOLEC_SYL_VOWEL); --j) {
                if (out[j].flags & KIOLEC_SYL_CONSONANT) {
                    out[j].flags |= KIOLEC_SYL_CODA;
                }
            }
            if (pause) {
                if (vowel >= 0) {
                    out[vowel].pitch_degree = c == 55U ? 5U : c == 56U ? 4U : c == 54U ? 2U : 0U;
                    out[vowel].ms = (uint16_t)(out[vowel].ms + (c == 54U ? 12U : 32U));
                }
                vowel = -1;
                beat = 0U;
            }
            word = i + 1;
            hash = 5381U;
        } else {
            hash = (hash * 33U + c) & 65535U;
            bool digit = c >= 42U;
            if (digit) {
                caps = false;
                f = (uint8_t)((c - 42U) % 6U);
                b = 4U;
            }
            bool y = c == 23U && (i + 1) < (int)h.cell_count && unpack_cell(p, (size_t)(i + 1)) < 5U;
            if (digit || (!y && is_nucleus_cell(c, &f, &b))) {
                bool accent = stress || caps || digit;
                x->flags = (uint8_t)(KIOLEC_SYL_VOWEL | (accent ? KIOLEC_SYL_STRESS : 0U));
                x->formant = f;
                x->pitch_degree = (uint8_t)((beat ? (beat < 4U ? 2U : 1U) + (hash % 3U) : 1U + (hash & 1U)) + (accent ? 1U : 0U));
                ms = 16 * (int)b + 4 + (int)((c * 7U) % 9U) + 16 * (accent ? 1 : 0);
                vowel = i;
                beat++;
                hash = 5381U;
                stress = false;
            } else {
                x->flags = KIOLEC_SYL_CONSONANT;
                ms = (int)loci[c].ms + (c == 37U || c == 39U ? 10 : 0);
            }
        }
        x->ms = (uint16_t)((ms * 64 + (int)h.tempo_scale_q6 / 2) / (int)h.tempo_scale_q6);
    }

    for (int j = (int)h.cell_count - 1; j >= word && !(out[j].flags & KIOLEC_SYL_VOWEL); j--) {
        if (out[j].flags & KIOLEC_SYL_CONSONANT) {
            out[j].flags |= KIOLEC_SYL_CODA;
        }
    }

    int next = -1, prev = -1;
    for (int i = (int)h.cell_count - 1; i >= 0; i--) {
        if (out[i].flags & KIOLEC_SYL_BREAK) {
            next = -1;
        }
        if (out[i].flags & KIOLEC_SYL_VOWEL) {
            if (next < 0) {
                out[i].flags |= KIOLEC_SYL_END;
            }
            next = i;
        } else if (next >= 0) {
            out[i].pitch_degree = out[next].pitch_degree;
        }
    }

    for (int i = 0; i < (int)h.cell_count; i++) {
        if (out[i].flags & KIOLEC_SYL_VOWEL) {
            prev = i;
        }
        if (prev >= 0 && (out[i].flags & KIOLEC_SYL_CODA)) {
            out[i].pitch_degree = out[prev].pitch_degree;
        }
        if (out[i].flags & KIOLEC_SYL_BREAK) {
            prev = -1;
        }
        if (i == (int)h.cell_count - 1 && (out[i].flags & KIOLEC_SYL_BREAK)) {
            out[i].ms = 40U;
        }
    }
}

bool kiolec_preset_parse(const char *name, kiolec_preset_t *out_preset)
{
    if (name == NULL || out_preset == NULL) return false;
    if (strncmp(name, "talk_", 5U) == 0) {
        name += 5;
    }
    static const struct {
        const char *name;
        kiolec_preset_t preset;
    } map[] = {
        {"auto", KIOLEC_AUTO},
        {"neutral", KIOLEC_NEUTRAL},
        {"happy", KIOLEC_HAPPY},
        {"excited", KIOLEC_HAPPY},
        {"celebrate", KIOLEC_HAPPY},
        {"angry", KIOLEC_ANGRY},
        {"curious", KIOLEC_CURIOUS},
        {"surprised", KIOLEC_CURIOUS},
        {"surprised_motion", KIOLEC_CURIOUS},
        {"sad", KIOLEC_SLEEPY},
        {"sad_motion", KIOLEC_SLEEPY},
        {"sleepy", KIOLEC_SLEEPY},
        {"bored", KIOLEC_SLEEPY},
        {"confused", KIOLEC_CONFUSED},
        {"affectionate", KIOLEC_AFFECTIONATE},
        {"love", KIOLEC_AFFECTIONATE},
        {"cute", KIOLEC_AFFECTIONATE},
        {"focused", KIOLEC_FOCUSED},
        {"thinking", KIOLEC_FOCUSED},
        {"listening", KIOLEC_FOCUSED},
    };
    for (size_t i = 0U; i < sizeof(map) / sizeof(map[0]); ++i) {
        if (strcmp(name, map[i].name) == 0) {
            *out_preset = map[i].preset;
            return true;
        }
    }
    return false;
}

static kiolec_preset_t face_preset(const char *name)
{
    kiolec_preset_t parsed = KIOLEC_NEUTRAL;
    if (name != NULL && kiolec_preset_parse(name, &parsed) && parsed != KIOLEC_AUTO) {
        return parsed;
    }
    return KIOLEC_NEUTRAL;
}

static uint32_t phrase(
    kiolec_header_t h,
    uint8_t preset,
    kiolec_syllable_t *frames,
    kiolec_synth_t *s
)
{
    static const struct {
        float valence, energy, warmth, restless, load;
    } color[] = {
        [KIOLEC_NEUTRAL]      = { 0.00F,  0.00F,  0.00F,  0.00F,  0.00F},
        [KIOLEC_HAPPY]        = { 0.93F,  0.61F,  0.08F,  0.34F, -0.11F},
        [KIOLEC_ANGRY]        = {-0.95F,  0.35F, -0.23F,  0.10F,  0.02F},
        [KIOLEC_CURIOUS]      = { 0.23F,  0.16F,  0.05F,  0.71F,  0.03F},
        [KIOLEC_SLEEPY]       = {-0.22F, -0.34F,  0.09F, -0.13F,  0.00F},
        [KIOLEC_CONFUSED]     = {-0.28F,  0.09F, -0.07F,  0.21F,  0.77F},
        [KIOLEC_AFFECTIONATE] = { 0.62F, -0.07F,  0.45F, -0.10F, -0.08F},
        [KIOLEC_FOCUSED]      = { 0.00F, -0.05F, -0.05F, -0.13F,  0.37F},
    };
    if (!preset) {
        preset = KIOLEC_NEUTRAL;
    }
    float v = color[preset].valence;
    float energy = color[preset].energy;
    float aff = color[preset].warmth;
    float r = color[preset].restless;
    float load = color[preset].load;

    if (h.flags & KIOLEC_FLAG_AFFECT_ACTIVE) {
        const float depth = preset == KIOLEC_NEUTRAL ? 0.60F : 0.12F;
        v += depth * (float)((int)((h.expressive_state >> 2U) & 3U) - 2) * 0.5F;
        energy += depth * (float)((int)(h.expressive_state & 3U) - 1) * 0.30F;
    }
    float inner = (h.flags & KIOLEC_FLAG_INNER_MODE) ? 1.0F : 0.0F;
    float sleep = fmaxf(0.0F, -energy * 3.0F);
    float ask = fmaxf(0.0F, r - 0.55F * energy);

    if (s) {
        s->live_preset = preset;
        s->tract = (float)h.tract_scale_q6 / 64.0F;
        s->edge = 0.38F * (1.0F - 0.34F * inner);
        s->attack = preset == KIOLEC_ANGRY ? 0.023F : 0.014F;
        s->pitch_alpha = 0.0048F / (1.0F + 2.5F * fmaxf(0.0F, aff) + sleep + 0.6F * inner);
        s->warmth_scale = (0.65F + 0.70F * (float)h.warmth_tilt_q7 / 128.0F) *
                          (1.0F - 0.20F * inner) *
                          (1.0F - 0.58F * aff + 0.32F * energy);
    }

    int start = 0;
    for (int end = 0; end <= (int)h.cell_count; end++) {
        if (end < (int)h.cell_count && !(frames[end].flags & KIOLEC_SYL_BREAK)) {
            continue;
        }
        int last = -1, prefinal = -1, middle = -1;
        for (int i = start; i < end; i++) {
            if (frames[i].flags & KIOLEC_SYL_VOWEL) {
                prefinal = last;
                last = i;
            }
            if (i >= (start + end) / 2 && middle < 0 &&
                frames[i].cell == 52U && frames[i].flags == KIOLEC_SYL_SIGN) {
                middle = i;
            }
        }
        for (int i = start; i < end; i++) {
            kiolec_syllable_t *x = frames + i;
            float u = (float)(i - start + 1) / (float)(end - start);
            float ratio = 1.0F + 0.055F * v + 0.09F * energy - 0.19F * sleep * u - 0.10F * inner * u;
            if (preset == KIOLEC_ANGRY) {
                ratio -= 0.10F + 0.13F * u;
            }
            if (preset == KIOLEC_HAPPY) {
                ratio += (i & 1) ? 0.065F : 0.0F;
            }
            if (i == last) {
                ratio += 0.35F * ask + 0.17F * load;
                if (ask > 0.28F) {
                    x->pitch_degree = 3U;
                }
            }
            if (i == prefinal) {
                ratio -= 0.12F * load;
            }
            if (x->flags & KIOLEC_SYL_VOWEL) {
                float rate = 1.0F - 0.52F * energy * u + 0.25F * sleep + 0.38F * aff + 0.14F * inner;
                rate += load * ((i & 1) ? 0.31F : -0.13F);
                x->ms = (uint16_t)((float)x->ms * rate + 0.5F);
                if (i == prefinal && energy > 0.30F) {
                    x->pitch_degree = 5U;
                }
            }
            if ((i == middle || (middle < 0 && i == prefinal)) && load > 0.0F) {
                x->pause = (uint8_t)(x->pause + (uint8_t)(210.0F * load));
            }
            if (i == prefinal) {
                x->pause = (uint8_t)(x->pause + (uint8_t)(152.0F * ask));
            }
            x->bend = (int8_t)((ratio - 1.0F) * 200.0F);
        }
        start = end + 1;
    }

    /* A live change must never shorten the frame under the render cursor. */
    uint32_t total = s ? (s->total_samples_rendered - s->syllable_sample_pos) / 16U : 0U;
    for (size_t i = s ? s->current_syllable : 0U; i < h.cell_count; i++) {
        total += (uint32_t)frames[i].ms + (uint32_t)frames[i].pause;
    }
    uint8_t pad = (uint8_t)((20U - (total % 20U)) % 20U);
    if (h.cell_count) {
        frames[h.cell_count - 1U].pause = (uint8_t)(frames[h.cell_count - 1U].pause + pad);
    }
    return total + pad;
}

kiolec_result_t kiolec_coalesce(
    const uint8_t *packet,
    size_t len,
    kiolec_syllable_t *out,
    size_t cap,
    size_t *count,
    uint32_t *duration
)
{
    if (!out || !count) {
        return KIOLEC_ERR_ARG;
    }
    kiolec_header_t h;
    kiolec_result_t err = kiolec_validate(packet, len, &h);
    if (err != KIOLEC_OK) {
        return err;
    }
    if (h.cell_count > cap) {
        return KIOLEC_ERR_CAPACITY;
    }
    plan(packet + KIOLEC_HEADER_BYTES, h, out);
    *count = h.cell_count;
    uint32_t ms = phrase(h, (uint8_t)(h.expressive_state >> 4U), out, NULL);
    if (duration) {
        *duration = ms;
    }
    return KIOLEC_OK;
}

void kiolec_synth_face(kiolec_synth_t *s, const char *expression)
{
    if (!s || s->finished || (s->header.expressive_state >> 4U)) {
        return;
    }
    uint8_t preset = (uint8_t)face_preset(expression);
    if (s->live_preset == preset) {
        return;
    }
    kiolec_syllable_t current = s->syllables[s->current_syllable];
    plan(s->packed, s->header, s->syllables);
    phrase(s->header, preset, s->syllables, s);
    if (s->syllable_sample_pos) {
        kiolec_syllable_t *now = s->syllables + s->current_syllable;
        int adjustment = (int)now->ms + (int)now->pause - (int)current.ms - (int)current.pause;
        now->ms = current.ms;
        now->pause = current.pause;
        if (s->current_syllable + 1U < s->syllable_count) {
            s->syllables[s->syllable_count - 1U].pause =
                (uint8_t)(s->syllables[s->syllable_count - 1U].pause + (uint8_t)(((adjustment % 20) + 20) % 20));
        }
    }
}

kiolec_result_t kiolec_duration_ms(
    const uint8_t *packet,
    size_t packet_len,
    uint32_t *out_duration_ms
)
{
    if (out_duration_ms == NULL) {
        return KIOLEC_ERR_ARG;
    }
    kiolec_syllable_t syllables[KIOLEC_MAX_SYLLABLES];
    size_t count = 0U;
    return kiolec_coalesce(
        packet,
        packet_len,
        syllables,
        KIOLEC_MAX_SYLLABLES,
        &count,
        out_duration_ms
    );
}

/* --- Strict RFC 4648 Base64 Helpers --- */

static int b64_val(char c)
{
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    if (c == '+') return 62;
    if (c == '/') return 63;
    return -1;
}

kiolec_result_t kiolec_base64_decode(
    const char *b64,
    size_t b64_len,
    uint8_t *out_bytes,
    size_t out_capacity,
    size_t *out_len
)
{
    if (b64 == NULL || out_bytes == NULL || out_len == NULL) {
        return KIOLEC_ERR_ARG;
    }
    if (b64_len == 0U || (b64_len & 3U) != 0U) {
        return KIOLEC_ERR_CORRUPT;
    }
    size_t pad = 0U;
    if (b64[b64_len - 1U] == '=') ++pad;
    if (b64[b64_len - 2U] == '=') ++pad;
    const size_t expected = (b64_len / 4U) * 3U - pad;
    if (expected > out_capacity) {
        return KIOLEC_ERR_CAPACITY;
    }

    size_t out_idx = 0U;
    for (size_t i = 0U; i < b64_len; i += 4U) {
        const bool last = (i + 4U == b64_len);
        const int v0 = b64_val(b64[i]);
        const int v1 = b64_val(b64[i + 1U]);
        if (v0 < 0 || v1 < 0) return KIOLEC_ERR_CORRUPT;
        int v2 = 0;
        int v3 = 0;
        if (last && pad == 2U) {
            if (b64[i + 2U] != '=' || b64[i + 3U] != '=' || (v1 & 0x0F) != 0) {
                return KIOLEC_ERR_CORRUPT;
            }
            out_bytes[out_idx++] = (uint8_t)((v0 << 2) | (v1 >> 4));
        } else if (last && pad == 1U) {
            v2 = b64_val(b64[i + 2U]);
            if (v2 < 0 || b64[i + 3U] != '=' || (v2 & 0x03) != 0) {
                return KIOLEC_ERR_CORRUPT;
            }
            out_bytes[out_idx++] = (uint8_t)((v0 << 2) | (v1 >> 4));
            out_bytes[out_idx++] = (uint8_t)(((v1 & 0x0F) << 4) | (v2 >> 2));
        } else {
            if (b64[i + 2U] == '=' || b64[i + 3U] == '=') return KIOLEC_ERR_CORRUPT;
            v2 = b64_val(b64[i + 2U]);
            v3 = b64_val(b64[i + 3U]);
            if (v2 < 0 || v3 < 0) return KIOLEC_ERR_CORRUPT;
            out_bytes[out_idx++] = (uint8_t)((v0 << 2) | (v1 >> 4));
            out_bytes[out_idx++] = (uint8_t)(((v1 & 0x0F) << 4) | (v2 >> 2));
            out_bytes[out_idx++] = (uint8_t)(((v2 & 0x03) << 6) | v3);
        }
    }
    *out_len = out_idx;
    return KIOLEC_OK;
}

kiolec_result_t kiolec_base64_encode(
    const uint8_t *bytes,
    size_t len,
    char *out_b64,
    size_t out_capacity,
    size_t *out_b64_len
)
{
    static const char k_alphabet[] =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    if ((bytes == NULL && len > 0U) || out_b64 == NULL || out_b64_len == NULL) {
        return KIOLEC_ERR_ARG;
    }
    const size_t encoded_len = ((len + 2U) / 3U) * 4U;
    if (out_capacity < encoded_len + 1U) {
        return KIOLEC_ERR_CAPACITY;
    }
    size_t j = 0U;
    for (size_t i = 0U; i < len; i += 3U) {
        const uint32_t b0 = bytes[i];
        const uint32_t b1 = (i + 1U < len) ? bytes[i + 1U] : 0U;
        const uint32_t b2 = (i + 2U < len) ? bytes[i + 2U] : 0U;
        const uint32_t triple = (b0 << 16U) | (b1 << 8U) | b2;
        out_b64[j++] = k_alphabet[(triple >> 18U) & 0x3FU];
        out_b64[j++] = k_alphabet[(triple >> 12U) & 0x3FU];
        out_b64[j++] = (i + 1U < len) ? k_alphabet[(triple >> 6U) & 0x3FU] : '=';
        out_b64[j++] = (i + 2U < len) ? k_alphabet[triple & 0x3FU] : '=';
    }
    out_b64[j] = '\0';
    *out_b64_len = j;
    return KIOLEC_OK;
}

/* --- 16 kHz 2-Oscillator + 2-Biquad Formant DSP Engine --- */

static void update_biquad_coeffs(float fc_hz, float bw_hz, float *b0, float *a1, float *a2)
{
    const float fs = (float)KIOLEC_SAMPLE_RATE_HZ;
    if (fc_hz < 120.0F) fc_hz = 120.0F;
    if (fc_hz > 3600.0F) fc_hz = 3600.0F;
    if (bw_hz < 40.0F) bw_hz = 40.0F;
    const float r = expf(-KIOLEC_PI_F * bw_hz / fs);
    const float r2 = r * r;
    const float theta = 2.0F * KIOLEC_PI_F * fc_hz / fs;
    *a1 = -2.0F * r * cosf(theta);
    *a2 = r2;
    *b0 = 0.5F * (1.0F - r2);
}

static float polyblep(float t, float dt)
{
    if (dt <= 0.0F) return 0.0F;
    if (t < dt) {
        const float x = t / dt;
        return x + x - x * x - 1.0F;
    }
    if (t > 1.0F - dt) {
        const float x = (t - 1.0F) / dt;
        return x * x + x + x + 1.0F;
    }
    return 0.0F;
}

size_t kiolec_synth_sizeof(void)
{
    return sizeof(kiolec_synth_t);
}

kiolec_result_t kiolec_synth_init(
    kiolec_synth_t *synth,
    const uint8_t *packet,
    size_t packet_len
)
{
    if (synth == NULL) return KIOLEC_ERR_ARG;
    memset(synth, 0, sizeof(*synth));

    kiolec_result_t res = kiolec_validate(packet, packet_len, &synth->header);
    if (res != KIOLEC_OK) return res;

    memcpy(synth->packed, packet + KIOLEC_HEADER_BYTES, packet_len - KIOLEC_HEADER_BYTES);
    synth->syllable_count = synth->header.cell_count;
    synth->finished = !synth->syllable_count;
    plan(synth->packed, synth->header, synth->syllables);
    phrase(synth->header, (uint8_t)(synth->header.expressive_state >> 4U), synth->syllables, synth);
    synth->lfsr = 0xA1E410C1U;
    /* MIDI 57 (A3) corresponds to root_midi_q2 = 84 -> 220.0 Hz. */
    synth->root_hz = kiolec_root_hz(synth->header.root_midi_q2);
    synth->gain_scale = (synth->header.flags & KIOLEC_FLAG_INNER_MODE) ? 0.72F : 1.0F;
    update_biquad_coeffs(500.0F, 90.0F, &synth->b0_1, &synth->a1_1, &synth->a2_1);
    update_biquad_coeffs(1500.0F, 120.0F, &synth->b0_2, &synth->a1_2, &synth->a2_2);
    return KIOLEC_OK;
}

size_t kiolec_synth_render(
    kiolec_synth_t *synth,
    int16_t *out_pcm,
    size_t max_samples
)
{
    if (synth == NULL || out_pcm == NULL || max_samples == 0U || synth->finished) {
        return 0U;
    }

    const float fs = (float)KIOLEC_SAMPLE_RATE_HZ;
    size_t written = 0U;
    while (written < max_samples && synth->current_syllable < synth->syllable_count) {
        const kiolec_syllable_t *syl = synth->syllables + synth->current_syllable;
        unsigned active = (unsigned)syl->ms * 16U;
        unsigned syl_total_samples = active + (unsigned)syl->pause * 16U;
        unsigned offset = synth->syllable_sample_pos;
        unsigned sub_offset = offset & 15U;
        unsigned chunk = 16U - sub_offset;
        if (chunk > syl_total_samples - offset) {
            chunk = syl_total_samples - offset;
        }
        if (chunk > max_samples - written) {
            chunk = (unsigned)(max_samples - written);
        }

        unsigned c = syl->cell;
        float t = ((float)(offset - sub_offset) + 8.0F) / (float)active;
        bool is_rest = offset >= active;
        bool vowel = (syl->flags & KIOLEC_SYL_VOWEL) != 0U;
        bool sign = (syl->flags & (KIOLEC_SYL_SIGN | KIOLEC_SYL_BREAK | KIOLEC_SYL_PAYLOAD)) != 0U;
        int id = -1;
        float w = 0.0F;

        if (syl->flags & KIOLEC_SYL_CONSONANT) {
            id = (int)c;
            w = 1.0F;
        }
        if (vowel && !is_rest) {
            bool end = t > 0.5F;
            id = embedded((uint8_t)c, end);
            if (id >= 0) {
                w = fmaxf(0.0F, 1.0F - (end ? 1.0F - t : t) * (float)syl->ms / (float)loci[id].ms);
            }
        }

        const tract_t *place = id >= 0 ? loci + id : NULL;
        int manner = place ? (int)place->manner : -1;
        const formant_preset_t *fp = &k_formants[syl->formant];
        float f1 = fp->f1_hz, f2 = fp->f2_hz;
        float gain = (syl->flags & KIOLEC_SYL_STRESS) ? 0.96F : 0.84F;
        float noise = 0.0F;
        float bend = 1.0F + 0.005F * (float)syl->bend + 0.0012F * (float)((int)((c * 19U) % 31U) - 15);

        if (vowel) {
            bend += 0.022F * (t - 0.5F);
            if (syl->flags & KIOLEC_SYL_END) {
                bend += 0.004F * (float)syl->bend * (t - 0.5F);
            }
        }
        if (sign) {
            gain = 0.085F;
            f1 = 280.0F + 2.0F * (float)c;
            f2 = 900.0F + 18.0F * (float)c;
            noise = 0.014F;
            bend += 0.001F * (float)((int)c - 32);
            if ((syl->flags & KIOLEC_SYL_BREAK) && offset >= 256U) {
                is_rest = true;
            }
        } else if (place) {
            f1 += w * ((float)place->f1 - f1);
            f2 += w * ((float)place->f2 - f2);
            float local = (syl->flags & KIOLEC_SYL_CONSONANT) ? t : 1.0F - w;
            float release = (syl->flags & KIOLEC_SYL_CODA) ? 0.65F : 0.29F;
            float burst = fmaxf(0.0F, 1.0F - fabsf(local - release) * 4.5F);
            float voice = 0.45F;
            switch (manner) {
            case STOP:
                voice = 0.075F;
                noise = 0.15F * burst;
                break;
            case BUZZ:
                voice = 0.37F;
                noise = 0.070F * burst;
                break;
            case HISS:
                voice = c == 41U ? 0.37F : 0.09F;
                noise = c == 37U ? 0.063F + 0.080F * burst : 0.083F;
                break;
            case DENTAL:
                voice = c == 38U ? 0.39F : 0.18F;
                noise = 0.084F;
                break;
            case NASAL:
                voice = 0.66F;
                break;
            case LIQUID:
                voice = 0.77F;
                break;
            case PALATAL:
                voice = 0.68F;
                noise = c == 31U ? 0.052F : 0.006F;
                break;
            case BREATH:
                voice = 0.24F;
                noise = 0.095F;
                break;
            default:
                break;
            }
            gain *= 1.0F - w * (1.0F - voice) * (0.62F + 0.38F * synth->edge);
            noise *= w;
            bend += 0.035F * w * ((syl->flags & KIOLEC_SYL_CODA) ? -1.0F : 1.0F);
        }
        if (is_rest) {
            gain = 0.0F;
            noise = 0.0F;
        }

        float target_f0 = synth->root_hz * k_pentatonic_ratios[syl->pitch_degree] * bend;
        f1 *= synth->tract;
        f2 *= synth->tract;
        float target_g2 = fp->g2_gain * synth->warmth_scale * (manner == NASAL ? 0.36F : 1.0F);

        if (!synth->initialized_voice) {
            synth->current_f0 = target_f0;
            synth->current_f1 = f1;
            synth->current_f2 = f2;
            synth->current_bw1 = fp->bw1_hz;
            synth->current_bw2 = fp->bw2_hz;
            synth->current_g2 = target_g2;
            synth->initialized_voice = true;
        }
        if (sub_offset == 0U) {
            update_biquad_coeffs(
                synth->current_f1,
                synth->current_bw1,
                &synth->b0_1,
                &synth->a1_1,
                &synth->a2_1
            );
            update_biquad_coeffs(
                synth->current_f2,
                synth->current_bw2,
                &synth->b0_2,
                &synth->a1_2,
                &synth->a2_2
            );
        }

        for (uint32_t n = 0U; n < chunk; ++n) {
            const uint32_t pos = synth->syllable_sample_pos + n;
            const uint32_t rem = syl_total_samples - pos;

            float target_env = gain;
            if (!is_rest) {
                synth->current_f0 += synth->pitch_alpha * (target_f0 - synth->current_f0);
                synth->current_f1 += 0.010F * (f1 - synth->current_f1);
                synth->current_f2 += 0.010F * (f2 - synth->current_f2);
                synth->current_bw1 += 0.006F * (fp->bw1_hz - synth->current_bw1);
                synth->current_bw2 += 0.006F * (fp->bw2_hz - synth->current_bw2);
                synth->current_g2 += 0.008F * (target_g2 - synth->current_g2);
            }
            const float alpha_env_up = synth->attack;
            const float alpha_env_down = 0.018F;
            const float env_alpha = (target_env > synth->current_env) ? alpha_env_up : alpha_env_down;
            synth->current_env += env_alpha * (target_env - synth->current_env);

            /* Delayed gentle vibrato (5.4 Hz, +/- 0.7% max after 90 ms = 1440 samples) */
            float vib_depth = 0.0F;
            if (!is_rest && pos > 1440U) {
                const float ramp = (float)(pos - 1440U) / 800.0F;
                vib_depth = 0.007F * (ramp > 1.0F ? 1.0F : ramp);
            }
            synth->vib_phase += 5.4F / fs;
            if (synth->vib_phase >= 1.0F) {
                synth->vib_phase -= 1.0F;
            }
            const float f_inst = (synth->current_f0 > 60.0F ? synth->current_f0 : 220.0F) *
                                 (1.0F + vib_depth * sinf(2.0F * KIOLEC_PI_F * synth->vib_phase));

            const float dt1 = f_inst / fs;
            const float dt2 = (f_inst * 1.0035F) / fs;
            synth->phase1 += dt1;
            if (synth->phase1 >= 1.0F) {
                synth->phase1 -= 1.0F;
            }
            synth->phase2 += dt2;
            if (synth->phase2 >= 1.0F) {
                synth->phase2 -= 1.0F;
            }

            /* Osc 1: Band-limited PolyBLEP sawtooth glottal harmonic comb */
            const float osc_saw = (2.0F * synth->phase1 - 1.0F) - polyblep(synth->phase1, dt1);
            /* Osc 2: Fundamental chest sine + detuned triangle chorus warmth */
            const float fund_sin = sinf(2.0F * KIOLEC_PI_F * synth->phase1);
            const float tri2 = 4.0F * fabsf(synth->phase2 - 0.5F) - 1.0F;
            const float osc_warm = fund_sin + 0.35F * tri2;

            float air = 0.0F;
            if (noise > 0.0F) {
                uint32_t z = synth->lfsr;
                z ^= z << 13U;
                z ^= z >> 17U;
                z ^= z << 5U;
                synth->lfsr = z;
                float white = (float)(z & 65535U) / 32768.0F - 1.0F;
                synth->low += 0.18F * (white - synth->low);
                synth->mid += 0.65F * (white - synth->mid);
                float color = synth->mid - synth->low;
                if (manner == HISS || id == 36) {
                    color = white - 0.85F * synth->mid;
                } else if (id == 33 || id == 16) {
                    color = 1.6F * synth->low;
                } else if (manner == BREATH) {
                    color = synth->mid;
                } else if (manner == DENTAL) {
                    color = white - synth->mid;
                }
                unsigned distance = pos < active - pos ? pos : active - pos;
                if ((syl->flags & KIOLEC_SYL_BREAK) && (pos < 256U) && (256U - pos < distance)) {
                    distance = 256U - pos;
                }
                air = noise * color * synth->edge * (distance < 64U ? (float)distance / 64.0F : 1.0F);
            }

            float excitation = 0.55F * osc_saw + 0.45F * osc_warm + air * 1.6F;
            /* Parallel resonant formant biquads (Direct Form II Transposed) */
            const float y1 = synth->b0_1 * excitation + synth->z1_1;
            synth->z1_1 = -synth->a1_1 * y1 + synth->z2_1;
            synth->z2_1 = -synth->b0_1 * excitation - synth->a2_1 * y1;

            const float y2 = synth->b0_2 * excitation + synth->z1_2;
            synth->z1_2 = -synth->a1_2 * y2 + synth->z2_2;
            synth->z2_2 = -synth->b0_2 * excitation - synth->a2_2 * y2;

            const float voiced_mix = synth->current_env * synth->gain_scale *
                                     (1.15F * y1 + synth->current_g2 * y2 + 0.20F * fund_sin) +
                                     synth->gain_scale * air;
            /* Smooth soft-clip saturation into [-1, 1] */
            const float clipped = (voiced_mix * 1.45F) / (1.0F + 0.45F * fabsf(voiced_mix * 1.45F));
            int32_t pcm = (int32_t)lroundf(clipped * 28000.0F);
            if (pcm > 32767) {
                pcm = 32767;
            }
            if (pcm < -32768) {
                pcm = -32768;
            }
            if (synth->current_syllable + 1U == synth->syllable_count && rem < 112U) {
                pcm = pcm * (int32_t)rem / 112;
            }
            out_pcm[written + n] = (int16_t)pcm;
        }

        written += chunk;
        synth->syllable_sample_pos += chunk;
        synth->total_samples_rendered += chunk;
        if (synth->syllable_sample_pos >= syl_total_samples) {
            synth->syllable_sample_pos = 0U;
            ++synth->current_syllable;
        }
    }

    if (synth->current_syllable >= synth->syllable_count) {
        synth->finished = true;
    }
    return written;
}
