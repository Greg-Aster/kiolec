/**
 * Kiolec ("KLC2") Voice Presets & Expressive Face Profiles
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Gregory Aster
 */

export const KIOLEC_FACES = [
  'auto',
  'neutral',
  'happy',
  'angry',
  'curious',
  'sleepy',
  'confused',
  'affectionate',
  'focused',
] as const;

export type KiolecFacePreset = (typeof KIOLEC_FACES)[number];

export interface KiolecFaceProfile {
  id: KiolecFacePreset;
  index: number;
  label: string;
  aliases: readonly string[];
  valence: number;
  energy: number;
  warmth: number;
  restless: number;
  load: number;
  description: string;
}

export const KIOLEC_FACE_PROFILES: readonly KiolecFaceProfile[] = Object.freeze([
  {
    id: 'auto',
    index: 0,
    label: 'Auto (Follow Receiver Face)',
    aliases: [],
    valence: 0,
    energy: 0,
    warmth: 0,
    restless: 0,
    load: 0,
    description: 'Allows the receiving robot or player to modulate prosody live from its active face state.',
  },
  {
    id: 'neutral',
    index: 1,
    label: 'Neutral',
    aliases: ['idle', 'default'],
    valence: 0.0,
    energy: 0.0,
    warmth: 0.0,
    restless: 0.0,
    load: 0.0,
    description: 'Balanced baseline pentatonic contour with uncolored formant tilt.',
  },
  {
    id: 'happy',
    index: 2,
    label: 'Happy',
    aliases: ['excited', 'celebrate', 'talk_happy'],
    valence: 0.93,
    energy: 0.61,
    warmth: 0.08,
    restless: 0.34,
    load: -0.11,
    description: 'Brighter F2 balance, alternating odd-cell pitch bounce, brisk vowel endings, and lifted pre-final fifth.',
  },
  {
    id: 'angry',
    index: 3,
    label: 'Angry',
    aliases: ['talk_angry'],
    valence: -0.95,
    energy: 0.35,
    warmth: -0.23,
    restless: 0.10,
    load: 0.02,
    description: 'Sharper envelope attack, downward phrase pitch drive, and brighter upper formant edge.',
  },
  {
    id: 'curious',
    index: 4,
    label: 'Curious',
    aliases: ['surprised', 'surprised_motion', 'talk_curious'],
    valence: 0.23,
    energy: 0.16,
    warmth: 0.05,
    restless: 0.71,
    load: 0.03,
    description: 'Inquisitive pre-final hesitation pause with an upward terminal pitch inflection.',
  },
  {
    id: 'sleepy',
    index: 5,
    label: 'Sleepy',
    aliases: ['sad', 'sad_motion', 'bored', 'talk_sleepy'],
    valence: -0.22,
    energy: -0.34,
    warmth: 0.09,
    restless: -0.13,
    load: 0.0,
    description: 'Slower pitch portamento glide, elongated vowels, and gentle downward phrase droop.',
  },
  {
    id: 'confused',
    index: 6,
    label: 'Confused',
    aliases: ['talk_confused'],
    valence: -0.28,
    energy: 0.09,
    warmth: -0.07,
    restless: 0.21,
    load: 0.77,
    description: 'Mid-phrase cognitive pause, uneven alternating syllable pacing, and questioning terminal bend.',
  },
  {
    id: 'affectionate',
    index: 7,
    label: 'Affectionate',
    aliases: ['love', 'cute', 'talk_affectionate'],
    valence: 0.62,
    energy: -0.07,
    warmth: 0.45,
    restless: -0.10,
    load: -0.08,
    description: 'Mellowed F2 warmth, smooth legato pitch glide, and unhurried vowel sustain.',
  },
  {
    id: 'focused',
    index: 8,
    label: 'Thinking / Focused',
    aliases: ['thinking', 'listening', 'talk_thinking', 'talk_focused'],
    valence: 0.0,
    energy: -0.05,
    warmth: -0.05,
    restless: -0.13,
    load: 0.37,
    description: 'Deliberate mid-clause breath pause and steady, measured cadence.',
  },
]);

export interface KiolecVoicePreset {
  id: string;
  label: string;
  aliases: readonly string[];
  rootMidiQ2: number;
  tempoScaleQ6: number;
  warmthTiltQ7: number;
  tractScaleQ6: number;
  description: string;
}

export const KIOLEC_VOICE_PRESETS: readonly KiolecVoicePreset[] = Object.freeze([
  {
    id: 'oliver',
    label: 'Oliver / C4',
    aliases: ['oliver-c4', 'oliver-puppycat-c4', 'puppycat'],
    rootMidiQ2: 100,
    tempoScaleQ6: 46,
    warmthTiltQ7: 70,
    tractScaleQ6: 64,
    description: 'Companion lead voice (277.2 Hz outward / C4 261.6 Hz inner, relaxed 0.72x pacing).',
  },
  {
    id: 'alto',
    label: 'Alto / Bb3',
    aliases: ['alto-bb3', 'default'],
    rootMidiQ2: 88,
    tempoScaleQ6: 64,
    warmthTiltQ7: 64,
    tractScaleQ6: 64,
    description: 'Canonical KLC2 wire default (MIDI 58.0 Bb3 · 233.1 Hz, 1.00x tempo, unity tract).',
  },
  {
    id: 'spec-alto',
    label: 'Relaxed Alto / Bb3',
    aliases: ['spec-alto-bb3'],
    rootMidiQ2: 88,
    tempoScaleQ6: 46,
    warmthTiltQ7: 64,
    tractScaleQ6: 64,
    description: 'Bb3 233.1 Hz root with unhurried 0.72x companion tempo.',
  },
  {
    id: 'soprano',
    label: 'Chibi Soprano / E4',
    aliases: ['pip', 'chibi-e4'],
    rootMidiQ2: 116,
    tempoScaleQ6: 68,
    warmthTiltQ7: 84,
    tractScaleQ6: 74,
    description: 'Small-frame companion voice (E4 · 329.6 Hz, 1.16x compact vocal tract).',
  },
  {
    id: 'baritone',
    label: 'Warm Baritone / D3',
    aliases: ['atlas-d3'],
    rootMidiQ2: 64,
    tempoScaleQ6: 58,
    warmthTiltQ7: 48,
    tractScaleQ6: 56,
    description: 'Low resonant chest register (D3 · 146.8 Hz, 0.88x deeper vocal tract).',
  },
]);

const FACE_ALIAS_MAP: Readonly<Record<string, KiolecFacePreset>> = Object.freeze({
  auto: 'auto',
  neutral: 'neutral',
  idle: 'neutral',
  default: 'neutral',
  happy: 'happy',
  excited: 'happy',
  celebrate: 'happy',
  angry: 'angry',
  curious: 'curious',
  surprised: 'curious',
  surprised_motion: 'curious',
  sad: 'sleepy',
  sad_motion: 'sleepy',
  sleepy: 'sleepy',
  bored: 'sleepy',
  confused: 'confused',
  affectionate: 'affectionate',
  love: 'affectionate',
  cute: 'affectionate',
  focused: 'focused',
  thinking: 'focused',
  listening: 'focused',
});

export function parseFacePreset(name: string | undefined | null): KiolecFacePreset | null {
  if (!name) return null;
  let key = name.trim().toLowerCase();
  if (key.startsWith('talk_')) {
    key = key.slice(5);
  }
  return FACE_ALIAS_MAP[key] ?? null;
}

export function resolveLiveFacePresetIndex(name: string | undefined | null): number {
  const parsed = parseFacePreset(name);
  if (!parsed || parsed === 'auto') return 1; // KIOLEC_NEUTRAL
  return KIOLEC_FACES.indexOf(parsed);
}

export function getVoicePreset(idOrAlias: string): KiolecVoicePreset | undefined {
  const key = idOrAlias.trim().toLowerCase();
  return KIOLEC_VOICE_PRESETS.find(
    p => p.id === key || p.aliases.includes(key),
  );
}

export function kiolecRootHz(rootMidiQ2: number): number {
  return Math.fround(220 * Math.fround(Math.pow(2, Math.fround((rootMidiQ2 - 84) / 48))));
}

const NOTE_NAMES = ['C', 'C#', 'D', 'Eb', 'E', 'F', 'F#', 'G', 'Ab', 'A', 'Bb', 'B'] as const;

export function formatKiolecPitch(rootMidiQ2: number): {
  midi: number;
  hz: number;
  note: string;
  cents: number;
  label: string;
} {
  const q2 = Math.max(0, Math.min(160, Math.round(Number(rootMidiQ2) || 0)));
  const midi = 36 + q2 / 4;
  const nearest = Math.round(midi);
  const cents = Math.round((midi - nearest) * 100);
  const noteName = NOTE_NAMES[((nearest % 12) + 12) % 12]!;
  const octave = Math.floor(nearest / 12) - 1;
  const note = `${noteName}${octave}`;
  const hz = Number(kiolecRootHz(q2).toFixed(2));
  const centsSuffix = cents === 0 ? '' : ` ${cents > 0 ? '+' : ''}${cents}c`;
  return {
    midi,
    hz,
    note,
    cents,
    label: `${note}${centsSuffix} · ${hz.toFixed(1)} Hz`,
  };
}
