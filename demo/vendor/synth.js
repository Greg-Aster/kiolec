/**
 * Kiolec v2 ("KLC2") Pure TypeScript 16 kHz Formant Synthesizer & WAV Encoder
 *
 * Mirrors `c/src/kiolec.c` (`kiolec_synth_init`, `kiolec_synth_face`, `kiolec_synth_render`)
 * in IEEE-754 float32 (`Math.fround`) for `<= 1 LSB` sample-by-sample parity with C11
 * across browsers, Workers, and Node with zero native compiler or addon dependencies.
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Gregory Aster
 */
import { KIOLEC_FLAG_INNER_MODE, KIOLEC_HEADER_BYTES, KIOLEC_SAMPLE_RATE_HZ, validateKiolec, } from './codec.js';
import { MANNER_BREATH, MANNER_BUZZ, MANNER_DENTAL, MANNER_HISS, MANNER_LIQUID, MANNER_NASAL, MANNER_PALATAL, MANNER_STOP, SYL_BREAK, SYL_CODA, SYL_CONSONANT, SYL_END, SYL_PAYLOAD, SYL_SIGN, SYL_STRESS, SYL_VOWEL, TRACT_LOCI, applyPhraseProsody, embeddedConsonant, planKiolecSyllables, } from './coalescer.js';
import { kiolecRootHz, resolveLiveFacePresetIndex } from './presets.js';
const f32 = Math.fround;
const PI_F = f32(3.14159265358979323846);
const TWO_PI_F = f32(2 * PI_F);
const FS_F = f32(KIOLEC_SAMPLE_RATE_HZ);
const FORMANTS = Object.freeze([
    /* 0: /a/ ("ah") */ { f1Hz: f32(730), bw1Hz: f32(90), f2Hz: f32(1090), bw2Hz: f32(110), g2Gain: f32(0.65) },
    /* 1: /e/ ("eh") */ { f1Hz: f32(530), bw1Hz: f32(80), f2Hz: f32(1840), bw2Hz: f32(120), g2Gain: f32(0.58) },
    /* 2: /i/ ("ee") */ { f1Hz: f32(290), bw1Hz: f32(70), f2Hz: f32(2250), bw2Hz: f32(130), g2Gain: f32(0.50) },
    /* 3: /o/ ("oh") */ { f1Hz: f32(450), bw1Hz: f32(80), f2Hz: f32(850), bw2Hz: f32(100), g2Gain: f32(0.55) },
    /* 4: /u/ ("oo") */ { f1Hz: f32(320), bw1Hz: f32(75), f2Hz: f32(890), bw2Hz: f32(100), g2Gain: f32(0.42) },
    /* 5: /@/ ("uh") */ { f1Hz: f32(500), bw1Hz: f32(85), f2Hz: f32(1500), bw2Hz: f32(120), g2Gain: f32(0.52) },
    /* 6: /m/ (hum)  */ { f1Hz: f32(280), bw1Hz: f32(65), f2Hz: f32(1150), bw2Hz: f32(140), g2Gain: f32(0.22) },
    /* 7: /n/ (glide)*/ { f1Hz: f32(320), bw1Hz: f32(70), f2Hz: f32(1620), bw2Hz: f32(140), g2Gain: f32(0.28) },
]);
const PENTATONIC_RATIOS = new Float32Array([
    1.00000000, // +0  st
    1.12246205, // +2  st
    1.25992105, // +4  st
    1.49830708, // +7  st
    1.68179283, // +9  st
    2.00000000, // +12 st
    2.24492410, // +14 st
    2.51984210, // +16 st
]);
function updateBiquadCoeffs(fcHzInput, bwHzInput) {
    let fc = f32(fcHzInput);
    if (fc < f32(120))
        fc = f32(120);
    if (fc > f32(3600))
        fc = f32(3600);
    let bw = f32(bwHzInput);
    if (bw < f32(40))
        bw = f32(40);
    const r = f32(Math.exp(f32(f32(-PI_F * bw) / FS_F)));
    const r2 = f32(r * r);
    const theta = f32(f32(TWO_PI_F * fc) / FS_F);
    const a1 = f32(f32(f32(-2) * r) * f32(Math.cos(theta)));
    const a2 = r2;
    const b0 = f32(f32(0.5) * f32(f32(1) - r2));
    return { b0, a1, a2 };
}
function polyblep(t, dt) {
    if (dt <= 0)
        return 0;
    if (t < dt) {
        const x = f32(t / dt);
        return f32(f32(f32(x + x) - f32(x * x)) - f32(1));
    }
    if (t > f32(f32(1) - dt)) {
        const x = f32(f32(t - f32(1)) / dt);
        return f32(f32(f32(x * x) + x) + f32(x + f32(1)));
    }
    return 0;
}
function lroundf(val) {
    const vf = f32(val);
    return vf >= 0 ? Math.floor(vf + 0.5) : -Math.floor(-vf + 0.5);
}
export class KiolecSynth {
    header;
    syllables;
    durationMs;
    totalSamples;
    packed;
    currentSyllable = 0;
    syllableSamplePos = 0;
    totalSamplesRendered = 0;
    lfsr = 0xa1e410c1 >>> 0;
    initializedVoice = false;
    _finished;
    livePreset = 1;
    tract = f32(1);
    edge = f32(0.38);
    pitchAlpha = f32(0.0048);
    low = f32(0);
    mid = f32(0);
    attack = f32(0.014);
    rootHz;
    warmthScale = f32(1);
    gainScale;
    phase1 = f32(0);
    phase2 = f32(0);
    vibPhase = f32(0);
    currentF0 = f32(0);
    currentF1 = f32(0);
    currentBw1 = f32(0);
    currentF2 = f32(0);
    currentBw2 = f32(0);
    currentG2 = f32(0);
    currentEnv = f32(0);
    b0_1 = f32(0);
    a1_1 = f32(0);
    a2_1 = f32(0);
    z1_1 = f32(0);
    z2_1 = f32(0);
    b0_2 = f32(0);
    a1_2 = f32(0);
    a2_2 = f32(0);
    z1_2 = f32(0);
    z2_2 = f32(0);
    constructor(packet, face) {
        this.header = validateKiolec(packet);
        this.packed = packet.slice(KIOLEC_HEADER_BYTES);
        this._finished = this.header.cellCount === 0;
        this.syllables = planKiolecSyllables(this.packed, 0, this.header);
        const prosody = applyPhraseProsody(this.header, this.header.expressiveState >>> 4, this.syllables);
        this.durationMs = prosody.durationMs;
        this.totalSamples = this.durationMs * 16;
        this.applyVoiceParams(prosody.voice);
        this.rootHz = kiolecRootHz(this.header.rootMidiQ2);
        this.gainScale = (this.header.flags & KIOLEC_FLAG_INNER_MODE) !== 0 ? f32(0.72) : f32(1);
        const bq1 = updateBiquadCoeffs(500, 90);
        this.b0_1 = bq1.b0;
        this.a1_1 = bq1.a1;
        this.a2_1 = bq1.a2;
        const bq2 = updateBiquadCoeffs(1500, 120);
        this.b0_2 = bq2.b0;
        this.a1_2 = bq2.a1;
        this.a2_2 = bq2.a2;
        if (face !== undefined) {
            this.setFace(face);
        }
    }
    applyVoiceParams(v) {
        this.livePreset = v.livePreset;
        this.tract = v.tract;
        this.edge = v.edge;
        this.attack = v.attack;
        this.pitchAlpha = v.pitchAlpha;
        this.warmthScale = v.warmthScale;
    }
    get finished() {
        return this._finished;
    }
    setFace(expression) {
        if (this._finished || (this.header.expressiveState >>> 4) !== 0) {
            return;
        }
        const preset = resolveLiveFacePresetIndex(expression);
        if (this.livePreset === preset) {
            return;
        }
        const current = this.currentSyllable < this.syllables.length
            ? { ...this.syllables[this.currentSyllable] }
            : undefined;
        this.syllables = planKiolecSyllables(this.packed, 0, this.header);
        const prosody = applyPhraseProsody(this.header, preset, this.syllables, {
            totalSamplesRendered: this.totalSamplesRendered,
            syllableSamplePos: this.syllableSamplePos,
            currentSyllable: this.currentSyllable,
        });
        this.applyVoiceParams(prosody.voice);
        if (this.syllableSamplePos > 0 && current) {
            const now = this.syllables[this.currentSyllable];
            const adjustment = now.ms + now.pause - current.ms - current.pause;
            now.ms = current.ms;
            now.pause = current.pause;
            if (this.currentSyllable + 1 < this.syllables.length) {
                const last = this.syllables[this.syllables.length - 1];
                last.pause = (last.pause + (((adjustment % 20) + 20) % 20)) & 0xff;
            }
        }
        let totalMs = Math.trunc((this.totalSamplesRendered - this.syllableSamplePos) / 16);
        for (let i = this.currentSyllable; i < this.syllables.length; i += 1) {
            totalMs += this.syllables[i].ms + this.syllables[i].pause;
        }
        this.durationMs = totalMs;
        this.totalSamples = totalMs * 16;
    }
    renderInto(out, outOffset, maxSamples) {
        if (maxSamples <= 0 || this._finished)
            return 0;
        let written = 0;
        const sylCount = this.syllables.length;
        while (written < maxSamples && this.currentSyllable < sylCount) {
            const syl = this.syllables[this.currentSyllable];
            const active = syl.ms * 16;
            const sylTotalSamples = active + syl.pause * 16;
            const offset = this.syllableSamplePos;
            const subOffset = offset & 15;
            let chunk = 16 - subOffset;
            if (chunk > sylTotalSamples - offset)
                chunk = sylTotalSamples - offset;
            if (chunk > maxSamples - written)
                chunk = maxSamples - written;
            const c = syl.cell;
            const t = f32(f32(offset - subOffset + 8) / f32(active));
            let isRest = offset >= active;
            const vowel = (syl.flags & SYL_VOWEL) !== 0;
            const sign = (syl.flags & (SYL_SIGN | SYL_BREAK | SYL_PAYLOAD)) !== 0;
            let id = -1;
            let w = f32(0);
            if ((syl.flags & SYL_CONSONANT) !== 0) {
                id = c;
                w = f32(1);
            }
            if (vowel && !isRest) {
                const end = t > f32(0.5);
                id = embeddedConsonant(c, end);
                if (id >= 0) {
                    const locus = TRACT_LOCI[id];
                    const span = end ? f32(f32(1) - t) : t;
                    w = Math.max(f32(0), f32(f32(1) - f32(f32(span * f32(syl.ms)) / f32(locus.ms))));
                }
            }
            const place = id >= 0 ? TRACT_LOCI[id] : undefined;
            const manner = place ? place.manner : -1;
            const fp = FORMANTS[syl.formant];
            let f1 = fp.f1Hz;
            let f2 = fp.f2Hz;
            let gain = (syl.flags & SYL_STRESS) !== 0 ? f32(0.96) : f32(0.84);
            let noise = f32(0);
            let bend = f32(f32(f32(1) + f32(f32(0.005) * syl.bend)) +
                f32(f32(0.0012) * (((c * 19) % 31) - 15)));
            if (vowel) {
                bend = f32(bend + f32(f32(0.022) * f32(t - f32(0.5))));
                if ((syl.flags & SYL_END) !== 0) {
                    bend = f32(bend + f32(f32(f32(0.004) * syl.bend) * f32(t - f32(0.5))));
                }
            }
            if (sign) {
                gain = f32(0.085);
                f1 = f32(f32(280) + f32(2 * c));
                f2 = f32(f32(900) + f32(18 * c));
                noise = f32(0.014);
                bend = f32(bend + f32(f32(0.001) * (c - 32)));
                if ((syl.flags & SYL_BREAK) !== 0 && offset >= 256) {
                    isRest = true;
                }
            }
            else if (place) {
                f1 = f32(f1 + f32(w * f32(place.f1 - f1)));
                f2 = f32(f2 + f32(w * f32(place.f2 - f2)));
                const local = (syl.flags & SYL_CONSONANT) !== 0 ? t : f32(f32(1) - w);
                const release = (syl.flags & SYL_CODA) !== 0 ? f32(0.65) : f32(0.29);
                const burst = Math.max(f32(0), f32(f32(1) - f32(Math.abs(f32(local - release)) * f32(4.5))));
                let voice = f32(0.45);
                switch (manner) {
                    case MANNER_STOP:
                        voice = f32(0.075);
                        noise = f32(f32(0.15) * burst);
                        break;
                    case MANNER_BUZZ:
                        voice = f32(0.37);
                        noise = f32(f32(0.070) * burst);
                        break;
                    case MANNER_HISS:
                        voice = c === 41 ? f32(0.37) : f32(0.09);
                        noise = c === 37 ? f32(f32(0.063) + f32(f32(0.080) * burst)) : f32(0.083);
                        break;
                    case MANNER_DENTAL:
                        voice = c === 38 ? f32(0.39) : f32(0.18);
                        noise = f32(0.084);
                        break;
                    case MANNER_NASAL:
                        voice = f32(0.66);
                        break;
                    case MANNER_LIQUID:
                        voice = f32(0.77);
                        break;
                    case MANNER_PALATAL:
                        voice = f32(0.68);
                        noise = c === 31 ? f32(0.052) : f32(0.006);
                        break;
                    case MANNER_BREATH:
                        voice = f32(0.24);
                        noise = f32(0.095);
                        break;
                    default:
                        break;
                }
                gain = f32(gain *
                    f32(f32(1) -
                        f32(f32(w * f32(f32(1) - voice)) *
                            f32(f32(0.62) + f32(f32(0.38) * this.edge)))));
                noise = f32(noise * w);
                bend = f32(bend +
                    f32(f32(f32(0.035) * w) *
                        ((syl.flags & SYL_CODA) !== 0 ? f32(-1) : f32(1))));
            }
            if (isRest) {
                gain = f32(0);
                noise = f32(0);
            }
            const targetF0 = f32(f32(this.rootHz * PENTATONIC_RATIOS[syl.pitchDegree]) * bend);
            f1 = f32(f1 * this.tract);
            f2 = f32(f2 * this.tract);
            const targetG2 = f32(f32(fp.g2Gain * this.warmthScale) *
                (manner === MANNER_NASAL ? f32(0.36) : f32(1)));
            if (!this.initializedVoice) {
                this.currentF0 = targetF0;
                this.currentF1 = f1;
                this.currentF2 = f2;
                this.currentBw1 = fp.bw1Hz;
                this.currentBw2 = fp.bw2Hz;
                this.currentG2 = targetG2;
                this.initializedVoice = true;
            }
            if (subOffset === 0) {
                const bq1 = updateBiquadCoeffs(this.currentF1, this.currentBw1);
                this.b0_1 = bq1.b0;
                this.a1_1 = bq1.a1;
                this.a2_1 = bq1.a2;
                const bq2 = updateBiquadCoeffs(this.currentF2, this.currentBw2);
                this.b0_2 = bq2.b0;
                this.a1_2 = bq2.a1;
                this.a2_2 = bq2.a2;
            }
            for (let n = 0; n < chunk; n += 1) {
                const pos = this.syllableSamplePos + n;
                const rem = sylTotalSamples - pos;
                const targetEnv = gain;
                if (!isRest) {
                    this.currentF0 = f32(this.currentF0 + f32(this.pitchAlpha * f32(targetF0 - this.currentF0)));
                    this.currentF1 = f32(this.currentF1 + f32(f32(0.010) * f32(f1 - this.currentF1)));
                    this.currentF2 = f32(this.currentF2 + f32(f32(0.010) * f32(f2 - this.currentF2)));
                    this.currentBw1 = f32(this.currentBw1 + f32(f32(0.006) * f32(fp.bw1Hz - this.currentBw1)));
                    this.currentBw2 = f32(this.currentBw2 + f32(f32(0.006) * f32(fp.bw2Hz - this.currentBw2)));
                    this.currentG2 = f32(this.currentG2 + f32(f32(0.008) * f32(targetG2 - this.currentG2)));
                }
                const envAlpha = targetEnv > this.currentEnv ? this.attack : f32(0.018);
                this.currentEnv = f32(this.currentEnv + f32(envAlpha * f32(targetEnv - this.currentEnv)));
                let vibDepth = f32(0);
                if (!isRest && pos > 1440) {
                    const ramp = f32((pos - 1440) / 800);
                    vibDepth = f32(f32(0.007) * (ramp > f32(1) ? f32(1) : ramp));
                }
                this.vibPhase = f32(this.vibPhase + f32(f32(5.4) / FS_F));
                if (this.vibPhase >= f32(1)) {
                    this.vibPhase = f32(this.vibPhase - f32(1));
                }
                const baseF = this.currentF0 > f32(60) ? this.currentF0 : f32(220);
                const fInst = f32(baseF *
                    f32(f32(1) + f32(vibDepth * f32(Math.sin(f32(TWO_PI_F * this.vibPhase))))));
                const dt1 = f32(fInst / FS_F);
                const dt2 = f32(f32(fInst * f32(1.0035)) / FS_F);
                this.phase1 = f32(this.phase1 + dt1);
                if (this.phase1 >= f32(1))
                    this.phase1 = f32(this.phase1 - f32(1));
                this.phase2 = f32(this.phase2 + dt2);
                if (this.phase2 >= f32(1))
                    this.phase2 = f32(this.phase2 - f32(1));
                const oscSaw = f32(f32(f32(2 * this.phase1) - f32(1)) - polyblep(this.phase1, dt1));
                const fundSin = f32(Math.sin(f32(TWO_PI_F * this.phase1)));
                const tri2 = f32(f32(f32(4) * Math.abs(f32(this.phase2 - f32(0.5)))) - f32(1));
                const oscWarm = f32(fundSin + f32(f32(0.35) * tri2));
                let air = f32(0);
                if (noise > 0) {
                    let z = this.lfsr >>> 0;
                    z = (z ^ (z << 13)) >>> 0;
                    z = (z ^ (z >>> 17)) >>> 0;
                    z = (z ^ (z << 5)) >>> 0;
                    this.lfsr = z;
                    const white = f32(f32((z & 65535) / 32768) - f32(1));
                    this.low = f32(this.low + f32(f32(0.18) * f32(white - this.low)));
                    this.mid = f32(this.mid + f32(f32(0.65) * f32(white - this.mid)));
                    let color = f32(this.mid - this.low);
                    if (manner === MANNER_HISS || id === 36) {
                        color = f32(white - f32(f32(0.85) * this.mid));
                    }
                    else if (id === 33 || id === 16) {
                        color = f32(f32(1.6) * this.low);
                    }
                    else if (manner === MANNER_BREATH) {
                        color = this.mid;
                    }
                    else if (manner === MANNER_DENTAL) {
                        color = f32(white - this.mid);
                    }
                    let distance = pos < active - pos ? pos : active - pos;
                    if ((syl.flags & SYL_BREAK) !== 0 && pos < 256 && 256 - pos < distance) {
                        distance = 256 - pos;
                    }
                    const rampEdge = distance < 64 ? f32(distance / 64) : f32(1);
                    air = f32(f32(f32(noise * color) * this.edge) * rampEdge);
                }
                const excitation = f32(f32(f32(f32(0.55) * oscSaw) + f32(f32(0.45) * oscWarm)) +
                    f32(air * f32(1.6)));
                const y1 = f32(f32(this.b0_1 * excitation) + this.z1_1);
                this.z1_1 = f32(f32(-this.a1_1 * y1) + this.z2_1);
                this.z2_1 = f32(f32(-this.b0_1 * excitation) - f32(this.a2_1 * y1));
                const y2 = f32(f32(this.b0_2 * excitation) + this.z1_2);
                this.z1_2 = f32(f32(-this.a1_2 * y2) + this.z2_2);
                this.z2_2 = f32(f32(-this.b0_2 * excitation) - f32(this.a2_2 * y2));
                const formantSum = f32(f32(f32(f32(1.15) * y1) + f32(this.currentG2 * y2)) +
                    f32(f32(0.20) * fundSin));
                const voicedMix = f32(f32(f32(this.currentEnv * this.gainScale) * formantSum) +
                    f32(this.gainScale * air));
                const preClip = f32(voicedMix * f32(1.45));
                const clipped = f32(preClip / f32(f32(1) + f32(f32(0.45) * Math.abs(preClip))));
                let pcm = lroundf(f32(clipped * f32(28000)));
                if (pcm > 32767)
                    pcm = 32767;
                if (pcm < -32768)
                    pcm = -32768;
                if (this.currentSyllable + 1 === sylCount && rem < 112) {
                    pcm = Math.trunc((pcm * rem) / 112);
                }
                out[outOffset + written + n] = pcm;
            }
            written += chunk;
            this.syllableSamplePos += chunk;
            this.totalSamplesRendered += chunk;
            if (this.syllableSamplePos >= sylTotalSamples) {
                this.syllableSamplePos = 0;
                this.currentSyllable += 1;
            }
        }
        if (this.currentSyllable >= sylCount) {
            this._finished = true;
        }
        return written;
    }
}
export function synthesizeKiolecSamples(packet, face) {
    const synth = new KiolecSynth(packet, face);
    if (synth.totalSamples === 0)
        return new Int16Array(0);
    const samples = new Int16Array(synth.totalSamples);
    const written = synth.renderInto(samples, 0, synth.totalSamples);
    return written === samples.length ? samples : samples.subarray(0, written);
}
export function synthesizeKiolecPcm(packet, face) {
    const samples = synthesizeKiolecSamples(packet, face);
    const pcm = new Uint8Array(samples.length * 2);
    const view = new DataView(pcm.buffer);
    for (let i = 0; i < samples.length; i += 1) {
        view.setInt16(i * 2, samples[i], true);
    }
    return pcm;
}
export function synthesizeKiolecFloat32(packet, face) {
    const samples = synthesizeKiolecSamples(packet, face);
    const out = new Float32Array(samples.length);
    for (let i = 0; i < samples.length; i += 1) {
        out[i] = samples[i] / 32768;
    }
    return out;
}
export function encodeWav16kMono(pcmOrSamples, sampleRateHz = KIOLEC_SAMPLE_RATE_HZ) {
    const pcmBytes = pcmOrSamples instanceof Int16Array
        ? pcmOrSamples.length * 2
        : pcmOrSamples.byteLength;
    const wav = new Uint8Array(44 + pcmBytes);
    const view = new DataView(wav.buffer);
    // RIFF chunk descriptor
    wav[0] = 0x52;
    wav[1] = 0x49;
    wav[2] = 0x46;
    wav[3] = 0x46; // "RIFF"
    view.setUint32(4, 36 + pcmBytes, true);
    wav[8] = 0x57;
    wav[9] = 0x41;
    wav[10] = 0x56;
    wav[11] = 0x45; // "WAVE"
    // fmt subchunk
    wav[12] = 0x66;
    wav[13] = 0x6d;
    wav[14] = 0x74;
    wav[15] = 0x20; // "fmt "
    view.setUint32(16, 16, true);
    view.setUint16(20, 1, true); // PCM = 1
    view.setUint16(22, 1, true); // Mono = 1
    view.setUint32(24, sampleRateHz, true);
    view.setUint32(28, sampleRateHz * 2, true);
    view.setUint16(32, 2, true); // block align
    view.setUint16(34, 16, true); // bits per sample
    // data subchunk
    wav[36] = 0x64;
    wav[37] = 0x61;
    wav[38] = 0x74;
    wav[39] = 0x61; // "data"
    view.setUint32(40, pcmBytes, true);
    if (pcmOrSamples instanceof Int16Array) {
        for (let i = 0; i < pcmOrSamples.length; i += 1) {
            view.setInt16(44 + i * 2, pcmOrSamples[i], true);
        }
    }
    else {
        wav.set(pcmOrSamples, 44);
    }
    return wav;
}
export const pcm16leToWav = encodeWav16kMono;
export function synthesizeKiolecWav(packet, face) {
    return encodeWav16kMono(synthesizeKiolecSamples(packet, face), KIOLEC_SAMPLE_RATE_HZ);
}
