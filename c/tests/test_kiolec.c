/*
 * KLC2 Reference C11 Unit, Golden-Vector, Collision & Streaming Invariance Tests
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Gregory Aster
 */

#include "kiolec.h"

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(expr)                                                                 \
    do {                                                                            \
        if (!(expr)) {                                                              \
            fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, #expr);       \
            abort();                                                                \
        }                                                                           \
    } while (0)

static void bytes_to_hex(const uint8_t *bytes, size_t len, char *out)
{
    static const char hex[] = "0123456789abcdef";
    for (size_t i = 0U; i < len; ++i) {
        out[i * 2U] = hex[(bytes[i] >> 4U) & 0x0FU];
        out[i * 2U + 1U] = hex[bytes[i] & 0x0FU];
    }
    out[len * 2U] = '\0';
}

static void assert_roundtrip(const char *text, size_t text_len, const kiolec_header_t *opts)
{
    uint8_t packet[KIOLEC_MAX_PACKET_BYTES];
    size_t packet_len = 0U;

    CHECK(kiolec_encode(text, text_len, opts, packet, sizeof(packet), &packet_len) == KIOLEC_OK);
    CHECK(packet_len >= KIOLEC_HEADER_BYTES);
    CHECK(packet_len <= KIOLEC_MAX_PACKET_BYTES);

    kiolec_header_t validated_hdr;
    CHECK(kiolec_validate(packet, packet_len, &validated_hdr) == KIOLEC_OK);

    char decoded[2048];
    size_t decoded_len = 0U;
    kiolec_header_t decoded_hdr;
    CHECK(kiolec_decode(packet, packet_len, decoded, sizeof(decoded), &decoded_len, &decoded_hdr) == KIOLEC_OK);
    CHECK(decoded_len == text_len);
    if (text_len > 0U) {
        CHECK(memcmp(decoded, text, text_len) == 0);
    }
    CHECK(decoded_hdr.cell_count == validated_hdr.cell_count);
    if (opts != NULL) {
        CHECK(decoded_hdr.flags == opts->flags);
        CHECK(decoded_hdr.root_midi_q2 == opts->root_midi_q2);
        CHECK(decoded_hdr.tempo_scale_q6 == opts->tempo_scale_q6);
        CHECK(decoded_hdr.warmth_tilt_q7 == opts->warmth_tilt_q7);
        CHECK(decoded_hdr.expressive_state == opts->expressive_state);
        CHECK(decoded_hdr.tract_scale_q6 == opts->tract_scale_q6);
    }
}

static void test_golden_vectors(void)
{
    typedef struct {
        const char *name;
        const char *text;
        kiolec_header_t hdr;
        const char *expected_hex;
        const char *expected_b64;
        size_t expected_bytes;
        uint16_t expected_cells;
        uint32_t expected_duration_ms;
        size_t expected_pcm_samples;
        int32_t expected_peak_abs;
    } golden_vec_t;

    static const golden_vec_t vectors[8] = {
        {
            "empty_string",
            "",
            {0U, 88U, 64U, 64U, 0U, 9U, 64U},
            "4b4c43322058404000000940",
            "S0xDMiBYQEAAAAlA",
            12U, 0U, 0U, 0U, 0
        },
        {
            "companion_greeting",
            "Hello, I'm Ainekio! How are you doing today?",
            {0U, 88U, 64U, 64U, 0U, 25U, 51U},
            "4b4c4332205840402a001933f1e04e383db4f02e46d3c00a060083e34f1e0d6d007745ccd1a0d2d146805f70",
            "S0xDMiBYQEAqABkz8eBOOD208C5G08AKBgCD408eDW0Ad0XM0aDS0UaAX3A=",
            44U, 42U, 2140U, 34240U, 12245
        },
        {
            "case_modes",
            "LoRA HTMLParser USA. DON'T",
            {0U, 88U, 64U, 64U, 0U, 41U, 80U},
            "4b4c43322058404020002950f0e0fd3c0d3d7a418e87d00f8c9d3d123035d3d6831f9f24",
            "S0xDMiBYQEAgAClQ8OD9PA09ekGOh9APjJ09EjA109aDH58k",
            36U, 32U, 1160U, 18560U, 12720
        },
        {
            "digits_and_units",
            "V2 has 12 servos at 50 Hz in 2026.",
            {0U, 88U, 64U, 64U, 0U, 57U, 62U},
            "4b4c4332205840402200393ef26b347808f4aecd232660e3d00934bead3c7a9d0ad2caacc350",
            "S0xDMiBYQEAiADk+8ms0eAj0rs0jJmDj0Ak0vq08ep0K0sqsw1A=",
            38U, 34U, 1380U, 22080U, 12958
        },
        {
            "sym_asc_full_28",
            "\t\r\"#$%&()*+/:;<=>@[\\]^_`{|}~-",
            {0U, 88U, 64U, 64U, 0U, 73U, 69U},
            "4b4c43322058404039004945f80f81f82f83f84f85f86f87f88f89f8af8bf8cf8df8ef8ff90f91f92f93f94f95f96f97f98f99f9af9be8",
            "S0xDMiBYQEA5AElF+A+B+C+D+E+F+G+H+I+J+K+L+M+N+O+P+Q+R+S+T+U+V+W+X+Y+Z+a+b6A==",
            55U, 57U, 640U, 10240U, 1155
        },
        {
            "utf8_multibyte_and_ctrl",
            "Caf\xC3\xA9 \xE2\x80\x94 na\xC3\xAFve\xE2\x80\xA6 \xF0\x9F\xA4\x96\x07",
            {0U, 88U, 64U, 64U, 0U, 89U, 67U},
            "4b4c43322058404027005943f1801bff0ea4d3fe28094d0703fc3af2607fe280a6d3ff09fa4960fc1c00",
            "S0xDMiBYQEAnAFlD8YAb/w6k0/4oCU0HA/w68mB/4oCm0/8J+klg/BwA",
            42U, 39U, 760U, 12160U, 11451
        },
        {
            "affect_modulated_bright",
            "Warm pentatonic voice.",
            {1U, 96U, 80U, 90U, 0U, 105U, 56U},
            "4b4c43322160505a15006938f1600f1b4859900507098d260c2601d4",
            "S0xDMiFgUFoVAGk48WAPG0hZkAUHCY0mDCYB1A==",
            28U, 21U, 940U, 15040U, 12893
        },
        {
            "inner_dialogue_mode",
            "Quietly thinking.",
            {2U, 84U, 56U, 48U, 0U, 121U, 71U},
            "4b4c4332225438300e007947f22102064397d0d2a04b50",
            "S0xDMiJUODAOAHlH8iECBkOX0NKgS1A=",
            23U, 14U, 1020U, 16320U, 8844
        },
    };

    static int16_t pcm_buf[64000];
    static kiolec_synth_t synth;

    for (size_t idx = 0U; idx < 8U; ++idx) {
        const golden_vec_t *v = &vectors[idx];
        uint8_t pkt[KIOLEC_MAX_PACKET_BYTES];
        size_t pkt_len = 0U;
        CHECK(kiolec_encode(v->text, strlen(v->text), &v->hdr, pkt, sizeof(pkt), &pkt_len) == KIOLEC_OK);
        CHECK(pkt_len == v->expected_bytes);

        char hex[KIOLEC_MAX_PACKET_BYTES * 2U + 1U];
        bytes_to_hex(pkt, pkt_len, hex);
        CHECK(strcmp(hex, v->expected_hex) == 0);

        char b64[KIOLEC_MAX_BASE64_CHARS + 1U];
        size_t b64_len = 0U;
        CHECK(kiolec_base64_encode(pkt, pkt_len, b64, sizeof(b64), &b64_len) == KIOLEC_OK);
        CHECK(strcmp(b64, v->expected_b64) == 0);

        char decoded[512];
        size_t decoded_len = 0U;
        kiolec_header_t dec_hdr;
        CHECK(kiolec_decode(pkt, pkt_len, decoded, sizeof(decoded), &decoded_len, &dec_hdr) == KIOLEC_OK);
        CHECK(decoded_len == strlen(v->text));
        CHECK(memcmp(decoded, v->text, decoded_len) == 0);
        CHECK(dec_hdr.cell_count == v->expected_cells);

        uint32_t dur_ms = 0U;
        CHECK(kiolec_duration_ms(pkt, pkt_len, &dur_ms) == KIOLEC_OK);
        CHECK(dur_ms == v->expected_duration_ms);

        CHECK(kiolec_synth_init(&synth, pkt, pkt_len) == KIOLEC_OK);
        size_t total_samples = 0U;
        while (!synth.finished) {
            const size_t n = kiolec_synth_render(&synth, pcm_buf + total_samples, 320U);
            if (n == 0U) break;
            total_samples += n;
        }
        CHECK(total_samples == v->expected_pcm_samples);

        int32_t peak = 0;
        for (size_t i = 0U; i < total_samples; ++i) {
            const int32_t a = pcm_buf[i] < 0 ? -(int32_t)pcm_buf[i] : (int32_t)pcm_buf[i];
            if (a > peak) peak = a;
        }
        CHECK(abs(peak - v->expected_peak_abs) <= 1);
    }
}

static void test_bijective_roundtrip_and_fuzz(void)
{
    assert_roundtrip("", 0U, NULL);
    assert_roundtrip("a", 1U, NULL);
    assert_roundtrip("the quick brown fox jumps over the lazy dog.", 44U, NULL);
    assert_roundtrip("Hey there! Testing KLC2 open-source standalone build.", 53U, NULL);
    assert_roundtrip("LoRA HTMLParser USA. DON'T A1B2C3!", 34U, NULL);

    /* Test all 128 single-byte ASCII characters individually (0x00..0x7F, including NUL!) */
    for (unsigned ch = 0U; ch <= 0x7FU; ++ch) {
        char buf[1] = {(char)ch};
        assert_roundtrip(buf, 1U, NULL);
    }

    /* Deterministic PRNG fuzz across 500 mixed ASCII + UTF-8 strings: zero collisions */
    uint32_t rng = 0x4B4C4332U;
    for (unsigned iter = 0U; iter < 500U; ++iter) {
        char buf[192];
        size_t pos = 0U;
        const size_t target_items = (iter % 48U) + 1U;
        for (size_t k = 0U; k < target_items && pos + 5U < sizeof(buf); ++k) {
            rng ^= rng << 13U;
            rng ^= rng >> 17U;
            rng ^= rng << 5U;
            const unsigned mode = rng % 10U;
            if (mode < 7U) {
                buf[pos++] = (char)(0x20U + ((rng >> 8U) % 95U));
            } else if (mode == 7U) {
                /* 2-byte UTF-8: U+00A1..U+02FF */
                const uint32_t cp = 0xA1U + ((rng >> 8U) % 0x150U);
                buf[pos++] = (char)(0xC0U | (cp >> 6U));
                buf[pos++] = (char)(0x80U | (cp & 0x3FU));
            } else if (mode == 8U) {
                /* 3-byte UTF-8: U+2010..U+266F */
                const uint32_t cp = 0x2010U + ((rng >> 8U) % 0x650U);
                buf[pos++] = (char)(0xE0U | (cp >> 12U));
                buf[pos++] = (char)(0x80U | ((cp >> 6U) & 0x3FU));
                buf[pos++] = (char)(0x80U | (cp & 0x3FU));
            } else {
                /* 4-byte UTF-8: U+1F600..U+1F64F */
                const uint32_t cp = 0x1F600U + ((rng >> 8U) % 0x4FU);
                buf[pos++] = (char)(0xF0U | (cp >> 18U));
                buf[pos++] = (char)(0x80U | ((cp >> 12U) & 0x3FU));
                buf[pos++] = (char)(0x80U | ((cp >> 6U) & 0x3FU));
                buf[pos++] = (char)(0x80U | (cp & 0x3FU));
            }
        }
        assert_roundtrip(buf, pos, NULL);
    }
}

static void test_validation_rejects_corrupt_packets(void)
{
    uint8_t packet[KIOLEC_MAX_PACKET_BYTES];
    size_t packet_len = 0U;
    CHECK(kiolec_encode("Hello", 5U, NULL, packet, sizeof(packet), &packet_len) == KIOLEC_OK);

    uint8_t bad[64];
    /* Bad magic */
    memcpy(bad, packet, packet_len);
    bad[3] = '1';
    CHECK(kiolec_validate(bad, packet_len, NULL) == KIOLEC_ERR_HEADER);

    /* Unknown header flag bit */
    memcpy(bad, packet, packet_len);
    bad[4] = (uint8_t)((2U << 4U) | 0x04U);
    CHECK(kiolec_validate(bad, packet_len, NULL) == KIOLEC_ERR_HEADER);

    /* Out-of-range tempo & tract */
    memcpy(bad, packet, packet_len);
    bad[6] = 16U;
    CHECK(kiolec_validate(bad, packet_len, NULL) == KIOLEC_ERR_HEADER);
    memcpy(bad, packet, packet_len);
    bad[11] = 99U;
    CHECK(kiolec_validate(bad, packet_len, NULL) == KIOLEC_ERR_HEADER);

    /* Non-zero tail padding bit on 1-cell packet */
    size_t one_len = 0U;
    CHECK(kiolec_encode("a", 1U, NULL, bad, sizeof(bad), &one_len) == KIOLEC_OK);
    CHECK(one_len == 13U);
    bad[12] |= 0x01U;
    CHECK(kiolec_validate(bad, one_len, NULL) == KIOLEC_ERR_CORRUPT);

    /* Dangling SHIFT_UP */
    const uint8_t dangling_shift[13] = {'K', 'L', 'C', '2', 0x20U, 88U, 64U, 64U, 1U, 0U, 0U, 64U, 0xF0U};
    CHECK(kiolec_validate(dangling_shift, sizeof(dangling_shift), NULL) == KIOLEC_ERR_CORRUPT);

    /* Out-of-range SYM_ASC index 28 */
    const uint8_t bad_sym[14] = {'K', 'L', 'C', '2', 0x20U, 88U, 64U, 64U, 2U, 0U, 0U, 64U, 0xF9U, 0xC0U};
    CHECK(kiolec_validate(bad_sym, sizeof(bad_sym), NULL) == KIOLEC_ERR_CORRUPT);

    /* Invalid overlong UTF-8 input rejected at encode time */
    const char bad_utf8[] = {'\xC0', '\xAF', '\0'};
    CHECK(kiolec_encode(bad_utf8, 2U, NULL, packet, sizeof(packet), &packet_len) == KIOLEC_ERR_UTF8);

    /* Non-canonical base64 padding bits rejected */
    uint8_t roundtrip[64];
    size_t roundtrip_len = 0U;
    CHECK(kiolec_base64_decode("S0xDMiBYQEAAAAl=", 16U, roundtrip, sizeof(roundtrip), &roundtrip_len) == KIOLEC_ERR_CORRUPT);
}

static void test_streaming_chunk_invariance_and_face_modulation(void)
{
    uint8_t pkt_auto[KIOLEC_MAX_PACKET_BYTES];
    uint8_t pkt_happy[KIOLEC_MAX_PACKET_BYTES];
    size_t len_auto = 0U, len_happy = 0U;

    kiolec_header_t hdr_auto = kiolec_default_header();
    kiolec_header_t hdr_happy = kiolec_default_header();
    hdr_happy.expressive_state = (uint8_t)(KIOLEC_HAPPY << 4U);

    const char *phrase = "Hey there! Nice to meet you.";
    CHECK(kiolec_encode(phrase, strlen(phrase), &hdr_auto, pkt_auto, sizeof(pkt_auto), &len_auto) == KIOLEC_OK);
    CHECK(kiolec_encode(phrase, strlen(phrase), &hdr_happy, pkt_happy, sizeof(pkt_happy), &len_happy) == KIOLEC_OK);

    static int16_t pcm_320[48000];
    static int16_t pcm_73[48000];
    static int16_t pcm_1[48000];
    static kiolec_synth_t s320, s73, s1;

    CHECK(kiolec_synth_init(&s320, pkt_auto, len_auto) == KIOLEC_OK);
    size_t n320 = 0U;
    while (!s320.finished) {
        n320 += kiolec_synth_render(&s320, pcm_320 + n320, 320U);
    }

    CHECK(kiolec_synth_init(&s73, pkt_auto, len_auto) == KIOLEC_OK);
    size_t n73 = 0U;
    while (!s73.finished) {
        n73 += kiolec_synth_render(&s73, pcm_73 + n73, 73U);
    }

    CHECK(kiolec_synth_init(&s1, pkt_auto, len_auto) == KIOLEC_OK);
    size_t n1 = 0U;
    while (!s1.finished) {
        n1 += kiolec_synth_render(&s1, pcm_1 + n1, 1U);
    }

    CHECK(n320 > 0U && n320 == n73 && n320 == n1);
    CHECK(memcmp(pcm_320, pcm_73, n320 * sizeof(int16_t)) == 0);
    CHECK(memcmp(pcm_320, pcm_1, n320 * sizeof(int16_t)) == 0);

    /* Auto packet with receiver face "talk_happy" matches packet explicitly encoded as HAPPY */
    static int16_t pcm_auto_happy[48000];
    static int16_t pcm_explicit_happy[48000];
    CHECK(kiolec_synth_init(&s320, pkt_auto, len_auto) == KIOLEC_OK);
    kiolec_synth_face(&s320, "talk_happy");
    size_t na = kiolec_synth_render(&s320, pcm_auto_happy, 48000U);

    CHECK(kiolec_synth_init(&s73, pkt_happy, len_happy) == KIOLEC_OK);
    kiolec_synth_face(&s73, "angry"); /* Must stay pinned to HAPPY! */
    size_t nh = kiolec_synth_render(&s73, pcm_explicit_happy, 48000U);

    CHECK(na == nh);
    CHECK(memcmp(pcm_auto_happy, pcm_explicit_happy, na * sizeof(int16_t)) == 0);
    CHECK(na != n320 || memcmp(pcm_auto_happy, pcm_320, na * sizeof(int16_t)) != 0);
}

int main(void)
{
    test_golden_vectors();
    test_bijective_roundtrip_and_fuzz();
    test_validation_rejects_corrupt_packets();
    test_streaming_chunk_invariance_and_face_modulation();
    puts("kiolec C11 test suite passed (8 golden vectors + 500 fuzz cases + corruption & chunk invariance)");
    return 0;
}
