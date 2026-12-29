import assert from 'node:assert/strict';
import { execFileSync } from 'node:child_process';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import test from 'node:test';
import { fileURLToPath } from 'node:url';
import {
  KIOLEC_FACES,
  KIOLEC_FACE_PROFILES,
  KIOLEC_FLAG_AFFECT_ACTIVE,
  KIOLEC_FLAG_INNER_MODE,
  KIOLEC_VOICE_PRESETS,
  KiolecCodecError,
  KiolecSynth,
  coalesceKiolec,
  decodeKiolec,
  decodeKiolecBase64,
  encodeKiolec,
  encodeKiolecBase64,
  encodeKiolecHex,
  encodeWav16kMono,
  inspectKiolecPacket,
  kiolecDurationMs,
  resolveKiolecHeaderOptions,
  synthesizeKiolecPcm,
  synthesizeKiolecSamples,
  validateKiolec,
} from '../index.js';

const THIS_DIR = path.dirname(fileURLToPath(import.meta.url));
const REPO_ROOT = path.resolve(THIS_DIR, '..', '..');
const FIXTURE_PATH = path.join(REPO_ROOT, 'fixtures', 'kiolec-v2-vectors.json');
const C_CLI_BIN = path.join(REPO_ROOT, 'c', 'build', 'kiolec');

interface GoldenSyllable {
  pitch_degree: number;
  formant: number;
  cell: number;
  flags: number;
  ms: number;
  bend: number;
  pause: number;
}

interface GoldenVector {
  name: string;
  text: string;
  header: {
    flags: number;
    root_midi_q2: number;
    tempo_scale_q6: number;
    warmth_tilt_q7: number;
    expressive_state: number;
    tract_scale_q6: number;
  };
  expected_packet_hex: string;
  expected_packet_base64: string;
  expected_packet_bytes: number;
  expected_cell_count: number;
  expected_duration_ms: number;
  expected_pcm_samples: number;
  expected_pcm_peak_abs: number;
  expected_syllables: GoldenSyllable[];
}

const fixtureDoc = JSON.parse(fs.readFileSync(FIXTURE_PATH, 'utf8')) as {
  version: number;
  vectors: GoldenVector[];
};

test('KLC2 pure TypeScript codec, coalescer, and float32 synth match all 8 golden vectors', () => {
  assert.equal(fixtureDoc.version, 2);
  assert.equal(fixtureDoc.vectors.length, 8);

  for (const vec of fixtureDoc.vectors) {
    const packet = encodeKiolec(vec.text, {
      flags: vec.header.flags,
      expressiveState: vec.header.expressive_state,
      tractScaleQ6: vec.header.tract_scale_q6,
      rootMidiQ2: vec.header.root_midi_q2,
      tempoScaleQ6: vec.header.tempo_scale_q6,
      warmthTiltQ7: vec.header.warmth_tilt_q7,
    });

    assert.equal(packet.length, vec.expected_packet_bytes, `${vec.name}: packet byte length`);
    assert.equal(encodeKiolecHex(packet), vec.expected_packet_hex, `${vec.name}: bit-exact packet hex`);
    assert.equal(encodeKiolecBase64(packet), vec.expected_packet_base64, `${vec.name}: RFC 4648 base64`);
    assert.deepEqual(decodeKiolecBase64(vec.expected_packet_base64), packet, `${vec.name}: base64 round-trip`);

    const decoded = decodeKiolec(packet);
    assert.equal(decoded.text, vec.text, `${vec.name}: lossless UTF-8 round-trip`);
    assert.equal(decoded.header.cellCount, vec.expected_cell_count, `${vec.name}: cellCount`);
    assert.equal(decoded.header.flags, vec.header.flags);
    assert.equal(decoded.header.rootMidiQ2, vec.header.root_midi_q2);
    assert.equal(decoded.header.tempoScaleQ6, vec.header.tempo_scale_q6);
    assert.equal(decoded.header.warmthTiltQ7, vec.header.warmth_tilt_q7);
    assert.equal(decoded.header.expressiveState, vec.header.expressive_state);
    assert.equal(decoded.header.tractScaleQ6, vec.header.tract_scale_q6);

    const coalesced = coalesceKiolec(packet);
    assert.equal(coalesced.durationMs, vec.expected_duration_ms, `${vec.name}: deterministic durationMs`);
    assert.equal(kiolecDurationMs(packet), vec.expected_duration_ms);
    assert.deepEqual(
      coalesced.syllables.map(s => ({
        pitch_degree: s.pitchDegree,
        formant: s.formant,
        cell: s.cell,
        flags: s.flags,
        ms: s.ms,
        bend: s.bend,
        pause: s.pause,
      })),
      vec.expected_syllables,
      `${vec.name}: coalesced syllable frames`,
    );

    const samples = synthesizeKiolecSamples(packet);
    assert.equal(samples.length, vec.expected_pcm_samples, `${vec.name}: PCM sample count`);
    let peakAbs = 0;
    for (let i = 0; i < samples.length; i += 1) {
      const a = Math.abs(samples[i]!);
      if (a > peakAbs) peakAbs = a;
    }
    assert.ok(
      Math.abs(peakAbs - vec.expected_pcm_peak_abs) <= 1,
      `${vec.name}: peak_abs ${peakAbs} vs expected ${vec.expected_pcm_peak_abs} (> 1 LSB)`,
    );

    // Arbitrary 73-sample streaming chunk invariance vs full-buffer render
    const chunkedSynth = new KiolecSynth(packet);
    const chunkedOut = new Int16Array(samples.length);
    let offset = 0;
    while (!chunkedSynth.finished) {
      const n = chunkedSynth.renderInto(chunkedOut, offset, 73);
      if (n === 0) break;
      offset += n;
    }
    assert.equal(offset, samples.length, `${vec.name}: 73-sample chunked total length`);
    assert.deepEqual(chunkedOut, samples, `${vec.name}: 16-sample control-grid chunk invariance`);
  }
});

test('Pure TypeScript float32 synth matches C11 reference binary sample-by-sample within <= 1 LSB', (t) => {
  if (!fs.existsSync(C_CLI_BIN)) {
    t.skip('C11 reference CLI binary has not been built yet');
    return;
  }

  const tmpDir = fs.mkdtempSync(path.join(os.tmpdir(), 'kiolec-parity-'));
  try {
    // 1. Check all 8 golden vectors sample-for-sample against C11
    for (const vec of fixtureDoc.vectors) {
      const wavPath = path.join(tmpDir, `${vec.name}.wav`);
      execFileSync(C_CLI_BIN, ['render', '--hex', vec.expected_packet_hex, '-o', wavPath, '-q']);
      const cWav = fs.readFileSync(wavPath);
      const cPcm = new Uint8Array(cWav.buffer, cWav.byteOffset + 44, cWav.byteLength - 44);
      const tsPcm = synthesizeKiolecPcm(Buffer.from(vec.expected_packet_hex, 'hex'));

      assert.equal(tsPcm.byteLength, cPcm.byteLength, `${vec.name}: PCM byte length vs C11`);
      const tsView = new DataView(tsPcm.buffer, tsPcm.byteOffset, tsPcm.byteLength);
      const cView = new DataView(cPcm.buffer, cPcm.byteOffset, cPcm.byteLength);

      let maxDiff = 0;
      for (let off = 0; off < tsPcm.byteLength; off += 2) {
        const diff = Math.abs(tsView.getInt16(off, true) - cView.getInt16(off, true));
        if (diff > maxDiff) maxDiff = diff;
      }
      assert.ok(
        maxDiff <= 1,
        `${vec.name}: pure-TS vs C11 max sample diff ${maxDiff} exceeds 1 LSB`,
      );
    }

    // 2. Check all face expressions + innerMode + voice presets sample-for-sample against C11
    for (const face of KIOLEC_FACES) {
      const pkt = encodeKiolec(
        'Testing every expressive face profile in pure TypeScript!',
        resolveKiolecHeaderOptions({ voice: 'oliver', facePreset: face }, { innerMode: face === 'focused' }),
      );
      const wavPath = path.join(tmpDir, `face_${face}.wav`);
      execFileSync(C_CLI_BIN, ['render', '--hex', encodeKiolecHex(pkt), '-o', wavPath, '-q']);
      const cWav = fs.readFileSync(wavPath);
      const cView = new DataView(cWav.buffer, cWav.byteOffset + 44, cWav.byteLength - 44);
      const tsSamples = synthesizeKiolecSamples(pkt);

      assert.equal(tsSamples.length * 2, cView.byteLength, `face=${face}: byte length vs C11`);
      let maxDiff = 0;
      for (let i = 0; i < tsSamples.length; i += 1) {
        const diff = Math.abs(tsSamples[i]! - cView.getInt16(i * 2, true));
        if (diff > maxDiff) maxDiff = diff;
      }
      assert.ok(maxDiff <= 1, `face=${face}: pure-TS vs C11 max diff ${maxDiff} > 1 LSB`);
    }
  } finally {
    fs.rmSync(tmpDir, { recursive: true, force: true });
  }
});

test('KLC2 validator rejects corrupt magic, trailing padding bits, bad escapes, and invalid UTF-8', () => {
  const valid = encodeKiolec('Hello Kiolec!');
  assert.equal(decodeKiolec(valid).text, 'Hello Kiolec!');

  const badMagic = new Uint8Array(valid);
  badMagic[0] = 0x58;
  assert.throws(
    () => validateKiolec(badMagic),
    (e: unknown) => e instanceof KiolecCodecError && e.code === 'ERR_HEADER',
  );

  const oneCell = encodeKiolec('a');
  const badTail = new Uint8Array(oneCell);
  badTail[badTail.length - 1]! |= 0x01;
  assert.throws(
    () => validateKiolec(badTail),
    (e: unknown) => e instanceof KiolecCodecError && e.code === 'ERR_CORRUPT',
  );

  assert.throws(
    () => encodeKiolec(new Uint8Array([0xc0, 0xaf])),
    (e: unknown) => e instanceof KiolecCodecError && e.code === 'ERR_UTF8',
  );
  assert.throws(
    () => encodeKiolec('bad-\ud800-surrogate'),
    (e: unknown) => e instanceof KiolecCodecError && e.code === 'ERR_UTF8',
  );
  assert.throws(() => decodeKiolecBase64('S0xD MRBYQEAAAA=='), KiolecCodecError);
});

test('inspectKiolecPacket, encodeWav16kMono, presets, and auto-face override work end-to-end', () => {
  assert.ok(KIOLEC_VOICE_PRESETS.some(v => v.id === 'oliver'));
  assert.ok(KIOLEC_VOICE_PRESETS.some(v => v.id === 'alto'));
  assert.equal(KIOLEC_FACE_PROFILES.length, 9);

  const hdr = resolveKiolecHeaderOptions(
    { voice: 'oliver', facePreset: 'thinking', tractScale: 1.1 },
    { innerMode: true, affect: { valence: 0.5, arousal: 0.7 } },
  );
  assert.equal(hdr.flags, KIOLEC_FLAG_AFFECT_ACTIVE | KIOLEC_FLAG_INNER_MODE);

  const pkt = encodeKiolec('Hey there! Checking inspection.', hdr);
  const info = inspectKiolecPacket(encodeKiolecHex(pkt));
  assert.equal(info.text, 'Hey there! Checking inspection.');
  assert.equal(info.header.facePreset, 'focused');
  assert.equal(info.header.innerMode, true);
  assert.equal(info.header.affectActive, true);
  assert.ok(info.compressionRatio > 500);

  const wav = encodeWav16kMono(synthesizeKiolecSamples(pkt));
  assert.equal(new TextDecoder().decode(wav.subarray(0, 4)), 'RIFF');
  assert.equal(new TextDecoder().decode(wav.subarray(8, 12)), 'WAVE');
  const view = new DataView(wav.buffer, wav.byteOffset, wav.byteLength);
  assert.equal(view.getUint16(22, true), 1); // mono
  assert.equal(view.getUint32(24, true), 16_000); // 16 kHz
  assert.equal(view.getUint16(34, true), 16); // 16-bit

  // Auto packet follows live receiver face while explicit packet stays pinned
  const autoPkt = encodeKiolec('Hey Greg!', resolveKiolecHeaderOptions({ facePreset: 'auto' }));
  const happyPkt = encodeKiolec('Hey Greg!', resolveKiolecHeaderOptions({ facePreset: 'happy' }));
  assert.deepEqual(synthesizeKiolecPcm(autoPkt, 'talk_happy'), synthesizeKiolecPcm(happyPkt));
  assert.deepEqual(synthesizeKiolecPcm(happyPkt, 'angry'), synthesizeKiolecPcm(happyPkt));
  assert.notDeepEqual(synthesizeKiolecPcm(autoPkt, 'angry'), synthesizeKiolecPcm(happyPkt));
});
