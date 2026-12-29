"""Kiolec ("KLC2") — Zero-dependency Python ctypes binding around libkiolec.

SPDX-License-Identifier: MIT
Copyright (c) 2026 Gregory Aster
"""

from __future__ import annotations

import ctypes
import os
import struct
import subprocess
import sys
from dataclasses import asdict, dataclass
from functools import lru_cache
from pathlib import Path
from typing import Any, Iterator

KIOLEC_VERSION = 2
KIOLEC_HEADER_BYTES = 12
KIOLEC_MAX_CELLS = 680
KIOLEC_MAX_PACKET_BYTES = 522
KIOLEC_MAX_BASE64_CHARS = 696
KIOLEC_SAMPLE_RATE_HZ = 16000
KIOLEC_BLOCK_MS = 20
KIOLEC_BLOCK_SAMPLES = 320

KIOLEC_FLAG_AFFECT_ACTIVE = 1 << 0
KIOLEC_FLAG_INNER_MODE = 1 << 1

KIOLEC_DEFAULT_ROOT_MIDI_Q2 = 88
KIOLEC_DEFAULT_TEMPO_Q6 = 64
KIOLEC_DEFAULT_WARMTH_Q7 = 64
KIOLEC_DEFAULT_TRACT_Q6 = 64

FACE_PRESETS: tuple[str, ...] = (
    "auto",
    "neutral",
    "happy",
    "angry",
    "curious",
    "sleepy",
    "confused",
    "affectionate",
    "focused",
)

VOICE_PRESETS: dict[str, dict[str, int]] = {
    "alto": {"root_midi_q2": 88, "tempo_scale_q6": 64, "warmth_tilt_q7": 64, "tract_scale_q6": 64},
    "oliver": {"root_midi_q2": 100, "tempo_scale_q6": 46, "warmth_tilt_q7": 70, "tract_scale_q6": 64},
    "spec-alto": {"root_midi_q2": 88, "tempo_scale_q6": 46, "warmth_tilt_q7": 64, "tract_scale_q6": 64},
    "soprano": {"root_midi_q2": 116, "tempo_scale_q6": 68, "warmth_tilt_q7": 84, "tract_scale_q6": 74},
    "baritone": {"root_midi_q2": 64, "tempo_scale_q6": 58, "warmth_tilt_q7": 48, "tract_scale_q6": 56},
}

_FORMANT_LABELS = ("/a/", "/e/", "/i/", "/o/", "/u/", "/@/", "/m/", "/n/")


class KiolecError(ValueError):
    """Raised when KLC2 encoding, validation, decoding, or synthesis fails."""


class _CKiolecHeader(ctypes.Structure):
    _fields_ = [
        ("flags", ctypes.c_uint8),
        ("root_midi_q2", ctypes.c_uint8),
        ("tempo_scale_q6", ctypes.c_uint8),
        ("warmth_tilt_q7", ctypes.c_uint8),
        ("cell_count", ctypes.c_uint16),
        ("expressive_state", ctypes.c_uint8),
        ("tract_scale_q6", ctypes.c_uint8),
    ]


class _CKiolecSyllable(ctypes.Structure):
    _fields_ = [
        ("pitch_degree", ctypes.c_uint8),
        ("formant", ctypes.c_uint8),
        ("cell", ctypes.c_uint8),
        ("flags", ctypes.c_uint8),
        ("ms", ctypes.c_uint16),
        ("bend", ctypes.c_int8),
        ("pause", ctypes.c_uint8),
    ]


@dataclass(frozen=True)
class KiolecHeader:
    flags: int = 0
    root_midi_q2: int = KIOLEC_DEFAULT_ROOT_MIDI_Q2
    tempo_scale_q6: int = KIOLEC_DEFAULT_TEMPO_Q6
    warmth_tilt_q7: int = KIOLEC_DEFAULT_WARMTH_Q7
    cell_count: int = 0
    expressive_state: int = 0
    tract_scale_q6: int = KIOLEC_DEFAULT_TRACT_Q6


@dataclass(frozen=True)
class KiolecSyllable:
    pitch_degree: int
    formant: int
    cell: int
    flags: int
    ms: int
    bend: int
    pause: int


def _shared_lib_filename() -> str:
    if sys.platform == "darwin":
        return "libkiolec.dylib"
    if sys.platform == "win32":
        return "kiolec.dll"
    return "libkiolec.so"


def _resolve_or_build_lib() -> Path:
    override = os.environ.get("KIOLEC_LIB", "").strip()
    if override:
        p = Path(override)
        if p.is_file():
            return p
        raise KiolecError(f"KIOLEC_LIB path does not exist: {override}")

    repo_root = Path(__file__).resolve().parents[1]
    c_dir = repo_root / "c"
    build_dir = c_dir / "build"
    lib_path = build_dir / _shared_lib_filename()
    if lib_path.is_file():
        return lib_path

    c_src = c_dir / "src" / "kiolec.c"
    c_inc = c_dir / "include"
    if not c_src.is_file():
        raise KiolecError(
            "libkiolec shared library not found; set KIOLEC_LIB=/path/to/libkiolec.so"
        )

    build_dir.mkdir(parents=True, exist_ok=True)
    cc = os.environ.get("CC", "cc")
    shared_flag = "-dynamiclib" if sys.platform == "darwin" else "-shared"
    cmd = [
        cc,
        "-std=c11",
        "-O3",
        "-fPIC",
        shared_flag,
        "-Werror=double-promotion",
        "-I",
        str(c_inc),
        str(c_src),
        "-lm",
        "-o",
        str(lib_path),
    ]
    subprocess.run(cmd, check=True)
    return lib_path


@lru_cache(maxsize=1)
def get_library() -> ctypes.CDLL:
    lib = ctypes.CDLL(str(_resolve_or_build_lib()))

    lib.kiolec_encode.argtypes = [
        ctypes.c_char_p,
        ctypes.c_size_t,
        ctypes.POINTER(_CKiolecHeader),
        ctypes.POINTER(ctypes.c_uint8),
        ctypes.c_size_t,
        ctypes.POINTER(ctypes.c_size_t),
    ]
    lib.kiolec_encode.restype = ctypes.c_int

    lib.kiolec_validate.argtypes = [
        ctypes.POINTER(ctypes.c_uint8),
        ctypes.c_size_t,
        ctypes.POINTER(_CKiolecHeader),
    ]
    lib.kiolec_validate.restype = ctypes.c_int

    lib.kiolec_decode.argtypes = [
        ctypes.POINTER(ctypes.c_uint8),
        ctypes.c_size_t,
        ctypes.c_char_p,
        ctypes.c_size_t,
        ctypes.POINTER(ctypes.c_size_t),
        ctypes.POINTER(_CKiolecHeader),
    ]
    lib.kiolec_decode.restype = ctypes.c_int

    lib.kiolec_coalesce.argtypes = [
        ctypes.POINTER(ctypes.c_uint8),
        ctypes.c_size_t,
        ctypes.POINTER(_CKiolecSyllable),
        ctypes.c_size_t,
        ctypes.POINTER(ctypes.c_size_t),
        ctypes.POINTER(ctypes.c_uint32),
    ]
    lib.kiolec_coalesce.restype = ctypes.c_int

    lib.kiolec_duration_ms.argtypes = [
        ctypes.POINTER(ctypes.c_uint8),
        ctypes.c_size_t,
        ctypes.POINTER(ctypes.c_uint32),
    ]
    lib.kiolec_duration_ms.restype = ctypes.c_int

    lib.kiolec_base64_encode.argtypes = [
        ctypes.POINTER(ctypes.c_uint8),
        ctypes.c_size_t,
        ctypes.c_char_p,
        ctypes.c_size_t,
        ctypes.POINTER(ctypes.c_size_t),
    ]
    lib.kiolec_base64_encode.restype = ctypes.c_int

    lib.kiolec_base64_decode.argtypes = [
        ctypes.c_char_p,
        ctypes.c_size_t,
        ctypes.POINTER(ctypes.c_uint8),
        ctypes.c_size_t,
        ctypes.POINTER(ctypes.c_size_t),
    ]
    lib.kiolec_base64_decode.restype = ctypes.c_int

    lib.kiolec_synth_sizeof.argtypes = []
    lib.kiolec_synth_sizeof.restype = ctypes.c_size_t

    lib.kiolec_synth_init.argtypes = [
        ctypes.c_void_p,
        ctypes.POINTER(ctypes.c_uint8),
        ctypes.c_size_t,
    ]
    lib.kiolec_synth_init.restype = ctypes.c_int

    lib.kiolec_synth_face.argtypes = [ctypes.c_void_p, ctypes.c_char_p]
    lib.kiolec_synth_face.restype = None

    lib.kiolec_synth_render.argtypes = [
        ctypes.c_void_p,
        ctypes.POINTER(ctypes.c_int16),
        ctypes.c_size_t,
    ]
    lib.kiolec_synth_render.restype = ctypes.c_size_t

    lib.kiolec_unpack_cell.argtypes = [
        ctypes.POINTER(ctypes.c_uint8),
        ctypes.c_size_t,
        ctypes.c_size_t,
    ]
    lib.kiolec_unpack_cell.restype = ctypes.c_uint8

    lib.kiolec_cell_token.argtypes = [ctypes.c_uint8]
    lib.kiolec_cell_token.restype = ctypes.c_char_p

    lib.kiolec_preset_name.argtypes = [ctypes.c_uint8]
    lib.kiolec_preset_name.restype = ctypes.c_char_p

    lib.kiolec_preset_parse.argtypes = [ctypes.c_char_p, ctypes.POINTER(ctypes.c_int)]
    lib.kiolec_preset_parse.restype = ctypes.c_bool

    lib.kiolec_result_str.argtypes = [ctypes.c_int]
    lib.kiolec_result_str.restype = ctypes.c_char_p

    lib.kiolec_root_hz.argtypes = [ctypes.c_uint8]
    lib.kiolec_root_hz.restype = ctypes.c_float
    return lib


def _check(code: int, context: str) -> None:
    if code != 0:
        msg = get_library().kiolec_result_str(code).decode("utf-8", errors="replace")
        raise KiolecError(f"{context} failed: {msg} (code={code})")


def _packet_array(packet: bytes) -> tuple[ctypes.Array[ctypes.c_uint8], int]:
    raw = bytes(packet)
    arr = (ctypes.c_uint8 * max(1, len(raw))).from_buffer_copy(raw if raw else b"\x00")
    return arr, len(raw)


def encode_base64(packet: bytes) -> str:
    lib = get_library()
    arr, length = _packet_array(packet)
    cap = ((length + 2) // 3) * 4 + 2
    out = ctypes.create_string_buffer(cap)
    out_len = ctypes.c_size_t(0)
    _check(lib.kiolec_base64_encode(arr, length, out, cap, ctypes.byref(out_len)), "base64_encode")
    return out.raw[: out_len.value].decode("ascii")


def decode_base64(b64: str) -> bytes:
    if not isinstance(b64, str):
        raise KiolecError("base64 payload must be a str")
    lib = get_library()
    raw = b64.encode("ascii", errors="strict")
    cap = max(1, (len(raw) // 4) * 3 + 4)
    out = (ctypes.c_uint8 * cap)()
    out_len = ctypes.c_size_t(0)
    _check(lib.kiolec_base64_decode(raw, len(raw), out, cap, ctypes.byref(out_len)), "base64_decode")
    return bytes(out[: out_len.value])


def _coerce_packet(packet_or_encoded: bytes | bytearray | memoryview | str) -> bytes:
    if isinstance(packet_or_encoded, (bytes, bytearray, memoryview)):
        return bytes(packet_or_encoded)
    if not isinstance(packet_or_encoded, str):
        raise KiolecError("packet must be bytes, hex string, or base64 string")
    s = packet_or_encoded.strip()
    compact = s[2:] if s.lower().startswith("0x") else s
    compact = "".join(compact.split())
    if len(compact) >= 24 and len(compact) % 2 == 0:
        try:
            raw = bytes.fromhex(compact)
            if raw[:4] == b"KLC2":
                return raw
        except ValueError:
            pass
    try:
        return decode_base64("".join(s.split()))
    except Exception:
        try:
            return bytes.fromhex(compact)
        except ValueError as exc:
            raise KiolecError("input is neither valid KLC2 hex nor RFC 4648 base64") from exc


def encode(
    text: str,
    *,
    voice: str | None = None,
    face: str | None = None,
    inner_mode: bool = False,
    flags: int | None = None,
    root_midi_q2: int | None = None,
    tempo_scale_q6: int | None = None,
    warmth_tilt_q7: int | None = None,
    expressive_state: int | None = None,
    tract_scale_q6: int | None = None,
    tract_scale: float | None = None,
) -> bytes:
    """Encode UTF-8 text into a self-contained KLC2 binary packet."""
    if not isinstance(text, str):
        raise KiolecError("text must be a str")
    lib = get_library()

    vp = VOICE_PRESETS["alto"].copy()
    if voice is not None:
        key = voice.strip().lower()
        alias_map = {"default": "alto", "alto-bb3": "alto", "oliver-c4": "oliver", "puppycat": "oliver"}
        key = alias_map.get(key, key)
        if key not in VOICE_PRESETS:
            raise KiolecError(f"unknown voice preset: {voice!r}")
        vp = VOICE_PRESETS[key].copy()

    eff_flags = 0 if flags is None else int(flags)
    eff_root = vp["root_midi_q2"] if root_midi_q2 is None else int(root_midi_q2)
    eff_tempo = vp["tempo_scale_q6"] if tempo_scale_q6 is None else int(tempo_scale_q6)
    eff_warmth = vp["warmth_tilt_q7"] if warmth_tilt_q7 is None else int(warmth_tilt_q7)
    if tract_scale_q6 is not None:
        eff_tract = int(tract_scale_q6)
    elif tract_scale is not None:
        eff_tract = int(round(float(tract_scale) * 64.0))
    else:
        eff_tract = vp["tract_scale_q6"]

    eff_expr = 0 if expressive_state is None else int(expressive_state)
    if face is not None and expressive_state is None:
        f_clean = face.strip().lower()
        if f_clean in ("inner", "murmur", "inner_murmur"):
            inner_mode = True
            eff_expr = 8 << 4
        else:
            preset_val = ctypes.c_int(0)
            if not lib.kiolec_preset_parse(f_clean.encode("utf-8"), ctypes.byref(preset_val)):
                raise KiolecError(f"unknown face preset: {face!r}")
            eff_expr = int(preset_val.value) << 4

    if inner_mode and flags is None:
        eff_flags |= KIOLEC_FLAG_INNER_MODE
        if root_midi_q2 is None:
            eff_root = max(0, min(160, eff_root - 4))
        if tempo_scale_q6 is None:
            eff_tempo = max(32, min(128, int(round(eff_tempo * 0.875))))
        if warmth_tilt_q7 is None:
            eff_warmth = max(0, min(128, int(round(eff_warmth * 0.75))))

    utf8 = text.encode("utf-8")
    hdr = _CKiolecHeader(
        flags=eff_flags,
        root_midi_q2=eff_root,
        tempo_scale_q6=eff_tempo,
        warmth_tilt_q7=eff_warmth,
        cell_count=0,
        expressive_state=eff_expr,
        tract_scale_q6=eff_tract,
    )
    out = (ctypes.c_uint8 * KIOLEC_MAX_PACKET_BYTES)()
    out_len = ctypes.c_size_t(0)
    _check(
        lib.kiolec_encode(
            utf8,
            len(utf8),
            ctypes.byref(hdr),
            out,
            KIOLEC_MAX_PACKET_BYTES,
            ctypes.byref(out_len),
        ),
        "kiolec_encode",
    )
    return bytes(out[: out_len.value])


def validate(packet: bytes | str) -> KiolecHeader:
    """Validate a KLC2 packet and return its parsed 12-byte header."""
    raw = _coerce_packet(packet)
    lib = get_library()
    arr, length = _packet_array(raw)
    hdr = _CKiolecHeader()
    _check(lib.kiolec_validate(arr, length, ctypes.byref(hdr)), "kiolec_validate")
    return KiolecHeader(
        flags=hdr.flags,
        root_midi_q2=hdr.root_midi_q2,
        tempo_scale_q6=hdr.tempo_scale_q6,
        warmth_tilt_q7=hdr.warmth_tilt_q7,
        cell_count=hdr.cell_count,
        expressive_state=hdr.expressive_state,
        tract_scale_q6=hdr.tract_scale_q6,
    )


def decode(packet: bytes | str) -> tuple[str, KiolecHeader]:
    """Losslessly decode a KLC2 packet (bytes, hex, or base64) into (text, header)."""
    raw = _coerce_packet(packet)
    lib = get_library()
    arr, length = _packet_array(raw)
    hdr = _CKiolecHeader()
    cap = KIOLEC_MAX_CELLS * 3 + 16
    out = ctypes.create_string_buffer(cap)
    out_len = ctypes.c_size_t(0)
    _check(
        lib.kiolec_decode(arr, length, out, cap, ctypes.byref(out_len), ctypes.byref(hdr)),
        "kiolec_decode",
    )
    text = out.raw[: out_len.value].decode("utf-8")
    return text, KiolecHeader(
        flags=hdr.flags,
        root_midi_q2=hdr.root_midi_q2,
        tempo_scale_q6=hdr.tempo_scale_q6,
        warmth_tilt_q7=hdr.warmth_tilt_q7,
        cell_count=hdr.cell_count,
        expressive_state=hdr.expressive_state,
        tract_scale_q6=hdr.tract_scale_q6,
    )


def coalesce(packet: bytes | str) -> tuple[list[KiolecSyllable], int]:
    """Deterministically coalesce KLC2 cells into syllable frames and duration_ms."""
    raw = _coerce_packet(packet)
    lib = get_library()
    arr, length = _packet_array(raw)
    syls = (_CKiolecSyllable * KIOLEC_MAX_CELLS)()
    count = ctypes.c_size_t(0)
    dur_ms = ctypes.c_uint32(0)
    _check(
        lib.kiolec_coalesce(
            arr, length, syls, KIOLEC_MAX_CELLS, ctypes.byref(count), ctypes.byref(dur_ms)
        ),
        "kiolec_coalesce",
    )
    frames = [
        KiolecSyllable(
            pitch_degree=syls[i].pitch_degree,
            formant=syls[i].formant,
            cell=syls[i].cell,
            flags=syls[i].flags,
            ms=syls[i].ms,
            bend=syls[i].bend,
            pause=syls[i].pause,
        )
        for i in range(count.value)
    ]
    return frames, int(dur_ms.value)


def duration_ms(packet: bytes | str) -> int:
    """Compute exact deterministic playback duration in milliseconds."""
    raw = _coerce_packet(packet)
    lib = get_library()
    arr, length = _packet_array(raw)
    dur = ctypes.c_uint32(0)
    _check(lib.kiolec_duration_ms(arr, length, ctypes.byref(dur)), "kiolec_duration_ms")
    return int(dur.value)


def inspect(packet: bytes | str) -> dict[str, Any]:
    """Inspect all 12 header bytes, compression ratio, and 6-bit cells of a KLC2 packet."""
    raw = _coerce_packet(packet)
    lib = get_library()
    text, hdr = decode(raw)
    syls, dur_ms = coalesce(raw)
    pcm_samples = dur_ms * 16
    pcm_bytes = pcm_samples * 2
    preset_id = hdr.expressive_state >> 4
    preset_name = lib.kiolec_preset_name(preset_id).decode("ascii")
    root_hz = round(float(lib.kiolec_root_hz(hdr.root_midi_q2)), 2)

    cells_info = []
    for idx, s in enumerate(syls):
        tok = lib.kiolec_cell_token(s.cell).decode("utf-8", errors="replace")
        cells_info.append(
            {
                "index": idx,
                "cell": s.cell,
                "row": (s.cell >> 3) & 7,
                "col": s.cell & 7,
                "token": tok,
                "pitch_degree": s.pitch_degree,
                "formant": s.formant,
                "formant_label": _FORMANT_LABELS[s.formant & 7],
                "flags": s.flags,
                "ms": s.ms,
                "bend": s.bend,
                "pause": s.pause,
            }
        )

    return {
        "text": text,
        "packet_bytes": len(raw),
        "pcm_bytes": pcm_bytes,
        "pcm_samples": pcm_samples,
        "compression_ratio": round(pcm_bytes / len(raw), 2) if len(raw) > 0 else 0.0,
        "duration_ms": dur_ms,
        "hex": raw.hex(),
        "base64": encode_base64(raw),
        "header": {
            **asdict(hdr),
            "magic": "KLC2",
            "version": KIOLEC_VERSION,
            "affect_active": bool(hdr.flags & KIOLEC_FLAG_AFFECT_ACTIVE),
            "inner_mode": bool(hdr.flags & KIOLEC_FLAG_INNER_MODE),
            "root_hz": root_hz,
            "tempo_multiplier": round(hdr.tempo_scale_q6 / 64.0, 4),
            "face_preset": preset_name,
            "valence_slot": (hdr.expressive_state >> 2) & 3,
            "arousal_slot": hdr.expressive_state & 3,
            "tract_multiplier": round(hdr.tract_scale_q6 / 64.0, 4),
        },
        "cells": cells_info,
    }


def synthesize_blocks(packet: bytes, *, face: str | None = None) -> Iterator[bytes]:
    """Yield 20 ms (320-sample) 16 kHz mono s16le PCM blocks from a KLC2 packet."""
    lib = get_library()
    arr, length = _packet_array(packet)
    synth_buf = ctypes.create_string_buffer(lib.kiolec_synth_sizeof())
    _check(lib.kiolec_synth_init(synth_buf, arr, length), "kiolec_synth_init")
    if face is not None:
        lib.kiolec_synth_face(synth_buf, face.encode("utf-8"))

    block = (ctypes.c_int16 * KIOLEC_BLOCK_SAMPLES)()
    while True:
        rendered = lib.kiolec_synth_render(synth_buf, block, KIOLEC_BLOCK_SAMPLES)
        if rendered == 0:
            break
        yield ctypes.string_at(block, rendered * 2)


def _resolve_synth_packet(
    packet_or_text: bytes | bytearray | memoryview | str,
    encode_kwargs: dict[str, Any],
) -> bytes:
    if isinstance(packet_or_text, (bytes, bytearray, memoryview)):
        return bytes(packet_or_text)
    if not isinstance(packet_or_text, str):
        raise KiolecError("expected KLC2 packet bytes or UTF-8 text str")
    if not encode_kwargs:
        try:
            candidate = _coerce_packet(packet_or_text)
            if candidate[:4] == b"KLC2":
                validate(candidate)
                return candidate
        except Exception:
            pass
    return encode(packet_or_text, **encode_kwargs)


def synthesize_pcm(
    packet_or_text: bytes | str,
    *,
    face: str | None = None,
    **encode_kwargs: Any,
) -> bytes:
    """Synthesize a KLC2 packet (or UTF-8 text) into 16 kHz mono s16le PCM bytes."""
    pkt = _resolve_synth_packet(packet_or_text, encode_kwargs)
    return b"".join(synthesize_blocks(pkt, face=face))


def pcm_to_wav(pcm: bytes, sample_rate_hz: int = KIOLEC_SAMPLE_RATE_HZ) -> bytes:
    """Wrap raw 16-bit mono little-endian PCM bytes in a 44-byte RIFF WAVE header."""
    data_len = len(pcm)
    header = struct.pack(
        "<4sI4s4sIHHIIHH4sI",
        b"RIFF",
        36 + data_len,
        b"WAVE",
        b"fmt ",
        16,
        1,  # PCM
        1,  # Mono
        sample_rate_hz,
        sample_rate_hz * 2,
        2,
        16,
        b"data",
        data_len,
    )
    return header + pcm


def synthesize_wav(
    packet_or_text: bytes | str,
    *,
    face: str | None = None,
    **encode_kwargs: Any,
) -> bytes:
    """Synthesize a KLC2 packet (or UTF-8 text) directly into a 16 kHz 16-bit mono WAV."""
    pcm = synthesize_pcm(packet_or_text, face=face, **encode_kwargs)
    return pcm_to_wav(pcm, KIOLEC_SAMPLE_RATE_HZ)
