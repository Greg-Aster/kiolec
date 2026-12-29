/**
 * Kiolec v2 ("KLC2") Deterministic Syllable Coalescer, Phrase Prosody & Packet Inspector
 *
 * Mirrors `c/src/kiolec.c` (`plan` and `phrase`) using IEEE-754 float32 (`Math.fround`)
 * for exact cross-language prosody & frame-timing parity.
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Gregory Aster
 */

import {
  CELL_CAPS_LK,
  CELL_SHIFT_UP,
  CELL_SYM_ASC,
  CELL_UTF8_RAW,
  KIOLEC_FLAG_AFFECT_ACTIVE,
  KIOLEC_FLAG_INNER_MODE,
  KIOLEC_HEADER_BYTES,
  KIOLEC_VERSION,
  PRIMARY_TOKENS,
  SYM_ASCII,
  decodeKiolec,
  encodeKiolecBase64,
  encodeKiolecHex,
  parseKiolecPacketInput,
  unpackKiolecCell,
  validateKiolec,
  type KiolecHeader,
} from './codec.js';
import {
  KIOLEC_FACES,
  formatKiolecPitch,
  resolveLiveFacePresetIndex,
  type KiolecFacePreset,
} from './presets.js';

const f32 = Math.fround;

export const SYL_VOWEL = 1;
export const SYL_CONSONANT = 2;
export const SYL_SIGN = 4;
export const SYL_BREAK = 8;
export const SYL_STRESS = 16;
export const SYL_END = 32;
export const SYL_CODA = 64;
export const SYL_PAYLOAD = 128;

export const MANNER_STOP = 0;
export const MANNER_BUZZ = 1;
export const MANNER_NASAL = 2;
export const MANNER_LIQUID = 3;
export const MANNER_HISS = 4;
export const MANNER_BREATH = 5;
export const MANNER_DENTAL = 6;
export const MANNER_PALATAL = 7;

export interface TractLocus {
  f1: number;
  f2: number;
  ms: number;
  manner: number;
}

export const TRACT_LOCI: ReadonlyArray<TractLocus | undefined> = (() => {
  const arr: Array<TractLocus | undefined> = new Array(42).fill(undefined);
  arr[6] = { f1: 255, f2: 930, ms: 26, manner: MANNER_NASAL };
  arr[7] = { f1: 310, f2: 1750, ms: 24, manner: MANNER_NASAL };
  arr[13] = { f1: 435, f2: 1540, ms: 24, manner: MANNER_DENTAL };
  arr[14] = { f1: 405, f2: 1210, ms: 26, manner: MANNER_LIQUID };
  arr[15] = { f1: 465, f2: 1430, ms: 28, manner: MANNER_LIQUID };
  arr[16] = { f1: 310, f2: 760, ms: 22, manner: MANNER_BUZZ };
  arr[22] = { f1: 325, f2: 690, ms: 24, manner: MANNER_LIQUID };
  arr[23] = { f1: 290, f2: 2410, ms: 24, manner: MANNER_PALATAL };
  arr[24] = { f1: 420, f2: 2150, ms: 22, manner: MANNER_STOP };
  arr[26] = { f1: 330, f2: 1830, ms: 18, manner: MANNER_BUZZ };
  arr[27] = { f1: 460, f2: 1130, ms: 24, manner: MANNER_DENTAL };
  arr[28] = { f1: 360, f2: 2040, ms: 26, manner: MANNER_BUZZ };
  arr[30] = { f1: 660, f2: 1350, ms: 28, manner: MANNER_BREATH };
  arr[31] = { f1: 365, f2: 2290, ms: 26, manner: MANNER_PALATAL };
  arr[32] = { f1: 380, f2: 1960, ms: 26, manner: MANNER_STOP };
  arr[33] = { f1: 285, f2: 690, ms: 20, manner: MANNER_STOP };
  arr[34] = { f1: 450, f2: 1580, ms: 28, manner: MANNER_STOP };
  arr[35] = { f1: 355, f2: 2600, ms: 26, manner: MANNER_HISS };
  arr[36] = { f1: 350, f2: 1800, ms: 16, manner: MANNER_STOP };
  arr[37] = { f1: 330, f2: 2350, ms: 28, manner: MANNER_HISS };
  arr[38] = { f1: 385, f2: 1050, ms: 22, manner: MANNER_DENTAL };
  arr[39] = { f1: 290, f2: 1650, ms: 28, manner: MANNER_NASAL };
  arr[40] = { f1: 430, f2: 2230, ms: 24, manner: MANNER_HISS };
  arr[41] = { f1: 350, f2: 2450, ms: 22, manner: MANNER_HISS };
  return Object.freeze(arr);
})();

export function embeddedConsonant(cell: number, end: boolean): number {
  if (end) {
    switch (cell) {
      case 8:
      case 10:
      case 11:
      case 25:
        return 7;
      case 18:
        return 39;
      case 9:
      case 19:
        return 15;
      default:
        return -1;
    }
  }
  switch (cell) {
    case 5:
      return 13;
    case 20:
      return 36;
    case 21:
      return 30;
    case 29:
      return 15;
    default:
      return -1;
  }
}

function nucleusCell(cell: number): { formant: number; baseBlocks: number } | null {
  switch (cell) {
    case 0:  return { formant: 0, baseBlocks: 4 }; // "a"
    case 1:  return { formant: 1, baseBlocks: 4 }; // "e"
    case 2:  return { formant: 2, baseBlocks: 4 }; // "i"
    case 3:  return { formant: 3, baseBlocks: 4 }; // "o"
    case 4:  return { formant: 4, baseBlocks: 4 }; // "u"
    case 5:  return { formant: 5, baseBlocks: 3 }; // "the"
    case 8:  return { formant: 0, baseBlocks: 5 }; // "an"
    case 9:  return { formant: 1, baseBlocks: 5 }; // "er"
    case 10: return { formant: 2, baseBlocks: 5 }; // "in"
    case 11: return { formant: 3, baseBlocks: 5 }; // "on"
    case 12: return { formant: 4, baseBlocks: 5 }; // "ou"
    case 17: return { formant: 1, baseBlocks: 5 }; // "ea"
    case 18: return { formant: 2, baseBlocks: 5 }; // "ing"
    case 19: return { formant: 3, baseBlocks: 5 }; // "or"
    case 20: return { formant: 4, baseBlocks: 3 }; // "to"
    case 21: return { formant: 5, baseBlocks: 4 }; // "he"
    case 23: return { formant: 2, baseBlocks: 4 }; // "y"
    case 25: return { formant: 1, baseBlocks: 5 }; // "en"
    case 29: return { formant: 5, baseBlocks: 4 }; // "re"
    default: return null;
  }
}

export interface KiolecSyllable {
  pitchDegree: number;
  formant: number;
  cell: number;
  flags: number;
  ms: number;
  bend: number;
  pause: number;
}

export interface PhraseVoiceParams {
  livePreset: number;
  tract: number;
  edge: number;
  attack: number;
  pitchAlpha: number;
  warmthScale: number;
}

export function planKiolecSyllables(
  packed: Uint8Array,
  packedOffset: number,
  h: KiolecHeader,
): KiolecSyllable[] {
  const out: KiolecSyllable[] = new Array(h.cellCount);
  let hash = 5381;
  let beat = 0;
  let raw = 0;
  let vowel = -1;
  let word = 0;
  let caps = false;
  let stress = false;

  for (let i = 0; i < h.cellCount; i += 1) {
    const c = unpackKiolecCell(packed, packedOffset, i);
    let f = 5;
    let b = 0;
    const x: KiolecSyllable = {
      pitchDegree: 1,
      formant: 5,
      cell: c,
      flags: 0,
      ms: 0,
      bend: 0,
      pause: 0,
    };
    out[i] = x;

    let ms = 0;
    if (raw > 0) {
      raw -= 1;
      x.flags = SYL_PAYLOAD;
      ms = 8 + (c % 5);
    } else if (c >= 60) {
      x.flags = SYL_SIGN;
      ms = c === 61 ? 18 : 12;
      if (c === 60) stress = true;
      if (c === 61) caps = !caps;
      if (c === 62) raw = 1;
      if (c === 63) {
        const lead = i + 1 < h.cellCount ? unpackKiolecCell(packed, packedOffset, i + 1) : 0;
        raw = lead < 48 ? 2 : lead < 56 ? 3 : lead < 60 ? 4 : 6;
      }
    } else if (c >= 52) {
      caps = false;
      stress = false;
      const isPause = (c >= 53 && c <= 56) || c === 59;
      x.flags = isPause ? SYL_BREAK : SYL_SIGN;
      ms = isPause
        ? c === 54
          ? 92
          : c === 59
            ? 212
            : c === 56
              ? 146
              : 170
        : c === 52
          ? 14
          : c === 57
            ? 9
            : 20;

      for (let j = i - 1; j >= word && (out[j]!.flags & SYL_VOWEL) === 0; j -= 1) {
        if ((out[j]!.flags & SYL_CONSONANT) !== 0) {
          out[j]!.flags |= SYL_CODA;
        }
      }
      if (isPause) {
        if (vowel >= 0) {
          out[vowel]!.pitchDegree = c === 55 ? 5 : c === 56 ? 4 : c === 54 ? 2 : 0;
          out[vowel]!.ms += c === 54 ? 12 : 32;
        }
        vowel = -1;
        beat = 0;
      }
      word = i + 1;
      hash = 5381;
    } else {
      hash = (hash * 33 + c) & 65535;
      const digit = c >= 42;
      if (digit) {
        caps = false;
        f = (c - 42) % 6;
        b = 4;
      }
      const yOnset =
        c === 23 &&
        i + 1 < h.cellCount &&
        unpackKiolecCell(packed, packedOffset, i + 1) < 5;
      const nuc = !digit && !yOnset ? nucleusCell(c) : null;
      if (digit || nuc !== null) {
        if (nuc !== null) {
          f = nuc.formant;
          b = nuc.baseBlocks;
        }
        const accent = stress || caps || digit ? 1 : 0;
        x.flags = SYL_VOWEL | (accent ? SYL_STRESS : 0);
        x.formant = f;
        x.pitchDegree =
          (beat > 0 ? (beat < 4 ? 2 : 1) + (hash % 3) : 1 + (hash & 1)) + accent;
        ms = 16 * b + 4 + ((c * 7) % 9) + 16 * accent;
        vowel = i;
        beat += 1;
        hash = 5381;
        stress = false;
      } else {
        x.flags = SYL_CONSONANT;
        const locus = TRACT_LOCI[c];
        ms = (locus ? locus.ms : 0) + (c === 37 || c === 39 ? 10 : 0);
      }
    }
    x.ms = Math.trunc((ms * 64 + Math.trunc(h.tempoScaleQ6 / 2)) / h.tempoScaleQ6);
  }

  for (let j = h.cellCount - 1; j >= word && (out[j]!.flags & SYL_VOWEL) === 0; j -= 1) {
    if ((out[j]!.flags & SYL_CONSONANT) !== 0) {
      out[j]!.flags |= SYL_CODA;
    }
  }

  let next = -1;
  let prev = -1;
  for (let i = h.cellCount - 1; i >= 0; i -= 1) {
    if ((out[i]!.flags & SYL_BREAK) !== 0) {
      next = -1;
    }
    if ((out[i]!.flags & SYL_VOWEL) !== 0) {
      if (next < 0) {
        out[i]!.flags |= SYL_END;
      }
      next = i;
    } else if (next >= 0) {
      out[i]!.pitchDegree = out[next]!.pitchDegree;
    }
  }

  for (let i = 0; i < h.cellCount; i += 1) {
    if ((out[i]!.flags & SYL_VOWEL) !== 0) {
      prev = i;
    }
    if (prev >= 0 && (out[i]!.flags & SYL_CODA) !== 0) {
      out[i]!.pitchDegree = out[prev]!.pitchDegree;
    }
    if ((out[i]!.flags & SYL_BREAK) !== 0) {
      prev = -1;
    }
    if (i === h.cellCount - 1 && (out[i]!.flags & SYL_BREAK) !== 0) {
      out[i]!.ms = 40;
    }
  }

  return out;
}

const PRESET_COLORS: ReadonlyArray<
  readonly [number, number, number, number, number]
> = Object.freeze([
  [0, 0, 0, 0, 0], // 0: AUTO (resolved to NEUTRAL)
  [0, 0, 0, 0, 0], // 1: NEUTRAL
  [f32(0.93), f32(0.61), f32(0.08), f32(0.34), f32(-0.11)], // 2: HAPPY
  [f32(-0.95), f32(0.35), f32(-0.23), f32(0.10), f32(0.02)], // 3: ANGRY
  [f32(0.23), f32(0.16), f32(0.05), f32(0.71), f32(0.03)], // 4: CURIOUS
  [f32(-0.22), f32(-0.34), f32(0.09), f32(-0.13), f32(0)], // 5: SLEEPY
  [f32(-0.28), f32(0.09), f32(-0.07), f32(0.21), f32(0.77)], // 6: CONFUSED
  [f32(0.62), f32(-0.07), f32(0.45), f32(-0.10), f32(-0.08)], // 7: AFFECTIONATE
  [f32(0), f32(-0.05), f32(-0.05), f32(-0.13), f32(0.37)], // 8: FOCUSED
]);

export function applyPhraseProsody(
  h: KiolecHeader,
  rawPreset: number,
  frames: KiolecSyllable[],
  cursor?: {
    totalSamplesRendered: number;
    syllableSamplePos: number;
    currentSyllable: number;
  },
): { durationMs: number; voice: PhraseVoiceParams } {
  const preset = rawPreset === 0 ? 1 : rawPreset;
  const col = PRESET_COLORS[preset] ?? PRESET_COLORS[1]!;
  let v = col[0];
  let energy = col[1];
  const aff = col[2];
  const r = col[3];
  const load = col[4];

  if ((h.flags & KIOLEC_FLAG_AFFECT_ACTIVE) !== 0) {
    const depth = preset === 1 ? f32(0.60) : f32(0.12);
    const valSlot = ((h.expressiveState >>> 2) & 3) - 2;
    const aroSlot = (h.expressiveState & 3) - 1;
    v = f32(v + f32(f32(depth * valSlot) * f32(0.5)));
    energy = f32(energy + f32(f32(depth * aroSlot) * f32(0.30)));
  }

  const inner = (h.flags & KIOLEC_FLAG_INNER_MODE) !== 0 ? f32(1) : f32(0);
  const sleep = Math.max(f32(0), f32(f32(-energy) * f32(3)));
  const ask = Math.max(f32(0), f32(r - f32(f32(0.55) * energy)));

  const voice: PhraseVoiceParams = {
    livePreset: preset,
    tract: f32(h.tractScaleQ6 / 64),
    edge: f32(f32(0.38) * f32(1 - f32(f32(0.34) * inner))),
    attack: preset === 3 ? f32(0.023) : f32(0.014),
    pitchAlpha: f32(
      f32(0.0048) /
        f32(
          f32(f32(1 + f32(f32(2.5) * Math.max(f32(0), aff))) + sleep) +
            f32(f32(0.6) * inner),
        ),
    ),
    warmthScale: f32(
      f32(
        f32(f32(0.65) + f32(f32(f32(0.70) * h.warmthTiltQ7) / 128)) *
          f32(1 - f32(f32(0.20) * inner)),
      ) * f32(f32(1 - f32(f32(0.58) * aff)) + f32(f32(0.32) * energy)),
    ),
  };

  let start = 0;
  for (let end = 0; end <= h.cellCount; end += 1) {
    if (end < h.cellCount && (frames[end]!.flags & SYL_BREAK) === 0) {
      continue;
    }
    let last = -1;
    let prefinal = -1;
    let middle = -1;
    const midThreshold = Math.trunc((start + end) / 2);
    for (let i = start; i < end; i += 1) {
      if ((frames[i]!.flags & SYL_VOWEL) !== 0) {
        prefinal = last;
        last = i;
      }
      if (
        i >= midThreshold &&
        middle < 0 &&
        frames[i]!.cell === 52 &&
        frames[i]!.flags === SYL_SIGN
      ) {
        middle = i;
      }
    }

    for (let i = start; i < end; i += 1) {
      const x = frames[i]!;
      const u = f32(f32(i - start + 1) / f32(end - start));
      let ratio = f32(
        f32(
          f32(f32(1 + f32(f32(0.055) * v)) + f32(f32(0.09) * energy)) -
            f32(f32(f32(0.19) * sleep) * u),
        ) - f32(f32(f32(0.10) * inner) * u),
      );
      if (preset === 3) {
        // KIOLEC_ANGRY
        ratio = f32(ratio - f32(f32(0.10) + f32(f32(0.13) * u)));
      }
      if (preset === 2) {
        // KIOLEC_HAPPY
        ratio = f32(ratio + ((i & 1) !== 0 ? f32(0.065) : f32(0)));
      }
      if (i === last) {
        ratio = f32(ratio + f32(f32(f32(0.35) * ask) + f32(f32(0.17) * load)));
        if (ask > f32(0.28)) {
          x.pitchDegree = 3;
        }
      }
      if (i === prefinal) {
        ratio = f32(ratio - f32(f32(0.12) * load));
      }
      if ((x.flags & SYL_VOWEL) !== 0) {
        let rate = f32(
          f32(
            f32(
              f32(1 - f32(f32(f32(0.52) * energy) * u)) + f32(f32(0.25) * sleep),
            ) + f32(f32(0.38) * aff),
          ) + f32(f32(0.14) * inner),
        );
        rate = f32(rate + f32(load * ((i & 1) !== 0 ? f32(0.31) : f32(-0.13))));
        x.ms = Math.trunc(f32(f32(x.ms * rate) + f32(0.5))) & 0xffff;
        if (i === prefinal && energy > f32(0.30)) {
          x.pitchDegree = 5;
        }
      }
      if ((i === middle || (middle < 0 && i === prefinal)) && load > 0) {
        x.pause = (x.pause + (Math.trunc(f32(f32(210) * load)) & 0xff)) & 0xff;
      }
      if (i === prefinal) {
        x.pause = (x.pause + (Math.trunc(f32(f32(152) * ask)) & 0xff)) & 0xff;
      }
      const rawBend = Math.trunc(f32(f32(ratio - f32(1)) * f32(200)));
      x.bend = (rawBend << 24) >> 24;
    }
    start = end + 1;
  }

  let total = cursor
    ? Math.trunc((cursor.totalSamplesRendered - cursor.syllableSamplePos) / 16)
    : 0;
  for (let i = cursor ? cursor.currentSyllable : 0; i < h.cellCount; i += 1) {
    total += frames[i]!.ms + frames[i]!.pause;
  }
  const pad = (20 - (total % 20)) % 20;
  if (h.cellCount > 0) {
    frames[h.cellCount - 1]!.pause = (frames[h.cellCount - 1]!.pause + pad) & 0xff;
  }
  return { durationMs: total + pad, voice };
}

export function coalesceKiolec(
  packet: Uint8Array,
  liveFace?: string,
): {
  header: KiolecHeader;
  syllables: KiolecSyllable[];
  durationMs: number;
} {
  const header = validateKiolec(packet);
  const syllables = planKiolecSyllables(packet, KIOLEC_HEADER_BYTES, header);
  const encodedPreset = header.expressiveState >>> 4;
  const effectivePreset =
    encodedPreset !== 0
      ? encodedPreset
      : liveFace
        ? resolveLiveFacePresetIndex(liveFace)
        : 0;
  const { durationMs } = applyPhraseProsody(header, effectivePreset, syllables);
  return { header, syllables, durationMs };
}

export function kiolecDurationMs(packet: Uint8Array): number {
  return coalesceKiolec(packet).durationMs;
}

const FORMANT_LABELS = ['/a/', '/e/', '/i/', '/o/', '/u/', '/@/', '/m/', '/n/'] as const;

export interface KiolecCellInspection {
  index: number;
  cell: number;
  row: number;
  col: number;
  token: string;
  pitchDegree: number;
  formant: number;
  formantLabel: string;
  flags: number;
  flagNames: string[];
  ms: number;
  bend: number;
  pause: number;
}

export interface KiolecPacketInspection {
  text: string;
  textBytes: number;
  packetBytes: number;
  packedPayloadBytes: number;
  pcmBytes: number;
  pcmSamples: number;
  compressionRatio: number;
  durationMs: number;
  hex: string;
  base64: string;
  header: {
    magic: 'KLC2';
    version: number;
    versionFlagsByte: number;
    flags: number;
    affectActive: boolean;
    innerMode: boolean;
    rootMidiQ2: number;
    rootMidi: number;
    rootHz: number;
    rootNote: string;
    rootPitchLabel: string;
    tempoScaleQ6: number;
    tempoMultiplier: number;
    warmthTiltQ7: number;
    warmthPercent: number;
    cellCount: number;
    expressiveState: number;
    facePresetId: number;
    facePreset: KiolecFacePreset;
    effectiveFacePreset: KiolecFacePreset;
    valenceSlot: number;
    arousalSlot: number;
    tractScaleQ6: number;
    tractMultiplier: number;
  };
  cells: KiolecCellInspection[];
}

function decodeSylFlags(flags: number): string[] {
  const out: string[] = [];
  if (flags & SYL_VOWEL) out.push('VOW');
  if (flags & SYL_CONSONANT) out.push('CON');
  if (flags & SYL_SIGN) out.push('SGN');
  if (flags & SYL_BREAK) out.push('BRK');
  if (flags & SYL_PAYLOAD) out.push('PAY');
  if (flags & SYL_STRESS) out.push('STR');
  if (flags & SYL_END) out.push('END');
  if (flags & SYL_CODA) out.push('COD');
  return out;
}

export function inspectKiolecPacket(
  input: Uint8Array | string,
  liveFace?: string,
): KiolecPacketInspection {
  const packet = parseKiolecPacketInput(input);
  const { text, header } = decodeKiolec(packet);
  const { syllables, durationMs } = coalesceKiolec(packet, liveFace);
  const pcmSamples = durationMs * 16;
  const pcmBytes = pcmSamples * 2;
  const pitch = formatKiolecPitch(header.rootMidiQ2);
  const facePresetId = header.expressiveState >>> 4;
  const facePreset = KIOLEC_FACES[facePresetId] ?? 'auto';
  const effectiveIdx =
    facePresetId !== 0
      ? facePresetId
      : liveFace
        ? resolveLiveFacePresetIndex(liveFace)
        : 1;
  const effectiveFacePreset = KIOLEC_FACES[effectiveIdx] ?? 'neutral';

  let shift = false;
  let caps = false;
  let rawRem = 0;
  let symRem = 0;
  const cells: KiolecCellInspection[] = [];

  for (let i = 0; i < header.cellCount; i += 1) {
    const s = syllables[i]!;
    const cell = s.cell;
    let token: string;

    if (symRem > 0) {
      symRem = 0;
      const ch = SYM_ASCII[cell] ?? 0;
      if (ch === 0x09) token = 'SYM[\\t] (0x09)';
      else if (ch === 0x0d) token = 'SYM[\\r] (0x0D)';
      else if (ch >= 0x20 && ch <= 0x7e) {
        token = `SYM['${String.fromCharCode(ch)}'] (0x${ch.toString(16).toUpperCase().padStart(2, '0')})`;
      } else {
        token = `SYM[?${cell}]`;
      }
    } else if (rawRem > 0) {
      rawRem -= 1;
      token = `RAW_6B (0x${cell.toString(16).toUpperCase().padStart(2, '0')})`;
    } else if (shift) {
      shift = false;
      const base = PRIMARY_TOKENS[cell]!;
      token = `'${String.fromCharCode(base.charCodeAt(0) - 32)}' (shifted)`;
    } else if (cell === CELL_SHIFT_UP) {
      shift = true;
      token = '<SHIFT_UP>';
    } else if (cell === CELL_CAPS_LK) {
      caps = !caps;
      token = caps ? '<CAPS_ON>' : '<CAPS_OFF>';
    } else if (cell === CELL_SYM_ASC) {
      caps = false;
      symRem = 1;
      token = '<SYM_ASC>';
    } else if (cell === CELL_UTF8_RAW) {
      caps = false;
      const lead =
        i + 1 < header.cellCount ? unpackKiolecCell(packet, KIOLEC_HEADER_BYTES, i + 1) : 0;
      rawRem = lead < 48 ? 2 : lead < 56 ? 3 : lead < 60 ? 4 : 6;
      token = '<UTF8_RAW>';
    } else {
      if (cell >= 42) caps = false;
      const base = PRIMARY_TOKENS[cell]!;
      if (cell === 52) token = "' ' (space)";
      else if (cell === 59) token = "'\\n' (newline)";
      else if (caps && cell < 42 && base.length === 1) {
        token = `'${String.fromCharCode(base.charCodeAt(0) - 32)}' (caps)`;
      } else {
        token = `"${base}"`;
      }
    }

    cells.push({
      index: i,
      cell,
      row: (cell >>> 3) & 7,
      col: cell & 7,
      token,
      pitchDegree: s.pitchDegree,
      formant: s.formant,
      formantLabel: FORMANT_LABELS[s.formant & 7]!,
      flags: s.flags,
      flagNames: decodeSylFlags(s.flags),
      ms: s.ms,
      bend: s.bend,
      pause: s.pause,
    });
  }

  return {
    text,
    textBytes: new TextEncoder().encode(text).length,
    packetBytes: packet.length,
    packedPayloadBytes: packet.length - KIOLEC_HEADER_BYTES,
    pcmBytes,
    pcmSamples,
    compressionRatio: packet.length > 0 ? Number((pcmBytes / packet.length).toFixed(2)) : 0,
    durationMs,
    hex: encodeKiolecHex(packet),
    base64: encodeKiolecBase64(packet),
    header: {
      magic: 'KLC2',
      version: KIOLEC_VERSION,
      versionFlagsByte: packet[4]!,
      flags: header.flags,
      affectActive: (header.flags & KIOLEC_FLAG_AFFECT_ACTIVE) !== 0,
      innerMode: (header.flags & KIOLEC_FLAG_INNER_MODE) !== 0,
      rootMidiQ2: header.rootMidiQ2,
      rootMidi: pitch.midi,
      rootHz: pitch.hz,
      rootNote: pitch.note,
      rootPitchLabel: pitch.label,
      tempoScaleQ6: header.tempoScaleQ6,
      tempoMultiplier: Number((header.tempoScaleQ6 / 64).toFixed(4)),
      warmthTiltQ7: header.warmthTiltQ7,
      warmthPercent: Number(((header.warmthTiltQ7 / 128) * 100).toFixed(1)),
      cellCount: header.cellCount,
      expressiveState: header.expressiveState,
      facePresetId,
      facePreset,
      effectiveFacePreset,
      valenceSlot: (header.expressiveState >>> 2) & 3,
      arousalSlot: header.expressiveState & 3,
      tractScaleQ6: header.tractScaleQ6,
      tractMultiplier: Number((header.tractScaleQ6 / 64).toFixed(4)),
    },
    cells,
  };
}
