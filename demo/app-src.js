/**
 * Kiolec (KLC2) Interactive Static Web Workbench
 *
 * Uses the pure-TypeScript KLC2 engine directly in the browser so encoded packets
 * and 16 kHz Web Audio playback match the embedded C11 reference within <= 1 LSB.
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Gregory Aster
 */

import {
  KIOLEC_FACE_PROFILES,
  KIOLEC_FLAG_INNER_MODE,
  KIOLEC_MAX_CELLS,
  KIOLEC_SAMPLE_RATE_HZ,
  KIOLEC_VOICE_PRESETS,
  encodeKiolec,
  encodeKiolecHex,
  encodeWav16kMono,
  formatKiolecPitch,
  getVoicePreset,
  inspectKiolecPacket,
  parseKiolecPacketInput,
  synthesizeKiolecSamples,
} from './vendor/index.js';

const STUDIO_FACES = [
  { id: 'neutral', label: 'Neutral', glyph: '•_•', inner: false },
  { id: 'happy', label: 'Happy', glyph: '^‿^', inner: false },
  { id: 'angry', label: 'Angry', glyph: '>_<', inner: false },
  { id: 'curious', label: 'Curious', glyph: '◔_◔', inner: false },
  { id: 'sleepy', label: 'Sleepy', glyph: '-_-', inner: false },
  { id: 'confused', label: 'Confused', glyph: '@_@', inner: false },
  { id: 'affectionate', label: 'Affectionate', glyph: '♥‿♥', inner: false },
  { id: 'focused', label: 'Thinking', glyph: '◐_◑', inner: false },
  { id: 'inner', label: 'Inner Murmur', glyph: '⋯_⋯', inner: true },
];

const SAMPLE_PHRASES = {
  greeting: {
    text: "Hey there! I'm running Kiolec v2 right in your browser.",
    voice: 'oliver',
    face: 'happy',
    headerMode: 'pinned',
  },
  curious: {
    text: 'Wait a second... did that entire voice packet fit in forty bytes?',
    voice: 'oliver',
    face: 'curious',
    headerMode: 'auto',
  },
  acronyms: {
    text: "LoRA HTMLParser USA. V2 has 12 servos at 50 Hz in 2026!",
    voice: 'alto',
    face: 'neutral',
    headerMode: 'pinned',
  },
  unicode: {
    text: 'Café — naïve… 🤖 Lossless UTF-8 & 6-bit subwords!',
    voice: 'soprano',
    face: 'affectionate',
    headerMode: 'pinned',
  },
  inner: {
    text: 'Quietly thinking through the next trajectory step.',
    voice: 'oliver',
    face: 'inner',
    headerMode: 'pinned',
  },
};

// DOM Elements
const studioText = document.getElementById('studioText');
const utf8ByteCount = document.getElementById('utf8ByteCount');
const cellCapacityBadge = document.getElementById('cellCapacityBadge');
const byteComparisonText = document.getElementById('byteComparisonText');
const voicePresetSelect = document.getElementById('voicePresetSelect');
const headerModeSelect = document.getElementById('headerModeSelect');
const studioFaceGrid = document.getElementById('studioFaceGrid');
const faceProfileDescription = document.getElementById('faceProfileDescription');
const autoPlayOnFace = document.getElementById('autoPlayOnFace');

const tractSlider = document.getElementById('tractSlider');
const pitchSlider = document.getElementById('pitchSlider');
const tempoSlider = document.getElementById('tempoSlider');
const warmthSlider = document.getElementById('warmthSlider');
const tractReadout = document.getElementById('tractReadout');
const pitchReadout = document.getElementById('pitchReadout');
const tempoReadout = document.getElementById('tempoReadout');
const warmthReadout = document.getElementById('warmthReadout');

const scopeCanvas = document.getElementById('scopeCanvas');
const studioDurationLabel = document.getElementById('studioDurationLabel');
const studioHexOut = document.getElementById('studioHexOut');
const studioBase64Out = document.getElementById('studioBase64Out');

const playStudioBtn = document.getElementById('playStudioBtn');
const stopAudioBtn = document.getElementById('stopAudioBtn');
const downloadWavBtn = document.getElementById('downloadWavBtn');
const downloadKlcBtn = document.getElementById('downloadKlcBtn');
const sendToDecoderBtn = document.getElementById('sendToDecoderBtn');

const decoderInput = document.getElementById('decoderInput');
const decoderStatusBadge = document.getElementById('decoderStatusBadge');
const decoderErrorBanner = document.getElementById('decoderErrorBanner');
const klcDropzone = document.getElementById('klcDropzone');
const klcFileInput = document.getElementById('klcFileInput');
const receiverFaceSelect = document.getElementById('receiverFaceSelect');
const unlockAutoBtn = document.getElementById('unlockAutoBtn');
const receiverOverrideNote = document.getElementById('receiverOverrideNote');
const playDecodedBtn = document.getElementById('playDecodedBtn');
const downloadDecodedWavBtn = document.getElementById('downloadDecodedWavBtn');
const decodedTextOut = document.getElementById('decodedTextOut');
const decodedStatsLabel = document.getElementById('decodedStatsLabel');
const headerHexBytes = document.getElementById('headerHexBytes');
const headerBreakdownGrid = document.getElementById('headerBreakdownGrid');
const cellCountSummary = document.getElementById('cellCountSummary');
const cellsTableBody = document.getElementById('cellsTableBody');

// Workbench State
let selectedFaceId = 'curious';
let currentStudioPacket = new Uint8Array(0);
let currentStudioSamples = new Int16Array(0);
let currentDecodedPacket = null;

// Web Audio & Scope State
let audioCtx = null;
let activeSource = null;
let activeAnalyser = null;
let animFrameId = 0;
let playbackStartedAt = 0;
let playbackDurationSec = 0;
let activeWaveSamples = new Int16Array(0);

function initControls() {
  for (const vp of KIOLEC_VOICE_PRESETS) {
    const opt = document.createElement('option');
    opt.value = vp.id;
    opt.textContent = `${vp.label} (${(vp.tempoScaleQ6 / 64).toFixed(2)}×)`;
    voicePresetSelect.appendChild(opt);
  }
  voicePresetSelect.value = 'oliver';

  for (const f of STUDIO_FACES) {
    const btn = document.createElement('button');
    btn.type = 'button';
    btn.className = 'face-btn';
    btn.dataset.face = f.id;
    btn.innerHTML = `<span class="face-glyph">${f.glyph}</span><span class="face-name">${f.label}</span>`;
    btn.addEventListener('click', () => {
      selectedFaceId = f.id;
      syncFaceButtons();
      rebuildStudioPacket();
      if (autoPlayOnFace.checked) {
        playSamples(currentStudioSamples);
      }
    });
    studioFaceGrid.appendChild(btn);
  }

  for (const f of STUDIO_FACES.filter(x => !x.inner)) {
    const opt = document.createElement('option');
    opt.value = f.id;
    opt.textContent = `Receiver Face: ${f.label} (${f.glyph})`;
    receiverFaceSelect.appendChild(opt);
  }
  receiverFaceSelect.value = 'curious';

  applyVoiceToSliders('oliver');
  syncFaceButtons();
}

function applyVoiceToSliders(voiceId) {
  const vp = getVoicePreset(voiceId);
  if (!vp) return;
  pitchSlider.value = String(vp.rootMidiQ2);
  tempoSlider.value = String(vp.tempoScaleQ6);
  warmthSlider.value = String(vp.warmthTiltQ7);
  tractSlider.value = String(vp.tractScaleQ6);
  updateSliderReadouts();
}

function updateSliderReadouts() {
  const tractQ6 = Number(tractSlider.value);
  const pitchQ2 = Number(pitchSlider.value);
  const tempoQ6 = Number(tempoSlider.value);
  const warmthQ7 = Number(warmthSlider.value);

  tractReadout.textContent = `${(tractQ6 / 64).toFixed(2)}× (Q6 ${tractQ6})`;
  pitchReadout.textContent = formatKiolecPitch(pitchQ2).label;
  tempoReadout.textContent = `${(tempoQ6 / 64).toFixed(2)}× (Q6 ${tempoQ6})`;
  warmthReadout.textContent = `${((warmthQ7 / 128) * 100).toFixed(1)}% (Q7 ${warmthQ7})`;
}

function syncFaceButtons() {
  const buttons = studioFaceGrid.querySelectorAll('.face-btn');
  for (const btn of buttons) {
    const isMatch = btn.dataset.face === selectedFaceId;
    btn.classList.toggle('active', isMatch && selectedFaceId !== 'inner');
    btn.classList.toggle('inner-active', isMatch && selectedFaceId === 'inner');
  }
  if (selectedFaceId === 'inner') {
    faceProfileDescription.textContent =
      'Inner Murmur: Sets KLC2 inner_mode flag (bit 1), drops pitch -1 semitone, slows tempo 0.875×, softens F2 warmth 0.75×, and attenuates glottal edge.';
  } else {
    const prof = KIOLEC_FACE_PROFILES.find(p => p.id === selectedFaceId);
    faceProfileDescription.textContent = prof ? `${prof.label}: ${prof.description}` : '';
  }
}

function computeStudioHeaderOptions() {
  const isInner = selectedFaceId === 'inner';
  const baseFace = isInner ? 'focused' : selectedFaceId;
  const encodeAsAuto = headerModeSelect.value === 'auto';

  let rootMidiQ2 = Number(pitchSlider.value);
  let tempoScaleQ6 = Number(tempoSlider.value);
  let warmthTiltQ7 = Number(warmthSlider.value);
  const tractScaleQ6 = Number(tractSlider.value);
  let flags = 0;

  if (isInner) {
    flags |= KIOLEC_FLAG_INNER_MODE;
    rootMidiQ2 = Math.max(0, Math.min(160, rootMidiQ2 - 4));
    tempoScaleQ6 = Math.max(32, Math.min(128, Math.round(tempoScaleQ6 * 0.875)));
    warmthTiltQ7 = Math.max(0, Math.min(128, Math.round(warmthTiltQ7 * 0.75)));
  }

  const faceIdx = encodeAsAuto
    ? 0
    : Math.max(0, KIOLEC_FACE_PROFILES.findIndex(p => p.id === baseFace));
  const expressiveState = faceIdx << 4;

  return {
    headerOptions: {
      flags,
      rootMidiQ2,
      tempoScaleQ6,
      warmthTiltQ7,
      expressiveState,
      tractScaleQ6,
    },
    liveFace: encodeAsAuto ? baseFace : undefined,
  };
}

function rebuildStudioPacket(pushToDecoder = false) {
  updateSliderReadouts();
  const rawText = studioText.value;
  const utf8Len = new TextEncoder().encode(rawText).length;
  utf8ByteCount.textContent = `${utf8Len} UTF-8 bytes`;

  try {
    const { headerOptions, liveFace } = computeStudioHeaderOptions();
    const packet = encodeKiolec(rawText, headerOptions);
    const info = inspectKiolecPacket(packet, liveFace);
    const samples = synthesizeKiolecSamples(packet, liveFace);

    currentStudioPacket = packet;
    currentStudioSamples = samples;
    activeWaveSamples = samples;

    cellCapacityBadge.textContent = `${info.header.cellCount} / ${KIOLEC_MAX_CELLS} cells`;
    cellCapacityBadge.classList.remove('status-err');

    const ratioFmt = info.pcmBytes > 0
      ? `${Math.round(info.compressionRatio).toLocaleString()}× smaller`
      : 'empty payload';
    byteComparisonText.textContent =
      `${info.packetBytes} B KLC2 vs ${info.pcmBytes.toLocaleString()} B PCM — ${ratioFmt}`;

    studioDurationLabel.textContent =
      `${info.durationMs} ms (${(info.durationMs / 1000).toFixed(2)} s) · ${samples.length.toLocaleString()} samples`;
    studioHexOut.textContent = info.hex;
    studioBase64Out.textContent = info.base64;

    drawWaveformCanvas(samples, -1);

    if (pushToDecoder) {
      decoderInput.value = info.hex;
      if (liveFace) {
        receiverFaceSelect.value = liveFace;
      }
      refreshDecoder();
    }
  } catch (err) {
    cellCapacityBadge.textContent = err && err.code ? err.code : 'ENCODE ERROR';
    cellCapacityBadge.classList.add('status-err');
    studioHexOut.textContent = err instanceof Error ? err.message : String(err);
  }
}

function drawWaveformCanvas(samples, playheadNorm, freqData) {
  const ctx = scopeCanvas.getContext('2d');
  if (!ctx) return;
  const dpr = window.devicePixelRatio || 1;
  const cssW = scopeCanvas.clientWidth || 720;
  const cssH = scopeCanvas.clientHeight || 156;
  if (scopeCanvas.width !== Math.round(cssW * dpr) || scopeCanvas.height !== Math.round(cssH * dpr)) {
    scopeCanvas.width = Math.round(cssW * dpr);
    scopeCanvas.height = Math.round(cssH * dpr);
  }
  ctx.save();
  ctx.scale(dpr, dpr);
  ctx.clearRect(0, 0, cssW, cssH);

  // Subtle grid
  ctx.strokeStyle = 'rgba(46, 66, 96, 0.35)';
  ctx.lineWidth = 1;
  ctx.beginPath();
  ctx.moveTo(0, cssH / 2);
  ctx.lineTo(cssW, cssH / 2);
  for (let x = 0; x < cssW; x += cssW / 8) {
    ctx.moveTo(x, 0);
    ctx.lineTo(x, cssH);
  }
  ctx.stroke();

  // Optional live formant spectrum backdrop (80 Hz .. 3800 Hz) during playback
  if (freqData && freqData.length > 0) {
    const barCount = 44;
    const barW = cssW / barCount;
    ctx.fillStyle = 'rgba(56, 189, 248, 0.19)';
    for (let b = 0; b < barCount; b += 1) {
      const bin = Math.min(freqData.length - 1, Math.floor((b / barCount) * (freqData.length * 0.55)));
      const mag = freqData[bin] / 255;
      const bh = mag * (cssH * 0.85);
      ctx.fillRect(b * barW + 1, cssH - bh, Math.max(1, barW - 2), bh);
    }
  }

  // Utterance waveform envelope
  if (samples && samples.length > 0) {
    const midY = cssH / 2;
    const step = Math.max(1, Math.floor(samples.length / cssW));
    ctx.strokeStyle = '#10b981';
    ctx.lineWidth = 1.35;
    ctx.beginPath();
    for (let px = 0; px < cssW; px += 1) {
      const start = Math.floor((px / cssW) * samples.length);
      const end = Math.min(samples.length, start + step);
      let minV = 0;
      let maxV = 0;
      for (let i = start; i < end; i += 1) {
        const v = samples[i] / 32768;
        if (v < minV) minV = v;
        if (v > maxV) maxV = v;
      }
      ctx.moveTo(px, midY - maxV * (midY * 0.92));
      ctx.lineTo(px, midY - minV * (midY * 0.92));
    }
    ctx.stroke();
  }

  // Moving playhead
  if (playheadNorm >= 0 && playheadNorm <= 1) {
    const px = playheadNorm * cssW;
    ctx.strokeStyle = '#f59e0b';
    ctx.lineWidth = 2;
    ctx.beginPath();
    ctx.moveTo(px, 0);
    ctx.lineTo(px, cssH);
    ctx.stroke();
  }

  ctx.restore();
}

function stopPlayback() {
  if (animFrameId) {
    cancelAnimationFrame(animFrameId);
    animFrameId = 0;
  }
  if (activeSource) {
    try {
      activeSource.stop();
    } catch {
      // ignore
    }
    activeSource.disconnect();
    activeSource = null;
  }
  drawWaveformCanvas(activeWaveSamples, -1);
}

function playSamples(samples) {
  stopPlayback();
  if (!samples || samples.length === 0) return;

  if (!audioCtx) {
    const AudioContextCtor = window.AudioContext || window.webkitAudioContext;
    audioCtx = new AudioContextCtor();
  }
  if (audioCtx.state === 'suspended') {
    audioCtx.resume();
  }

  activeWaveSamples = samples;
  const buffer = audioCtx.createBuffer(1, samples.length, KIOLEC_SAMPLE_RATE_HZ);
  const ch = buffer.getChannelData(0);
  for (let i = 0; i < samples.length; i += 1) {
    ch[i] = samples[i] / 32768;
  }

  const source = audioCtx.createBufferSource();
  source.buffer = buffer;

  const analyser = audioCtx.createAnalyser();
  analyser.fftSize = 512;
  analyser.smoothingTimeConstant = 0.72;

  source.connect(analyser);
  analyser.connect(audioCtx.destination);

  activeSource = source;
  activeAnalyser = analyser;
  playbackStartedAt = audioCtx.currentTime;
  playbackDurationSec = samples.length / KIOLEC_SAMPLE_RATE_HZ;

  const freqBuf = new Uint8Array(analyser.frequencyBinCount);
  const tick = () => {
    if (!activeSource || !audioCtx) return;
    const elapsed = audioCtx.currentTime - playbackStartedAt;
    const norm = playbackDurationSec > 0 ? elapsed / playbackDurationSec : 1;
    if (norm >= 1) {
      drawWaveformCanvas(activeWaveSamples, -1);
      return;
    }
    activeAnalyser.getByteFrequencyData(freqBuf);
    drawWaveformCanvas(activeWaveSamples, norm, freqBuf);
    animFrameId = requestAnimationFrame(tick);
  };

  source.onended = () => {
    if (activeSource === source) {
      activeSource = null;
      drawWaveformCanvas(activeWaveSamples, -1);
    }
  };

  source.start();
  animFrameId = requestAnimationFrame(tick);
}

function triggerDownload(bytes, filename, mimeType) {
  const blob = new Blob([bytes], { type: mimeType });
  const url = URL.createObjectURL(blob);
  const a = document.createElement('a');
  a.href = url;
  a.download = filename;
  document.body.appendChild(a);
  a.click();
  a.remove();
  setTimeout(() => URL.revokeObjectURL(url), 1500);
}

function renderHeaderCard(offsetLabel, name, value) {
  const div = document.createElement('div');
  div.className = 'hdr-cell';
  div.innerHTML =
    `<div class="hdr-offset">byte ${offsetLabel}</div>` +
    `<div class="hdr-name">${name}</div>` +
    `<div class="hdr-val">${value}</div>`;
  return div;
}

function escapeHtml(str) {
  return str
    .replace(/&/g, '&amp;')
    .replace(/</g, '&lt;')
    .replace(/>/g, '&gt;')
    .replace(/"/g, '&quot;');
}

function refreshDecoder() {
  const rawInput = decoderInput.value.trim();
  if (!rawInput) {
    currentDecodedPacket = null;
    decoderStatusBadge.textContent = 'WAITING FOR INPUT';
    decoderStatusBadge.className = 'status-pill capacity-pill';
    decoderErrorBanner.hidden = true;
    decodedTextOut.textContent = '';
    headerBreakdownGrid.innerHTML = '';
    cellsTableBody.innerHTML = '';
    cellCountSummary.textContent = '0 cells';
    return;
  }

  try {
    const packet = parseKiolecPacketInput(rawInput);
    const liveFace = receiverFaceSelect.value;
    const info = inspectKiolecPacket(packet, liveFace);
    currentDecodedPacket = packet;

    decoderStatusBadge.textContent = `VALID KLC2 v${info.header.version}`;
    decoderStatusBadge.className = 'status-pill status-ok';
    decoderErrorBanner.hidden = true;

    decodedTextOut.textContent = info.text;
    const ratioStr = info.pcmBytes > 0 ? ` · ${Math.round(info.compressionRatio).toLocaleString()}× smaller than PCM` : '';
    decodedStatsLabel.textContent =
      `${info.packetBytes} B KLC2 → ${info.textBytes} B UTF-8 · ${info.durationMs} ms${ratioStr}`;

    const hdrHex = Array.from(packet.subarray(0, 12))
      .map(b => b.toString(16).toUpperCase().padStart(2, '0'))
      .join(' ');
    headerHexBytes.textContent = hdrHex;

    const isAuto = info.header.facePresetId === 0;
    unlockAutoBtn.hidden = isAuto;
    if (isAuto) {
      receiverOverrideNote.textContent =
        `Packet header face is Auto (0x00): receiver face "${liveFace}" is actively shaping prosody, pauses, and formant tilt on these exact bytes.`;
    } else {
      receiverOverrideNote.textContent =
        `Packet header pins face="${info.header.facePreset}" (${info.header.facePresetId}). Click "Set byte[10] preset → Auto (0x00)" above to test live receiver face switching on this packet.`;
    }

    headerBreakdownGrid.innerHTML = '';
    headerBreakdownGrid.appendChild(renderHeaderCard('[0..3]', 'magic', '"KLC2" (4B 4C 43 32)'));
    headerBreakdownGrid.appendChild(
      renderHeaderCard(
        '[4]',
        'version_flags',
        `0x${info.header.versionFlagsByte.toString(16).toUpperCase().padStart(2, '0')} · v${info.header.version} · affect=${info.header.affectActive ? 1 : 0} · inner=${info.header.innerMode ? 1 : 0}`,
      ),
    );
    headerBreakdownGrid.appendChild(
      renderHeaderCard('[5]', 'root_midi_q2', `${info.header.rootMidiQ2} (${info.header.rootPitchLabel})`),
    );
    headerBreakdownGrid.appendChild(
      renderHeaderCard('[6]', 'tempo_scale_q6', `${info.header.tempoScaleQ6} (${info.header.tempoMultiplier.toFixed(2)}×)`),
    );
    headerBreakdownGrid.appendChild(
      renderHeaderCard('[7]', 'warmth_tilt_q7', `${info.header.warmthTiltQ7} (${info.header.warmthPercent}% F2)`),
    );
    headerBreakdownGrid.appendChild(
      renderHeaderCard('[8..9]', 'cell_count', `${info.header.cellCount} cells (${info.packedPayloadBytes} B packed)`),
    );
    headerBreakdownGrid.appendChild(
      renderHeaderCard(
        '[10]',
        'expressive_state',
        `0x${info.header.expressiveState.toString(16).toUpperCase().padStart(2, '0')} · face=${info.header.facePreset} · V=${info.header.valenceSlot} A=${info.header.arousalSlot}`,
      ),
    );
    headerBreakdownGrid.appendChild(
      renderHeaderCard('[11]', 'tract_scale_q6', `${info.header.tractScaleQ6} (${info.header.tractMultiplier.toFixed(2)}× tract)`),
    );

    cellCountSummary.textContent = `${info.cells.length} cells · effective face: ${info.header.effectiveFacePreset}`;
    cellsTableBody.innerHTML = info.cells
      .map(
        c =>
          `<tr>` +
          `<td>${c.index}</td>` +
          `<td>${c.cell}</td>` +
          `<td>${c.row}:${c.col}</td>` +
          `<td class="tok-pill">${escapeHtml(c.token)}</td>` +
          `<td>P${c.pitchDegree}</td>` +
          `<td>${c.formantLabel}</td>` +
          `<td>${c.ms} + ${c.pause} ms</td>` +
          `<td>${c.bend >= 0 ? '+' : ''}${c.bend}</td>` +
          `<td class="flag-pill">${c.flagNames.join('|') || '-'}</td>` +
          `</tr>`,
      )
      .join('');
  } catch (err) {
    currentDecodedPacket = null;
    const code = err && err.code ? err.code : 'ERR_CORRUPT';
    decoderStatusBadge.textContent = code;
    decoderStatusBadge.className = 'status-pill status-err';
    decoderErrorBanner.hidden = false;
    decoderErrorBanner.textContent = `${code}: ${err instanceof Error ? err.message : String(err)}`;
  }
}

function handleKlcFile(file) {
  if (!file) return;
  const reader = new FileReader();
  reader.onload = () => {
    const bytes = new Uint8Array(reader.result);
    if (bytes.length >= 4 && bytes[0] === 0x4b && bytes[1] === 0x4c && bytes[2] === 0x43 && bytes[3] === 0x32) {
      decoderInput.value = encodeKiolecHex(bytes);
    } else {
      decoderInput.value = new TextDecoder().decode(bytes).trim();
    }
    refreshDecoder();
  };
  reader.readAsArrayBuffer(file);
}

// Wire up events
initControls();

studioText.addEventListener('input', () => rebuildStudioPacket(false));
voicePresetSelect.addEventListener('change', () => {
  applyVoiceToSliders(voicePresetSelect.value);
  rebuildStudioPacket(false);
});
headerModeSelect.addEventListener('change', () => rebuildStudioPacket(false));
for (const slider of [tractSlider, pitchSlider, tempoSlider, warmthSlider]) {
  slider.addEventListener('input', () => rebuildStudioPacket(false));
}

playStudioBtn.addEventListener('click', () => {
  rebuildStudioPacket(false);
  playSamples(currentStudioSamples);
});
stopAudioBtn.addEventListener('click', () => stopPlayback());

downloadWavBtn.addEventListener('click', () => {
  rebuildStudioPacket(false);
  if (currentStudioSamples.length === 0) return;
  triggerDownload(encodeWav16kMono(currentStudioSamples), 'kiolec-voice.wav', 'audio/wav');
});

downloadKlcBtn.addEventListener('click', () => {
  rebuildStudioPacket(false);
  if (currentStudioPacket.length === 0) return;
  triggerDownload(currentStudioPacket, 'utterance.klc', 'application/octet-stream');
});

sendToDecoderBtn.addEventListener('click', () => rebuildStudioPacket(true));

document.querySelectorAll('.copy-btn').forEach(btn => {
  btn.addEventListener('click', () => {
    const target = document.getElementById(btn.dataset.copy);
    if (!target) return;
    navigator.clipboard?.writeText(target.textContent || '');
    const orig = btn.textContent;
    btn.textContent = 'Copied!';
    setTimeout(() => {
      btn.textContent = orig;
    }, 1100);
  });
});

document.querySelectorAll('[data-sample]').forEach(chip => {
  chip.addEventListener('click', () => {
    const preset = SAMPLE_PHRASES[chip.dataset.sample];
    if (!preset) return;
    studioText.value = preset.text;
    voicePresetSelect.value = preset.voice;
    applyVoiceToSliders(preset.voice);
    headerModeSelect.value = preset.headerMode;
    selectedFaceId = preset.face;
    syncFaceButtons();
    rebuildStudioPacket(true);
    playSamples(currentStudioSamples);
  });
});

decoderInput.addEventListener('input', () => refreshDecoder());
receiverFaceSelect.addEventListener('change', () => {
  refreshDecoder();
  if (currentDecodedPacket) {
    const samples = synthesizeKiolecSamples(currentDecodedPacket, receiverFaceSelect.value);
    playSamples(samples);
  }
});

unlockAutoBtn.addEventListener('click', () => {
  if (!currentDecodedPacket) return;
  const copy = new Uint8Array(currentDecodedPacket);
  copy[10] = copy[10] & 0x0f; // Clear upper nibble (face preset -> 0 = AUTO), preserve affect slots
  decoderInput.value = encodeKiolecHex(copy);
  refreshDecoder();
});

playDecodedBtn.addEventListener('click', () => {
  refreshDecoder();
  if (!currentDecodedPacket) return;
  const samples = synthesizeKiolecSamples(currentDecodedPacket, receiverFaceSelect.value);
  playSamples(samples);
});

downloadDecodedWavBtn.addEventListener('click', () => {
  refreshDecoder();
  if (!currentDecodedPacket) return;
  const samples = synthesizeKiolecSamples(currentDecodedPacket, receiverFaceSelect.value);
  triggerDownload(encodeWav16kMono(samples), 'decoded-packet.wav', 'audio/wav');
});

klcFileInput.addEventListener('change', () => {
  if (klcFileInput.files && klcFileInput.files[0]) {
    handleKlcFile(klcFileInput.files[0]);
  }
});

klcDropzone.addEventListener('dragover', e => {
  e.preventDefault();
  klcDropzone.classList.add('dragover');
});
klcDropzone.addEventListener('dragleave', () => {
  klcDropzone.classList.remove('dragover');
});
klcDropzone.addEventListener('drop', e => {
  e.preventDefault();
  klcDropzone.classList.remove('dragover');
  if (e.dataTransfer && e.dataTransfer.files && e.dataTransfer.files[0]) {
    handleKlcFile(e.dataTransfer.files[0]);
  }
});

window.addEventListener('resize', () => drawWaveformCanvas(activeWaveSamples, -1));

// Initial render: populate both Studio and Decoder panels
rebuildStudioPacket(true);
