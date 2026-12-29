#!/usr/bin/env node
/**
 * kiolec — Pure TypeScript / Node ESM CLI (encode, decode, render)
 *
 * SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Gregory Aster
 */

import fs from 'node:fs';
import process from 'node:process';
import {
  decodeKiolecBase64,
  decodeKiolecHex,
  encodeKiolec,
  encodeKiolecBase64,
  encodeKiolecHex,
  encodeWav16kMono,
  inspectKiolecPacket,
  parseKiolecPacketInput,
  resolveKiolecHeaderOptions,
  synthesizeKiolecSamples,
  type KiolecAffectScalars,
  type KiolecConfigInput,
  type KiolecPacketInspection,
} from './index.js';

function printUsage(stream: NodeJS.WriteStream = process.stdout): void {
  stream.write(
    `kiolec (pure-TS ESM) — KLC2 Bijective 6-Bit Melodic-Formant Codec & Synthesizer

Usage:
  kiolec encode <text> [options]
  kiolec render <text> [options] -o <out.wav>
  kiolec render (--hex <HEX> | --base64 <B64> | --in <file.klc>) [--face <expr>] -o <out.wav>
  kiolec decode <HEX | base64 | file.klc> [--json]

Aliases:
  kiolec-encode <text> [options]
  kiolec-decode <HEX | base64 | file.klc> [--json]
  kiolec-render <text | --hex ...> -o <out.wav>

Options:
  --voice <name>       Voice preset: alto (default), oliver, spec-alto, soprano, baritone
  --face <expr>        Expression: auto, neutral, happy, angry, curious, sleepy,
                       confused, affectionate, focused (alias: thinking), inner
  --inner              Enable inner-murmur flag & prosody shift
  --pitch-q2 <0..160>  Root pitch in quarter-semitones above C2 (88 = Bb3, 100 = C#4)
  --tempo-q6 <32..128> Tempo scale in Q6 (64 = 1.00x)
  --warmth-q7 <0..128> Formant F2 brightness tilt in Q7 (64 = nominal)
  --tract-q6 <51..80>  Vocal tract personality scale in Q6 (64 = 1.00x)
  --tract <0.80..1.25> Vocal tract scale as float multiplier
  --valence <-1..1>    Affect valence scalar (activates affect_active flag)
  --arousal <0..1>     Affect arousal scalar (activates affect_active flag)
  --hex                Format output as lowercase hex
  --base64             Format output as RFC 4648 base64
  -q, --quiet          Print only the raw hex/base64 token
  --json               Emit structured JSON inspection output
  -o, --out <path>     Write binary .klc (encode) or 16 kHz mono .wav (render)
  -h, --help           Show this help message
`,
  );
}

function formatInspectionHuman(info: KiolecPacketInspection): string {
  const lines: string[] = [];
  const ratioSuffix =
    info.pcmBytes > 0 ? ` (${info.compressionRatio.toFixed(1)}x smaller)` : '';
  lines.push('KLC2 Packet Inspection');
  lines.push('======================');
  lines.push(`Decoded UTF-8 : ${JSON.stringify(info.text)} (${info.textBytes} B)`);
  lines.push(
    `Wire Size     : ${info.packetBytes} B KLC2 vs ${info.pcmBytes} B 16 kHz PCM${ratioSuffix}`,
  );
  lines.push(
    `Duration      : ${info.durationMs} ms (${(info.durationMs / 1000).toFixed(2)} s, ${info.pcmSamples} samples @ 16 kHz)`,
  );
  lines.push(`Hex           : ${info.hex}`);
  lines.push(`Base64        : ${info.base64}`);
  lines.push('');
  lines.push('12-Byte Wire Header');
  lines.push('-------------------');
  lines.push('  [0..3]  magic            : "KLC2" (4B 4C 43 32)');
  lines.push(
    `  [4]     version_flags    : 0x${info.header.versionFlagsByte.toString(16).toUpperCase().padStart(2, '0')} (v${info.header.version}, affect_active=${info.header.affectActive ? 1 : 0}, inner_mode=${info.header.innerMode ? 1 : 0})`,
  );
  lines.push(
    `  [5]     root_midi_q2     : ${info.header.rootMidiQ2} -> ${info.header.rootPitchLabel}`,
  );
  lines.push(
    `  [6]     tempo_scale_q6   : ${info.header.tempoScaleQ6} -> ${info.header.tempoMultiplier.toFixed(2)}x`,
  );
  lines.push(
    `  [7]     warmth_tilt_q7   : ${info.header.warmthTiltQ7} -> ${info.header.warmthPercent.toFixed(1)}% F2 tilt`,
  );
  lines.push(
    `  [8..9]  cell_count       : ${info.header.cellCount} cells (${info.packedPayloadBytes} packed payload bytes)`,
  );
  lines.push(
    `  [10]    expressive_state : 0x${info.header.expressiveState.toString(16).toUpperCase().padStart(2, '0')} (face=${info.header.facePreset} [${info.header.facePresetId}], valence_slot=${info.header.valenceSlot}, arousal_slot=${info.header.arousalSlot})`,
  );
  lines.push(
    `  [11]    tract_scale_q6   : ${info.header.tractScaleQ6} -> ${info.header.tractMultiplier.toFixed(2)}x vocal tract scale`,
  );

  if (info.cells.length > 0) {
    lines.push('');
    lines.push('6-Bit Cell & Coalesced Syllable Table');
    lines.push('-------------------------------------');
    lines.push(
      '  Idx  Cell  R:C  Token / Escape      Deg  Formant  Dur+Pause   Bend  Flags',
    );
    for (const c of info.cells) {
      const idx = String(c.index).padStart(3, ' ');
      const cell = String(c.cell).padStart(4, ' ');
      const rc = `${c.row}:${c.col}`;
      const tok = c.token.padEnd(18, ' ');
      const deg = `P${c.pitchDegree}`.padEnd(3, ' ');
      const fmt = c.formantLabel.padEnd(7, ' ');
      const dur = `${String(c.ms).padStart(4, ' ')}+${String(c.pause).padStart(3, ' ')}ms`;
      const bend = `${c.bend >= 0 ? '+' : ''}${c.bend}`.padStart(4, ' ');
      const flg = c.flagNames.length > 0 ? c.flagNames.join('|') : '-';
      lines.push(`  ${idx}  ${cell}  ${rc}  ${tok}  ${deg}  ${fmt}  ${dur}  ${bend}  ${flg}`);
    }
  }
  return `${lines.join('\n')}\n`;
}

function loadPacketFromArg(arg: string): Uint8Array {
  if (fs.existsSync(arg) && fs.statSync(arg).isFile()) {
    const raw = new Uint8Array(fs.readFileSync(arg));
    if (
      raw.length >= 12 &&
      raw[0] === 0x4b &&
      raw[1] === 0x4c &&
      raw[2] === 0x43 &&
      raw[3] === 0x32
    ) {
      return raw;
    }
    return parseKiolecPacketInput(new TextDecoder().decode(raw).trim());
  }
  return parseKiolecPacketInput(arg);
}

interface ParsedCliOptions {
  config: KiolecConfigInput;
  innerMode: boolean;
  affect?: KiolecAffectScalars;
  text?: string;
  outPath?: string;
  inHex?: string;
  inB64?: string;
  inFile?: string;
  liveFace?: string;
  wantHex: boolean;
  wantB64: boolean;
  quiet: boolean;
  asJson: boolean;
}

function parseEncodeRenderArgs(args: string[], isRender: boolean): ParsedCliOptions {
  const out: ParsedCliOptions = {
    config: {},
    innerMode: false,
    wantHex: false,
    wantB64: false,
    quiet: false,
    asJson: false,
  };

  for (let i = 0; i < args.length; i += 1) {
    const arg = args[i]!;
    if (arg === '-h' || arg === '--help') {
      printUsage(process.stdout);
      process.exit(0);
    } else if (arg === '--hex') {
      if (isRender && i + 1 < args.length) out.inHex = args[++i]!;
      else out.wantHex = true;
    } else if (arg === '--base64') {
      if (isRender && i + 1 < args.length) out.inB64 = args[++i]!;
      else out.wantB64 = true;
    } else if ((arg === '-i' || arg === '--in') && i + 1 < args.length) {
      out.inFile = args[++i]!;
    } else if ((arg === '-o' || arg === '--out') && i + 1 < args.length) {
      out.outPath = args[++i]!;
    } else if (arg === '-q' || arg === '--quiet') {
      out.quiet = true;
    } else if (arg === '--json') {
      out.asJson = true;
    } else if (arg === '--inner') {
      out.innerMode = true;
    } else if (arg === '--voice' && i + 1 < args.length) {
      out.config.voice = args[++i]!;
    } else if (arg === '--face' && i + 1 < args.length) {
      const f = args[++i]!;
      out.liveFace = f;
      out.config.facePreset = f;
    } else if (arg === '--pitch-q2' && i + 1 < args.length) {
      out.config.rootMidiQ2 = Number(args[++i]!);
    } else if (arg === '--tempo-q6' && i + 1 < args.length) {
      out.config.tempoScaleQ6 = Number(args[++i]!);
    } else if (arg === '--warmth-q7' && i + 1 < args.length) {
      out.config.warmthTiltQ7 = Number(args[++i]!);
    } else if (arg === '--tract-q6' && i + 1 < args.length) {
      out.config.tractScaleQ6 = Number(args[++i]!);
    } else if (arg === '--tract' && i + 1 < args.length) {
      out.config.tractScale = Number(args[++i]!);
    } else if (arg === '--valence' && i + 1 < args.length) {
      out.affect = { ...out.affect, valence: Number(args[++i]!) };
    } else if (arg === '--arousal' && i + 1 < args.length) {
      out.affect = { ...out.affect, arousal: Number(args[++i]!) };
    } else if (arg.startsWith('-') && arg.length > 1) {
      throw new Error(`Unrecognized option '${arg}'`);
    } else if (out.text === undefined) {
      out.text = arg;
    } else {
      throw new Error(`Unexpected positional argument '${arg}'`);
    }
  }
  return out;
}

export function runCli(subcommand: string, args: string[]): number {
  try {
    if (subcommand === 'encode') {
      const opts = parseEncodeRenderArgs(args, false);
      if (opts.text === undefined) {
        process.stderr.write('error: missing text to encode\n');
        return 2;
      }
      const hdrOpts = resolveKiolecHeaderOptions(opts.config, {
        innerMode: opts.innerMode,
        affect: opts.affect,
      });
      const packet = encodeKiolec(opts.text, hdrOpts);
      if (opts.outPath) {
        fs.writeFileSync(opts.outPath, packet);
      }
      if (opts.quiet) {
        const str =
          opts.wantB64 && !opts.wantHex
            ? encodeKiolecBase64(packet)
            : encodeKiolecHex(packet);
        process.stdout.write(`${str}\n`);
        return 0;
      }
      const info = inspectKiolecPacket(packet);
      process.stdout.write(
        opts.asJson ? `${JSON.stringify(info, null, 2)}\n` : formatInspectionHuman(info),
      );
      return 0;
    }

    if (subcommand === 'decode') {
      let input: string | undefined;
      let asJson = false;
      for (const arg of args) {
        if (arg === '-h' || arg === '--help') {
          printUsage(process.stdout);
          return 0;
        } else if (arg === '--json') {
          asJson = true;
        } else if (arg.startsWith('-')) {
          throw new Error(`Unrecognized option '${arg}'`);
        } else if (input === undefined) {
          input = arg;
        } else {
          throw new Error(`Unexpected argument '${arg}'`);
        }
      }
      if (!input) {
        process.stderr.write('error: missing <HEX | base64 | file.klc> input\n');
        return 2;
      }
      const packet = loadPacketFromArg(input);
      const info = inspectKiolecPacket(packet);
      process.stdout.write(
        asJson ? `${JSON.stringify(info, null, 2)}\n` : formatInspectionHuman(info),
      );
      return 0;
    }

    if (subcommand === 'render') {
      const opts = parseEncodeRenderArgs(args, true);
      if (!opts.outPath) {
        process.stderr.write('error: render requires -o <out.wav>\n');
        return 2;
      }
      let packet: Uint8Array;
      if (opts.inHex) {
        packet = decodeKiolecHex(opts.inHex);
      } else if (opts.inB64) {
        packet = decodeKiolecBase64(opts.inB64.trim());
      } else if (opts.inFile) {
        packet = loadPacketFromArg(opts.inFile);
      } else if (opts.text !== undefined) {
        const hdrOpts = resolveKiolecHeaderOptions(opts.config, {
          innerMode: opts.innerMode,
          affect: opts.affect,
        });
        packet = encodeKiolec(opts.text, hdrOpts);
      } else {
        process.stderr.write(
          'error: render requires <text>, --hex <HEX>, --base64 <B64>, or --in <file.klc>\n',
        );
        return 2;
      }

      const samples = synthesizeKiolecSamples(packet, opts.liveFace);
      const wav = encodeWav16kMono(samples);
      if (opts.outPath === '-') {
        process.stdout.write(wav);
      } else {
        fs.writeFileSync(opts.outPath, wav);
        if (!opts.quiet) {
          const pcmBytes = samples.length * 2;
          const durationMs = Math.round(samples.length / 16);
          const ratio = packet.length > 0 ? (pcmBytes / packet.length).toFixed(1) : '0.0';
          process.stdout.write(
            `Rendered ${opts.outPath}: ${samples.length} samples (${durationMs} ms @ 16 kHz mono) | ${packet.length} B KLC2 vs ${pcmBytes} B PCM (${ratio}x smaller)\n`,
          );
        }
      }
      return 0;
    }

    process.stderr.write(`error: unknown subcommand '${subcommand}'\n\n`);
    printUsage(process.stderr);
    return 2;
  } catch (err) {
    const msg = err instanceof Error ? err.message : String(err);
    process.stderr.write(`error: ${msg}\n`);
    return 1;
  }
}

const isDirectEntry =
  process.argv[1] &&
  (process.argv[1].endsWith('/cli.js') || process.argv[1].endsWith('/kiolec'));

if (isDirectEntry) {
  const [, , cmd, ...rest] = process.argv;
  if (!cmd || cmd === '-h' || cmd === '--help') {
    printUsage(!cmd ? process.stderr : process.stdout);
    process.exit(!cmd ? 2 : 0);
  }
  process.exit(runCli(cmd, rest));
}
