/*
 * kiolec — Native C11 CLI Encoder, Decoder, Inspector & 16 kHz WAV Renderer
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Gregory Aster
 */

#include "kiolec.h"

#include <ctype.h>
#include <errno.h>
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    const char *id;
    const char *label;
    uint8_t root_midi_q2;
    uint8_t tempo_scale_q6;
    uint8_t warmth_tilt_q7;
    uint8_t tract_scale_q6;
} voice_preset_t;

static const voice_preset_t k_voices[] = {
    {"alto",      "Spec Alto (Bb3)",        88U,  64U, 64U, 64U},
    {"oliver",    "Oliver / C4",           100U,  46U, 70U, 64U},
    {"spec-alto", "Relaxed Alto (Bb3)",     88U,  46U, 64U, 64U},
    {"soprano",   "Chibi Soprano (E4)",    116U,  68U, 84U, 74U},
    {"baritone",  "Warm Baritone (D3)",     64U,  58U, 48U, 56U},
};

static const char *const k_note_names[12] = {
    "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B"
};

static const char *const k_formant_names[8] = {
    "/a/", "/e/", "/i/", "/o/", "/u/", "/@/", "/m/", "/n/"
};

static const voice_preset_t *find_voice(const char *name)
{
    if (name == NULL) return NULL;
    if (strcmp(name, "default") == 0 || strcmp(name, "alto-bb3") == 0) return &k_voices[0];
    if (strcmp(name, "oliver-c4") == 0 || strcmp(name, "puppycat") == 0) return &k_voices[1];
    for (size_t i = 0U; i < sizeof(k_voices) / sizeof(k_voices[0]); ++i) {
        if (strcmp(name, k_voices[i].id) == 0) return &k_voices[i];
    }
    return NULL;
}

static void format_pitch(uint8_t root_midi_q2, char *buf, size_t cap)
{
    const float midi_f = 36.0F + (float)root_midi_q2 * 0.25F;
    const int nearest = (int)lroundf(midi_f);
    const int cents = (int)lroundf((midi_f - (float)nearest) * 100.0F);
    const int note_idx = ((nearest % 12) + 12) % 12;
    const int octave = (nearest / 12) - 1;
    const float hz = kiolec_root_hz(root_midi_q2);
    if (cents == 0) {
        snprintf(buf, cap, "%s%d (MIDI %.2f, %.2f Hz)", k_note_names[note_idx], octave, (double)midi_f, (double)hz);
    } else {
        snprintf(buf, cap, "%s%d %+dc (MIDI %.2f, %.2f Hz)", k_note_names[note_idx], octave, cents, (double)midi_f, (double)hz);
    }
}

static void bytes_to_hex(const uint8_t *bytes, size_t len, char *out)
{
    static const char hex[] = "0123456789abcdef";
    for (size_t i = 0U; i < len; ++i) {
        out[i * 2U] = hex[(bytes[i] >> 4U) & 0x0FU];
        out[i * 2U + 1U] = hex[bytes[i] & 0x0FU];
    }
    out[len * 2U] = '\0';
}

static int hex_nibble(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static bool parse_hex_string(const char *str, uint8_t *out, size_t cap, size_t *out_len)
{
    if (str == NULL) return false;
    while (isspace((unsigned char)*str)) ++str;
    if (str[0] == '0' && (str[1] == 'x' || str[1] == 'X')) str += 2;

    size_t nibbles = 0U;
    uint8_t hi = 0U;
    size_t idx = 0U;
    for (const char *p = str; *p != '\0'; ++p) {
        if (isspace((unsigned char)*p)) continue;
        const int v = hex_nibble(*p);
        if (v < 0) return false;
        if ((nibbles & 1U) == 0U) {
            hi = (uint8_t)v;
        } else {
            if (idx >= cap) return false;
            out[idx++] = (uint8_t)((hi << 4U) | (uint8_t)v);
        }
        ++nibbles;
    }
    if (nibbles == 0U || (nibbles & 1U) != 0U) return false;
    *out_len = idx;
    return true;
}

static bool load_packet_input(const char *input, uint8_t *out_pkt, size_t cap, size_t *out_len)
{
    /* 1. Try existing file on disk */
    FILE *fp = fopen(input, "rb");
    if (fp != NULL) {
        uint8_t raw[4096];
        const size_t n = fread(raw, 1U, sizeof(raw) - 1U, fp);
        const bool eof = feof(fp) != 0;
        fclose(fp);
        if (!eof || n == 0U) return false;
        if (n >= KIOLEC_HEADER_BYTES && raw[0] == 'K' && raw[1] == 'L' && raw[2] == 'C' && raw[3] == '2') {
            if (n > cap) return false;
            memcpy(out_pkt, raw, n);
            *out_len = n;
            return true;
        }
        raw[n] = '\0';
        size_t trimmed = n;
        while (trimmed > 0U && isspace(raw[trimmed - 1U])) {
            raw[--trimmed] = '\0';
        }
        if (parse_hex_string((const char *)raw, out_pkt, cap, out_len)) return true;
        if (kiolec_base64_decode((const char *)raw, trimmed, out_pkt, cap, out_len) == KIOLEC_OK) return true;
        return false;
    }

    /* 2. Try hex string */
    if (parse_hex_string(input, out_pkt, cap, out_len)) {
        if (*out_len >= 4U && out_pkt[0] == 'K' && out_pkt[1] == 'L' && out_pkt[2] == 'C' && out_pkt[3] == '2') {
            return true;
        }
    }

    /* 3. Try strict RFC 4648 base64 */
    if (kiolec_base64_decode(input, strlen(input), out_pkt, cap, out_len) == KIOLEC_OK) {
        return true;
    }

    /* 4. Fallback to hex even if magic is invalid so validator reports clean ERR_HEADER */
    return parse_hex_string(input, out_pkt, cap, out_len);
}

static void print_json_escaped(FILE *out, const char *s, size_t len)
{
    fputc('"', out);
    for (size_t i = 0U; i < len; ++i) {
        const uint8_t c = (uint8_t)s[i];
        switch (c) {
        case '"':  fputs("\\\"", out); break;
        case '\\': fputs("\\\\", out); break;
        case '\b': fputs("\\b", out); break;
        case '\f': fputs("\\f", out); break;
        case '\n': fputs("\\n", out); break;
        case '\r': fputs("\\r", out); break;
        case '\t': fputs("\\t", out); break;
        default:
            if (c < 0x20U) {
                fprintf(out, "\\u%04x", (unsigned)c);
            } else {
                fputc((int)c, out);
            }
            break;
        }
    }
    fputc('"', out);
}

static void format_cell_meaning(
    const uint8_t *packet,
    size_t packet_len,
    size_t idx,
    uint16_t cell_count,
    bool *io_shift,
    bool *io_caps,
    int *io_raw_rem,
    int *io_sym_rem,
    char *buf,
    size_t cap
)
{
    const uint8_t cell = kiolec_unpack_cell(packet, packet_len, idx);
    if (*io_sym_rem > 0) {
        *io_sym_rem = 0;
        const uint8_t ch = kiolec_sym_ascii_byte(cell);
        if (ch == '\t') snprintf(buf, cap, "SYM[\\t] (0x09)");
        else if (ch == '\r') snprintf(buf, cap, "SYM[\\r] (0x0D)");
        else if (ch >= 0x20U && ch <= 0x7EU) snprintf(buf, cap, "SYM['%c'] (0x%02X)", (char)ch, (unsigned)ch);
        else snprintf(buf, cap, "SYM[?%u]", (unsigned)cell);
        return;
    }
    if (*io_raw_rem > 0) {
        --(*io_raw_rem);
        snprintf(buf, cap, "RAW_6B (0x%02X)", (unsigned)cell);
        return;
    }
    if (*io_shift) {
        *io_shift = false;
        const char *tok = kiolec_cell_token(cell);
        snprintf(buf, cap, "'%c' (shifted)", (char)(tok[0] - 32));
        return;
    }
    if (cell == KIOLEC_CELL_SHIFT_UP) {
        *io_shift = true;
        snprintf(buf, cap, "<SHIFT_UP>");
        return;
    }
    if (cell == KIOLEC_CELL_CAPS_LK) {
        *io_caps = !(*io_caps);
        snprintf(buf, cap, *io_caps ? "<CAPS_ON>" : "<CAPS_OFF>");
        return;
    }
    if (cell == KIOLEC_CELL_SYM_ASC) {
        *io_caps = false;
        *io_sym_rem = 1;
        snprintf(buf, cap, "<SYM_ASC>");
        return;
    }
    if (cell == KIOLEC_CELL_UTF8_RAW) {
        *io_caps = false;
        if (idx + 1U < cell_count) {
            const uint8_t lead = kiolec_unpack_cell(packet, packet_len, idx + 1U);
            *io_raw_rem = lead < 48U ? 2 : lead < 56U ? 3 : lead < 60U ? 4 : 6;
        }
        snprintf(buf, cap, "<UTF8_RAW>");
        return;
    }
    if (cell >= 42U) {
        *io_caps = false;
    }
    const char *tok = kiolec_cell_token(cell);
    if (cell == 52U) {
        snprintf(buf, cap, "' ' (space)");
    } else if (cell == 59U) {
        snprintf(buf, cap, "'\\n' (newline)");
    } else if (*io_caps && cell < 42U && tok[1] == '\0') {
        snprintf(buf, cap, "'%c' (caps)", (char)(tok[0] - 32));
    } else {
        snprintf(buf, cap, "\"%s\"", tok);
    }
}

static void format_syl_flags(uint8_t flags, char *buf, size_t cap)
{
    buf[0] = '\0';
    const struct { uint8_t bit; const char *name; } map[] = {
        {KIOLEC_SYL_VOWEL, "VOW"},
        {KIOLEC_SYL_CONSONANT, "CON"},
        {KIOLEC_SYL_SIGN, "SGN"},
        {KIOLEC_SYL_BREAK, "BRK"},
        {KIOLEC_SYL_PAYLOAD, "PAY"},
        {KIOLEC_SYL_STRESS, "STR"},
        {KIOLEC_SYL_END, "END"},
        {KIOLEC_SYL_CODA, "COD"},
    };
    for (size_t i = 0U; i < sizeof(map) / sizeof(map[0]); ++i) {
        if (flags & map[i].bit) {
            if (buf[0] != '\0') strncat(buf, "|", cap - strlen(buf) - 1U);
            strncat(buf, map[i].name, cap - strlen(buf) - 1U);
        }
    }
    if (buf[0] == '\0') snprintf(buf, cap, "-");
}

static void print_packet_inspection(
    FILE *out,
    const uint8_t *packet,
    size_t packet_len,
    const char *decoded_text,
    size_t text_len,
    const kiolec_header_t *hdr,
    const kiolec_syllable_t *syls,
    uint32_t duration_ms,
    bool as_json
)
{
    char hex[KIOLEC_MAX_PACKET_BYTES * 2U + 1U];
    char b64[KIOLEC_MAX_BASE64_CHARS + 1U];
    size_t b64_len = 0U;
    bytes_to_hex(packet, packet_len, hex);
    kiolec_base64_encode(packet, packet_len, b64, sizeof(b64), &b64_len);

    const uint32_t pcm_samples = duration_ms * 16U;
    const uint32_t pcm_bytes = pcm_samples * 2U;
    const double ratio = packet_len > 0U ? (double)pcm_bytes / (double)packet_len : 0.0;
    const uint8_t preset_id = (uint8_t)(hdr->expressive_state >> 4U);
    const uint8_t valence_slot = (uint8_t)((hdr->expressive_state >> 2U) & 0x03U);
    const uint8_t arousal_slot = (uint8_t)(hdr->expressive_state & 0x03U);
    const bool affect_active = (hdr->flags & KIOLEC_FLAG_AFFECT_ACTIVE) != 0U;
    const bool inner_mode = (hdr->flags & KIOLEC_FLAG_INNER_MODE) != 0U;

    char pitch_desc[64];
    format_pitch(hdr->root_midi_q2, pitch_desc, sizeof(pitch_desc));

    if (as_json) {
        fprintf(out, "{\n");
        fprintf(out, "  \"text\": ");
        print_json_escaped(out, decoded_text, text_len);
        fprintf(out, ",\n");
        fprintf(out, "  \"packet_bytes\": %zu,\n", packet_len);
        fprintf(out, "  \"pcm_bytes\": %u,\n", pcm_bytes);
        fprintf(out, "  \"pcm_samples\": %u,\n", pcm_samples);
        fprintf(out, "  \"compression_ratio\": %.2f,\n", ratio);
        fprintf(out, "  \"duration_ms\": %u,\n", duration_ms);
        fprintf(out, "  \"hex\": \"%s\",\n", hex);
        fprintf(out, "  \"base64\": \"%s\",\n", b64);
        fprintf(out, "  \"header\": {\n");
        fprintf(out, "    \"magic\": \"KLC2\",\n");
        fprintf(out, "    \"version\": %u,\n", KIOLEC_VERSION);
        fprintf(out, "    \"flags\": %u,\n", (unsigned)hdr->flags);
        fprintf(out, "    \"affect_active\": %s,\n", affect_active ? "true" : "false");
        fprintf(out, "    \"inner_mode\": %s,\n", inner_mode ? "true" : "false");
        fprintf(out, "    \"root_midi_q2\": %u,\n", (unsigned)hdr->root_midi_q2);
        fprintf(out, "    \"root_hz\": %.2f,\n", (double)kiolec_root_hz(hdr->root_midi_q2));
        fprintf(out, "    \"root_pitch\": \"%s\",\n", pitch_desc);
        fprintf(out, "    \"tempo_scale_q6\": %u,\n", (unsigned)hdr->tempo_scale_q6);
        fprintf(out, "    \"tempo_multiplier\": %.4f,\n", (double)hdr->tempo_scale_q6 / 64.0);
        fprintf(out, "    \"warmth_tilt_q7\": %u,\n", (unsigned)hdr->warmth_tilt_q7);
        fprintf(out, "    \"cell_count\": %u,\n", (unsigned)hdr->cell_count);
        fprintf(out, "    \"expressive_state\": %u,\n", (unsigned)hdr->expressive_state);
        fprintf(out, "    \"face_preset\": \"%s\",\n", kiolec_preset_name(preset_id));
        fprintf(out, "    \"valence_slot\": %u,\n", (unsigned)valence_slot);
        fprintf(out, "    \"arousal_slot\": %u,\n", (unsigned)arousal_slot);
        fprintf(out, "    \"tract_scale_q6\": %u,\n", (unsigned)hdr->tract_scale_q6);
        fprintf(out, "    \"tract_multiplier\": %.4f\n", (double)hdr->tract_scale_q6 / 64.0);
        fprintf(out, "  },\n");
        fprintf(out, "  \"cells\": [\n");
        bool shift = false, caps = false;
        int raw_rem = 0, sym_rem = 0;
        for (size_t i = 0U; i < hdr->cell_count; ++i) {
            char meaning[64];
            format_cell_meaning(packet, packet_len, i, hdr->cell_count, &shift, &caps, &raw_rem, &sym_rem, meaning, sizeof(meaning));
            const kiolec_syllable_t *s = &syls[i];
            fprintf(
                out,
                "    {\"index\": %zu, \"cell\": %u, \"row\": %u, \"col\": %u, \"token\": ",
                i, (unsigned)s->cell, (unsigned)((s->cell >> 3U) & 7U), (unsigned)(s->cell & 7U)
            );
            print_json_escaped(out, meaning, strlen(meaning));
            fprintf(
                out,
                ", \"pitch_degree\": %u, \"formant\": %u, \"flags\": %u, \"ms\": %u, \"bend\": %d, \"pause\": %u}%s\n",
                (unsigned)s->pitch_degree, (unsigned)s->formant, (unsigned)s->flags,
                (unsigned)s->ms, (int)s->bend, (unsigned)s->pause,
                (i + 1U < hdr->cell_count) ? "," : ""
            );
        }
        fprintf(out, "  ]\n}\n");
        return;
    }

    fprintf(out, "KLC2 Packet Inspection\n");
    fprintf(out, "======================\n");
    fprintf(out, "Decoded UTF-8 : \"%.*s\" (%zu B)\n", (int)text_len, decoded_text, text_len);
    fprintf(out, "Wire Size     : %zu B KLC2 vs %u B 16 kHz PCM", packet_len, pcm_bytes);
    if (pcm_bytes > 0U) {
        fprintf(out, " (%.1fx smaller)\n", ratio);
    } else {
        fprintf(out, "\n");
    }
    fprintf(out, "Duration      : %u ms (%.2f s, %u samples @ 16 kHz)\n",
            duration_ms, (double)duration_ms / 1000.0, pcm_samples);
    fprintf(out, "Hex           : %s\n", hex);
    fprintf(out, "Base64        : %s\n\n", b64);

    fprintf(out, "12-Byte Wire Header\n");
    fprintf(out, "-------------------\n");
    fprintf(out, "  [0..3]  magic            : \"KLC2\" (4B 4C 43 32)\n");
    fprintf(out, "  [4]     version_flags    : 0x%02X (v%u, affect_active=%d, inner_mode=%d)\n",
            (unsigned)packet[4], (unsigned)(packet[4] >> 4U), affect_active ? 1 : 0, inner_mode ? 1 : 0);
    fprintf(out, "  [5]     root_midi_q2     : %u -> %s\n", (unsigned)hdr->root_midi_q2, pitch_desc);
    fprintf(out, "  [6]     tempo_scale_q6   : %u -> %.2fx\n",
            (unsigned)hdr->tempo_scale_q6, (double)hdr->tempo_scale_q6 / 64.0);
    fprintf(out, "  [7]     warmth_tilt_q7   : %u -> %.1f%% F2 tilt\n",
            (unsigned)hdr->warmth_tilt_q7, ((double)hdr->warmth_tilt_q7 / 128.0) * 100.0);
    fprintf(out, "  [8..9]  cell_count       : %u cells (%zu packed payload bytes)\n",
            (unsigned)hdr->cell_count, packet_len - KIOLEC_HEADER_BYTES);
    fprintf(out, "  [10]    expressive_state : 0x%02X (face=%s [%u], valence_slot=%u, arousal_slot=%u)\n",
            (unsigned)hdr->expressive_state, kiolec_preset_name(preset_id),
            (unsigned)preset_id, (unsigned)valence_slot, (unsigned)arousal_slot);
    fprintf(out, "  [11]    tract_scale_q6   : %u -> %.2fx vocal tract scale\n",
            (unsigned)hdr->tract_scale_q6, (double)hdr->tract_scale_q6 / 64.0);

    if (hdr->cell_count > 0U) {
        fprintf(out, "\n6-Bit Cell & Coalesced Syllable Table\n");
        fprintf(out, "-------------------------------------\n");
        fprintf(out, "  Idx  Cell  R:C  Token / Escape      Deg  Formant  Dur+Pause   Bend  Flags\n");
        bool shift = false, caps = false;
        int raw_rem = 0, sym_rem = 0;
        for (size_t i = 0U; i < hdr->cell_count; ++i) {
            char meaning[64];
            char flag_str[48];
            format_cell_meaning(packet, packet_len, i, hdr->cell_count, &shift, &caps, &raw_rem, &sym_rem, meaning, sizeof(meaning));
            const kiolec_syllable_t *s = &syls[i];
            format_syl_flags(s->flags, flag_str, sizeof(flag_str));
            fprintf(
                out,
                "  %3zu  %4u  %u:%u  %-18s  P%-2u  %-7s  %4u+%3ums  %+4d  %s\n",
                i,
                (unsigned)s->cell,
                (unsigned)((s->cell >> 3U) & 7U),
                (unsigned)(s->cell & 7U),
                meaning,
                (unsigned)s->pitch_degree,
                k_formant_names[s->formant & 7U],
                (unsigned)s->ms,
                (unsigned)s->pause,
                (int)s->bend,
                flag_str
            );
        }
    }
}

static bool write_wav_16k_mono(FILE *fp, const int16_t *samples, size_t sample_count)
{
    const uint32_t data_bytes = (uint32_t)(sample_count * 2U);
    const uint32_t riff_bytes = 36U + data_bytes;
    const uint32_t sample_rate = KIOLEC_SAMPLE_RATE_HZ;
    const uint32_t byte_rate = sample_rate * 2U;
    uint8_t hdr[44] = {
        'R', 'I', 'F', 'F',
        (uint8_t)(riff_bytes & 0xFFU), (uint8_t)((riff_bytes >> 8U) & 0xFFU),
        (uint8_t)((riff_bytes >> 16U) & 0xFFU), (uint8_t)((riff_bytes >> 24U) & 0xFFU),
        'W', 'A', 'V', 'E',
        'f', 'm', 't', ' ',
        16U, 0U, 0U, 0U,
        1U, 0U, /* PCM */
        1U, 0U, /* Mono */
        (uint8_t)(sample_rate & 0xFFU), (uint8_t)((sample_rate >> 8U) & 0xFFU),
        (uint8_t)((sample_rate >> 16U) & 0xFFU), (uint8_t)((sample_rate >> 24U) & 0xFFU),
        (uint8_t)(byte_rate & 0xFFU), (uint8_t)((byte_rate >> 8U) & 0xFFU),
        (uint8_t)((byte_rate >> 16U) & 0xFFU), (uint8_t)((byte_rate >> 24U) & 0xFFU),
        2U, 0U,  /* block align */
        16U, 0U, /* bits per sample */
        'd', 'a', 't', 'a',
        (uint8_t)(data_bytes & 0xFFU), (uint8_t)((data_bytes >> 8U) & 0xFFU),
        (uint8_t)((data_bytes >> 16U) & 0xFFU), (uint8_t)((data_bytes >> 24U) & 0xFFU),
    };
    if (fwrite(hdr, 1U, sizeof(hdr), fp) != sizeof(hdr)) return false;
    for (size_t i = 0U; i < sample_count; ++i) {
        const uint16_t u = (uint16_t)samples[i];
        const uint8_t le[2] = {(uint8_t)(u & 0xFFU), (uint8_t)((u >> 8U) & 0xFFU)};
        if (fwrite(le, 1U, 2U, fp) != 2U) return false;
    }
    return true;
}

static void print_usage(FILE *out)
{
    fprintf(out,
        "kiolec — KLC2 Bijective 6-Bit Melodic-Formant Codec & Synthesizer\n\n"
        "Usage:\n"
        "  kiolec encode <text> [options]\n"
        "  kiolec render <text> [options] -o <out.wav>\n"
        "  kiolec render (--hex <HEX> | --base64 <B64> | --in <file.klc>) [--face <expr>] -o <out.wav>\n"
        "  kiolec decode <HEX | base64 | file.klc> [--json]\n\n"
        "Options:\n"
        "  --voice <name>       Voice preset: alto (default), oliver, spec-alto, soprano, baritone\n"
        "  --face <expr>        Expression: auto, neutral, happy, angry, curious, sleepy,\n"
        "                       confused, affectionate, focused (alias: thinking), inner\n"
        "  --inner              Enable inner-murmur flag & prosody shift (-1 st, 0.875x tempo, 0.75x warmth)\n"
        "  --pitch-q2 <0..160>  Root pitch in quarter-semitones above C2 (88 = Bb3, 100 = C4)\n"
        "  --tempo-q6 <32..128> Tempo scale in Q6 (64 = 1.00x)\n"
        "  --warmth-q7 <0..128> Formant F2 brightness tilt in Q7 (64 = nominal)\n"
        "  --tract-q6 <51..80>  Vocal tract personality scale in Q6 (64 = 1.00x)\n"
        "  --tract <0.80..1.25> Vocal tract scale as float multiplier\n"
        "  --valence <-1..1>    Affect valence scalar (activates affect_active flag)\n"
        "  --arousal <0..1>     Affect arousal scalar (activates affect_active flag)\n"
        "  --hex                Format output as lowercase hex\n"
        "  --base64             Format output as RFC 4648 base64\n"
        "  -q, --quiet          Print only the raw hex/base64 token (for shell pipelines)\n"
        "  --json               Emit structured JSON inspection output\n"
        "  -o, --out <path>     Write binary .klc (encode) or 16 kHz mono .wav (render)\n"
        "  -h, --help           Show this help message\n"
    );
}

static int clamp_int(int v, int lo, int hi)
{
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

typedef struct {
    kiolec_header_t hdr;
    const char *text;
    const char *out_path;
    const char *in_hex;
    const char *in_b64;
    const char *in_file;
    const char *live_face;
    bool want_hex;
    bool want_b64;
    bool quiet;
    bool as_json;
} cli_opts_t;

static bool parse_encode_or_render_args(int argc, char **argv, bool is_render, cli_opts_t *opts)
{
    memset(opts, 0, sizeof(*opts));
    opts->hdr = kiolec_default_header();

    bool inner_mode = false;
    bool explicit_pitch = false, explicit_tempo = false, explicit_warmth = false;
    bool has_affect = false;
    double valence = 0.0, arousal = 0.35;
    kiolec_preset_t face = KIOLEC_AUTO;

    for (int i = 2; i < argc; ++i) {
        const char *arg = argv[i];
        if (strcmp(arg, "-h") == 0 || strcmp(arg, "--help") == 0) {
            print_usage(stdout);
            exit(0);
        } else if (strcmp(arg, "--hex") == 0) {
            if (is_render && i + 1 < argc) {
                opts->in_hex = argv[++i];
            } else {
                opts->want_hex = true;
            }
        } else if (strcmp(arg, "--base64") == 0) {
            if (is_render && i + 1 < argc) {
                opts->in_b64 = argv[++i];
            } else {
                opts->want_b64 = true;
            }
        } else if ((strcmp(arg, "-i") == 0 || strcmp(arg, "--in") == 0) && i + 1 < argc) {
            opts->in_file = argv[++i];
        } else if ((strcmp(arg, "-o") == 0 || strcmp(arg, "--out") == 0) && i + 1 < argc) {
            opts->out_path = argv[++i];
        } else if (strcmp(arg, "-q") == 0 || strcmp(arg, "--quiet") == 0) {
            opts->quiet = true;
        } else if (strcmp(arg, "--json") == 0) {
            opts->as_json = true;
        } else if (strcmp(arg, "--inner") == 0) {
            inner_mode = true;
        } else if (strcmp(arg, "--voice") == 0 && i + 1 < argc) {
            const char *vname = argv[++i];
            const voice_preset_t *vp = find_voice(vname);
            if (!vp) {
                fprintf(stderr, "error: unknown voice preset '%s'\n", vname);
                return false;
            }
            if (!explicit_pitch) opts->hdr.root_midi_q2 = vp->root_midi_q2;
            if (!explicit_tempo) opts->hdr.tempo_scale_q6 = vp->tempo_scale_q6;
            if (!explicit_warmth) opts->hdr.warmth_tilt_q7 = vp->warmth_tilt_q7;
            opts->hdr.tract_scale_q6 = vp->tract_scale_q6;
        } else if (strcmp(arg, "--face") == 0 && i + 1 < argc) {
            const char *fname = argv[++i];
            opts->live_face = fname;
            if (strcmp(fname, "inner") == 0 || strcmp(fname, "murmur") == 0 || strcmp(fname, "inner_murmur") == 0) {
                inner_mode = true;
                face = KIOLEC_FOCUSED;
            } else if (!kiolec_preset_parse(fname, &face)) {
                fprintf(stderr, "error: unknown face preset '%s'\n", fname);
                return false;
            }
        } else if (strcmp(arg, "--pitch-q2") == 0 && i + 1 < argc) {
            const int v = atoi(argv[++i]);
            if (v < 0 || v > (int)KIOLEC_MAX_ROOT_MIDI_Q2) {
                fprintf(stderr, "error: --pitch-q2 must be in 0..160\n");
                return false;
            }
            opts->hdr.root_midi_q2 = (uint8_t)v;
            explicit_pitch = true;
        } else if (strcmp(arg, "--tempo-q6") == 0 && i + 1 < argc) {
            const int v = atoi(argv[++i]);
            if (v < (int)KIOLEC_MIN_TEMPO_Q6 || v > (int)KIOLEC_MAX_TEMPO_Q6) {
                fprintf(stderr, "error: --tempo-q6 must be in 32..128\n");
                return false;
            }
            opts->hdr.tempo_scale_q6 = (uint8_t)v;
            explicit_tempo = true;
        } else if (strcmp(arg, "--warmth-q7") == 0 && i + 1 < argc) {
            const int v = atoi(argv[++i]);
            if (v < 0 || v > (int)KIOLEC_MAX_WARMTH_Q7) {
                fprintf(stderr, "error: --warmth-q7 must be in 0..128\n");
                return false;
            }
            opts->hdr.warmth_tilt_q7 = (uint8_t)v;
            explicit_warmth = true;
        } else if (strcmp(arg, "--tract-q6") == 0 && i + 1 < argc) {
            const int v = atoi(argv[++i]);
            if (v < (int)KIOLEC_MIN_TRACT_Q6 || v > (int)KIOLEC_MAX_TRACT_Q6) {
                fprintf(stderr, "error: --tract-q6 must be in 51..80\n");
                return false;
            }
            opts->hdr.tract_scale_q6 = (uint8_t)v;
        } else if (strcmp(arg, "--tract") == 0 && i + 1 < argc) {
            const double scale = atof(argv[++i]);
            const int q6 = (int)lround(scale * 64.0);
            if (q6 < (int)KIOLEC_MIN_TRACT_Q6 || q6 > (int)KIOLEC_MAX_TRACT_Q6) {
                fprintf(stderr, "error: --tract must be in 0.80..1.25 (Q6 51..80)\n");
                return false;
            }
            opts->hdr.tract_scale_q6 = (uint8_t)q6;
        } else if (strcmp(arg, "--valence") == 0 && i + 1 < argc) {
            valence = atof(argv[++i]);
            if (valence < -1.0) valence = -1.0;
            if (valence > 1.0) valence = 1.0;
            has_affect = true;
        } else if (strcmp(arg, "--arousal") == 0 && i + 1 < argc) {
            arousal = atof(argv[++i]);
            if (arousal < 0.0) arousal = 0.0;
            if (arousal > 1.0) arousal = 1.0;
            has_affect = true;
        } else if (arg[0] == '-' && arg[1] != '\0') {
            fprintf(stderr, "error: unrecognized option '%s'\n", arg);
            return false;
        } else if (opts->text == NULL) {
            opts->text = arg;
        } else {
            fprintf(stderr, "error: unexpected positional argument '%s'\n", arg);
            return false;
        }
    }

    uint8_t expr = (uint8_t)((uint8_t)face << 4U);
    if (has_affect) {
        opts->hdr.flags |= KIOLEC_FLAG_AFFECT_ACTIVE;
        const int v_slot = clamp_int((int)lround((valence + 1.0) * 1.5), 0, 3);
        const int a_slot = clamp_int((int)lround(arousal * 3.0), 0, 3);
        expr |= (uint8_t)((v_slot << 2) | a_slot);
        if (!explicit_pitch) {
            opts->hdr.root_midi_q2 = (uint8_t)clamp_int(
                (int)lround((double)opts->hdr.root_midi_q2 + valence * 4.0 + (arousal - 0.35) * 4.0),
                0, (int)KIOLEC_MAX_ROOT_MIDI_Q2
            );
        }
        if (!explicit_tempo) {
            opts->hdr.tempo_scale_q6 = (uint8_t)clamp_int(
                (int)lround((double)opts->hdr.tempo_scale_q6 + (arousal - 0.35) * 12.0),
                (int)KIOLEC_MIN_TEMPO_Q6, (int)KIOLEC_MAX_TEMPO_Q6
            );
        }
        if (!explicit_warmth) {
            opts->hdr.warmth_tilt_q7 = (uint8_t)clamp_int(
                (int)lround((double)opts->hdr.warmth_tilt_q7 + valence * 12.0),
                0, (int)KIOLEC_MAX_WARMTH_Q7
            );
        }
    }
    opts->hdr.expressive_state = expr;

    if (inner_mode) {
        opts->hdr.flags |= KIOLEC_FLAG_INNER_MODE;
        if (!explicit_pitch) {
            opts->hdr.root_midi_q2 = (uint8_t)clamp_int((int)opts->hdr.root_midi_q2 - 4, 0, (int)KIOLEC_MAX_ROOT_MIDI_Q2);
        }
        if (!explicit_tempo) {
            opts->hdr.tempo_scale_q6 = (uint8_t)clamp_int(
                (int)lround((double)opts->hdr.tempo_scale_q6 * 0.875),
                (int)KIOLEC_MIN_TEMPO_Q6, (int)KIOLEC_MAX_TEMPO_Q6
            );
        }
        if (!explicit_warmth) {
            opts->hdr.warmth_tilt_q7 = (uint8_t)clamp_int(
                (int)lround((double)opts->hdr.warmth_tilt_q7 * 0.75),
                0, (int)KIOLEC_MAX_WARMTH_Q7
            );
        }
    }
    return true;
}

static int cmd_encode(int argc, char **argv)
{
    cli_opts_t opts;
    if (!parse_encode_or_render_args(argc, argv, false, &opts)) return 2;
    if (opts.text == NULL) {
        fprintf(stderr, "error: missing text to encode\n");
        return 2;
    }

    uint8_t packet[KIOLEC_MAX_PACKET_BYTES];
    size_t packet_len = 0U;
    const size_t text_len = strlen(opts.text);
    const kiolec_result_t res = kiolec_encode(opts.text, text_len, &opts.hdr, packet, sizeof(packet), &packet_len);
    if (res != KIOLEC_OK) {
        fprintf(stderr, "error: kiolec_encode failed (%s)\n", kiolec_result_str(res));
        return 1;
    }

    if (opts.out_path != NULL) {
        FILE *fp = fopen(opts.out_path, "wb");
        if (!fp || fwrite(packet, 1U, packet_len, fp) != packet_len) {
            fprintf(stderr, "error: failed to write '%s': %s\n", opts.out_path, strerror(errno));
            if (fp) fclose(fp);
            return 1;
        }
        fclose(fp);
    }

    if (opts.quiet) {
        if (opts.want_b64 && !opts.want_hex) {
            char b64[KIOLEC_MAX_BASE64_CHARS + 1U];
            size_t b64_len = 0U;
            kiolec_base64_encode(packet, packet_len, b64, sizeof(b64), &b64_len);
            puts(b64);
        } else {
            char hex[KIOLEC_MAX_PACKET_BYTES * 2U + 1U];
            bytes_to_hex(packet, packet_len, hex);
            puts(hex);
        }
        return 0;
    }

    kiolec_header_t decoded_hdr;
    char decoded[KIOLEC_MAX_CELLS * 3U + 16U];
    size_t decoded_len = 0U;
    kiolec_decode(packet, packet_len, decoded, sizeof(decoded), &decoded_len, &decoded_hdr);

    kiolec_syllable_t syls[KIOLEC_MAX_SYLLABLES];
    size_t syl_count = 0U;
    uint32_t duration_ms = 0U;
    kiolec_coalesce(packet, packet_len, syls, KIOLEC_MAX_SYLLABLES, &syl_count, &duration_ms);

    print_packet_inspection(stdout, packet, packet_len, decoded, decoded_len, &decoded_hdr, syls, duration_ms, opts.as_json);
    return 0;
}

static int cmd_decode(int argc, char **argv)
{
    const char *input = NULL;
    bool as_json = false;
    for (int i = 2; i < argc; ++i) {
        if (strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--help") == 0) {
            print_usage(stdout);
            return 0;
        } else if (strcmp(argv[i], "--json") == 0) {
            as_json = true;
        } else if (argv[i][0] == '-') {
            fprintf(stderr, "error: unrecognized option '%s'\n", argv[i]);
            return 2;
        } else if (input == NULL) {
            input = argv[i];
        } else {
            fprintf(stderr, "error: unexpected argument '%s'\n", argv[i]);
            return 2;
        }
    }
    if (input == NULL) {
        fprintf(stderr, "error: missing <HEX | base64 | file.klc> input\n");
        return 2;
    }

    uint8_t packet[KIOLEC_MAX_PACKET_BYTES + 16U];
    size_t packet_len = 0U;
    if (!load_packet_input(input, packet, sizeof(packet), &packet_len)) {
        fprintf(stderr, "error: unable to parse input as .klc file, hex string, or base64\n");
        return 1;
    }

    char decoded[KIOLEC_MAX_CELLS * 3U + 16U];
    size_t decoded_len = 0U;
    kiolec_header_t hdr;
    kiolec_result_t res = kiolec_decode(packet, packet_len, decoded, sizeof(decoded), &decoded_len, &hdr);
    if (res != KIOLEC_OK) {
        fprintf(stderr, "error: kiolec_decode failed (%s)\n", kiolec_result_str(res));
        return 1;
    }

    kiolec_syllable_t syls[KIOLEC_MAX_SYLLABLES];
    size_t syl_count = 0U;
    uint32_t duration_ms = 0U;
    kiolec_coalesce(packet, packet_len, syls, KIOLEC_MAX_SYLLABLES, &syl_count, &duration_ms);

    print_packet_inspection(stdout, packet, packet_len, decoded, decoded_len, &hdr, syls, duration_ms, as_json);
    return 0;
}

static int cmd_render(int argc, char **argv)
{
    cli_opts_t opts;
    if (!parse_encode_or_render_args(argc, argv, true, &opts)) return 2;
    if (opts.out_path == NULL) {
        fprintf(stderr, "error: render requires -o <out.wav>\n");
        return 2;
    }

    uint8_t packet[KIOLEC_MAX_PACKET_BYTES + 16U];
    size_t packet_len = 0U;

    if (opts.in_hex != NULL) {
        if (!parse_hex_string(opts.in_hex, packet, sizeof(packet), &packet_len)) {
            fprintf(stderr, "error: invalid --hex string\n");
            return 1;
        }
    } else if (opts.in_b64 != NULL) {
        if (kiolec_base64_decode(opts.in_b64, strlen(opts.in_b64), packet, sizeof(packet), &packet_len) != KIOLEC_OK) {
            fprintf(stderr, "error: invalid --base64 payload\n");
            return 1;
        }
    } else if (opts.in_file != NULL) {
        if (!load_packet_input(opts.in_file, packet, sizeof(packet), &packet_len)) {
            fprintf(stderr, "error: unable to load '%s'\n", opts.in_file);
            return 1;
        }
    } else if (opts.text != NULL) {
        const kiolec_result_t res = kiolec_encode(opts.text, strlen(opts.text), &opts.hdr, packet, KIOLEC_MAX_PACKET_BYTES, &packet_len);
        if (res != KIOLEC_OK) {
            fprintf(stderr, "error: kiolec_encode failed (%s)\n", kiolec_result_str(res));
            return 1;
        }
    } else {
        fprintf(stderr, "error: render requires <text>, --hex <HEX>, --base64 <B64>, or --in <file.klc>\n");
        return 2;
    }

    static kiolec_synth_t synth;
    const kiolec_result_t init_res = kiolec_synth_init(&synth, packet, packet_len);
    if (init_res != KIOLEC_OK) {
        fprintf(stderr, "error: kiolec_synth_init failed (%s)\n", kiolec_result_str(init_res));
        return 1;
    }
    if (opts.live_face != NULL) {
        kiolec_synth_face(&synth, opts.live_face);
    }

    uint32_t total_ms = 0U;
    for (uint16_t i = 0U; i < synth.syllable_count; ++i) {
        total_ms += (uint32_t)synth.syllables[i].ms + (uint32_t)synth.syllables[i].pause;
    }
    const size_t total_samples = (size_t)total_ms * 16U;
    int16_t *pcm = total_samples > 0U ? (int16_t *)malloc(total_samples * sizeof(int16_t)) : NULL;
    if (total_samples > 0U && pcm == NULL) {
        fprintf(stderr, "error: out of memory allocating %zu PCM samples\n", total_samples);
        return 1;
    }

    size_t rendered = 0U;
    while (!synth.finished && rendered < total_samples) {
        const size_t n = kiolec_synth_render(&synth, pcm + rendered, KIOLEC_BLOCK_SAMPLES);
        if (n == 0U) break;
        rendered += n;
    }

    const bool to_stdout = strcmp(opts.out_path, "-") == 0;
    FILE *fp = to_stdout ? stdout : fopen(opts.out_path, "wb");
    if (!fp || !write_wav_16k_mono(fp, pcm, rendered)) {
        fprintf(stderr, "error: failed to write WAV '%s': %s\n", opts.out_path, strerror(errno));
        if (fp && !to_stdout) fclose(fp);
        free(pcm);
        return 1;
    }
    if (!to_stdout) fclose(fp);
    free(pcm);

    if (!opts.quiet && !to_stdout) {
        const size_t pcm_bytes = rendered * 2U;
        const double ratio = packet_len > 0U ? (double)pcm_bytes / (double)packet_len : 0.0;
        printf("Rendered %s: %zu samples (%u ms @ 16 kHz mono) | %zu B KLC2 vs %zu B PCM (%.1fx smaller)\n",
               opts.out_path, rendered, total_ms, packet_len, pcm_bytes, ratio);
    }
    return 0;
}

int main(int argc, char **argv)
{
    if (argc < 2 || strcmp(argv[1], "-h") == 0 || strcmp(argv[1], "--help") == 0) {
        print_usage(argc < 2 ? stderr : stdout);
        return argc < 2 ? 2 : 0;
    }
    if (strcmp(argv[1], "encode") == 0) return cmd_encode(argc, argv);
    if (strcmp(argv[1], "decode") == 0) return cmd_decode(argc, argv);
    if (strcmp(argv[1], "render") == 0) return cmd_render(argc, argv);

    fprintf(stderr, "error: unknown subcommand '%s'\n\n", argv[1]);
    print_usage(stderr);
    return 2;
}
