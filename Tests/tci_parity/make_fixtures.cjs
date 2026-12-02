// Builds synthetic .tci fixtures (V2 mono/stereo, V1, Editor, garbage) and
// runs the reference tci2wav JavaScript decoder over them, writing the
// expected WAVs + MAP.txt. The C++ port must reproduce these byte for byte.
//
//   node tests/parity/make_fixtures.cjs <outDir>
//
// Layout written:  <outDir>/<name>.tci   and   <outDir>/<name>.expected/...
'use strict';
const fs = require('fs');
const path = require('path');
const zlib = require('zlib');
const D = require('./reference/decode.js');
const E = require('./reference/export.js');

const outDir = process.argv[2] || 'fixtures';
fs.mkdirSync(outDir, { recursive: true });

// ---- deterministic PRNG ----------------------------------------------------
let seed = Number(process.env.TCI_SEED) || 12345;
function rnd() { seed = (seed * 1103515245 + 12345) >>> 0; return (seed >>> 8) / 16777216; }
function rint(n) { return Math.floor(rnd() * n); }

// ---- bit writer (MSB-first) ------------------------------------------------
class BitWriter {
  constructor() { this.bytes = []; this.nbits = 0; }
  bit(b) {
    const j = this.nbits >> 3;
    if (j >= this.bytes.length) this.bytes.push(0);
    if (b) this.bytes[j] |= 0x80 >> (this.nbits & 7);
    this.nbits++;
  }
  bits(v, k) { for (let i = k - 1; i >= 0; i--) this.bit((v >>> i) & 1); }
  sm(v, k) { this.bit(v < 0 ? 1 : 0); this.bits(Math.min(Math.abs(v), (1 << (k - 1)) - 1), k - 1); }
  randomBits(n) { for (let i = 0; i < n; i++) this.bit(rint(2)); }
  u8() { return Uint8Array.from(this.bytes); }
}

function widthFor(samples) {
  let m = 0;
  for (const s of samples) m = Math.max(m, Math.abs(s));
  let k = 1;
  while ((1 << (k - 1)) - 1 < m && k < 24) k++;
  return Math.max(k, 2);
}

// V1 block chain of `samples` (201 per block, last block may be short).
function writeBlocks(bw, samples) {
  for (let i = 0; i < samples.length; i += 201) {
    const blk = samples.slice(i, i + 201);
    const k = widthFor(blk);
    bw.bits(k, 8);
    for (const s of blk) bw.sm(s, k);
  }
}

// ---- synthetic drum audio ----------------------------------------------------
function drum(n, amp, f, decay, noise) {
  const out = [];
  for (let i = 0; i < n; i++) {
    const e = Math.exp(-i / decay);
    const v = amp * e * (Math.sin(2 * Math.PI * f * i / 44100) + noise * (rnd() * 2 - 1));
    out.push(Math.max(-8388607, Math.min(8388607, Math.round(v))));
  }
  return out;
}

// ---- wave builders (return {bytes, comp, frames, stereo}) --------------------
function monoRaw(frames, amp) {
  const s = drum(frames, amp, 60, 4000, 0.02);
  const bw = new BitWriter();
  for (let i = 0; i < 200; i++) bw.sm(s[i], 24);
  writeBlocks(bw, s.slice(200));
  return { bw, frames: frames + rint(3), stereo: '0' };
}

function monoBlocks(frames, amp) {
  const s = drum(frames, amp, 180, 3000, 0.3);
  const bw = new BitWriter();
  writeBlocks(bw, s);
  return { bw, frames: frames - rint(3), stereo: '0' };
}

function monoAttack(frames, amp) {
  const s = drum(frames, amp, 90, 2500, 0.05);
  const bw = new BitWriter();
  bw.randomBits(rint(40));           // side bits
  const C = 198 + rint(3);
  const k = 23;
  bw.bits([145, 149, 29, 62, 75][rint(5)], 8);
  for (let i = 0; i < C; i++) bw.sm(s[i] >> 2, k);
  writeBlocks(bw, s.slice(C).map(v => v >> 3));
  return { bw, frames, stereo: '0' };
}

function monoTail8(frames, amp) {
  const s = drum(frames, amp, 120, 2000, 0.01);
  const bw = new BitWriter();
  const z = 1 + rint(3);
  bw.bits(0, 8 * z);
  writeBlocks(bw, s);
  return { bw, frames, stereo: '0' };
}

function monoNoise(frames) {
  const bw = new BitWriter();
  bw.randomBits(frames * 4);
  return { bw, frames, stereo: '0' };
}

function stereoWave(frames, amp, headJoint) {
  const L = drum(frames, amp, 70, 3500, 0.1);
  const R = drum(frames, amp * 0.9, 72, 3300, 0.1);
  const joint = [];
  for (let i = 0; i < frames; i++) joint.push(L[i], R[i]);
  const bw = new BitWriter();
  bw.randomBits(headJoint * 22);     // undecodable head stand-in
  writeBlocks(bw, joint.slice(headJoint));
  return { bw, frames, stereo: '1' };
}

// ---- containers --------------------------------------------------------------
function buildV2(waves, extraAttrs) {
  const blobs = [];
  const attrs = [`data_count="${waves.length}"`];
  waves.forEach((w, i) => {
    const comp = w.comp !== undefined ? w.comp : w.bw.nbits;
    blobs.push(w.bw.u8());
    attrs.push(`wd${i}comp1="${comp}"`, `wd${i}frames="${w.frames}"`,
               `wd${i}stereo="${w.stereo}"`, `wd${i}vol="1.0"`,
               `wd${i}samples="${w.stereo === '1' ? 2 * w.frames : w.frames}"`,
               `data${i}_offset1="${rint(1e9)}"`);
  });
  if (extraAttrs) attrs.push(extraAttrs);
  const blob = Buffer.concat(blobs.map(b => Buffer.from(b)));
  const xml = `<?xml version="1.0"?>\n<trigger_instrument ${attrs.join(' ')}/>\n`;
  const inner = Buffer.concat([Buffer.from('VC2!'), Buffer.from([0, 0, 0, 1]), Buffer.from(xml, 'utf8')]);
  const footer = Buffer.concat([Buffer.alloc(8, 7), zlib.deflateSync(inner)]);
  const head = Buffer.alloc(76);
  head.write('TRIGGER COMPRESSED INSTRUMENT 2', 0, 'latin1');
  head.writeUInt32LE(blob.length, 64);
  head.writeUInt32LE(0, 68);
  head.writeUInt32LE(24, 72);
  return Buffer.concat([head, blob, footer]);
}

function v1Body(samples) {
  const bw = new BitWriter();
  writeBlocks(bw, samples);
  return bw;
}

function buildV1(samples, le) {
  const bw = v1Body(samples);
  const h = Buffer.alloc(9);
  h[0] = 1;
  if (le) { h.writeUInt32LE(bw.nbits, 1); h.writeUInt32LE(samples.length + 1, 5); }
  else { h.writeUInt32BE(bw.nbits, 1); h.writeUInt32BE(samples.length + 1, 5); }
  return Buffer.concat([h, Buffer.from(bw.u8())]);
}

function buildEditor(waveList) {
  const parts = [];
  const hdr = Buffer.alloc(128);
  hdr.write('TRIGGER COMPRESSED INSTRUMENT', 0, 'latin1');
  hdr.writeUInt32LE(1, 64); hdr.writeUInt32LE(8, 68); hdr.writeUInt32LE(4, 72);
  hdr.writeUInt32LE(44100, 76);
  parts.push(hdr);
  waveList.forEach((samples, i) => {
    const bw = v1Body(samples);
    const h = Buffer.alloc(9);
    h[0] = 1;
    h.writeUInt32LE(bw.nbits, 1);
    h.writeUInt32LE(samples.length + 1, 5);
    const body = Buffer.from(bw.u8());
    parts.push(h, body);
    const gap = Buffer.alloc(8);
    gap[0] = i === waveList.length - 1 ? 6 : 5;
    gap.writeUInt32LE(9 + body.length, 1);
    parts.push(gap);
  });
  parts.push(Buffer.from([0, 0, 0x80, 0x3f, 1, 0, 0, 0]));
  return Buffer.concat(parts);
}

// ---- fixture set -------------------------------------------------------------
const fixtures = {};
fixtures['Kicks/SynthKick/SynthKick Z3'] = buildV2([
  monoRaw(9000, 2e6), monoRaw(8000, 3e6), monoBlocks(7000, 4e5), monoAttack(9000, 6e6),
  monoTail8(6000, 1e6), monoNoise(3000), monoRaw(9000, 2.1e6), monoBlocks(5000, 9e5),
]);
fixtures['Snares/SynthSnare/SynthSnare NRG'] = buildV2([
  stereoWave(6000, 1e6, 186), stereoWave(6000, 2e6, 0), stereoWave(5000, 4e6, 400),
  stereoWave(7000, 1.05e6, 93),
]);
fixtures['Toms/Mixed/Mixed OH'] = buildV2([
  stereoWave(4000, 3e6, 120), monoAttack(6000, 5e6), monoTail8(4000, 2e6),
  Object.assign(monoNoise(2000), { stereo: '1' }),
]);
fixtures['loose_v1_be'] = buildV1(drum(3000, 1e6, 100, 900, 0.1), false);
fixtures['loose_v1_le'] = buildV1(drum(2500, 2e6, 80, 700, 0.1), true);
fixtures['Editor/MyKit/MyKit Kick'] = buildEditor([
  drum(4410, 1e6, 60, 1500, 0.05), drum(4410, 3e6, 60, 1500, 0.05), drum(2205, 6e6, 60, 800, 0.05),
]);
fixtures['empty_v2'] = buildV2([]);
const junk = Buffer.alloc(5000); for (let i = 0; i < junk.length; i++) junk[i] = rint(256);
fixtures['garbage'] = junk;

// ---- run the reference decoder ---------------------------------------------------
(async () => {
  const manifest = [];
  for (const [rel, buf] of Object.entries(fixtures)) {
    const tciPath = path.join(outDir, rel + '.tci');
    fs.mkdirSync(path.dirname(tciPath), { recursive: true });
    fs.writeFileSync(tciPath, buf);
    const u8 = new Uint8Array(buf);
    let waves = await D.parseV2(u8);
    let fmt = 'V2';
    if (!waves) { waves = D.parseV1(u8); fmt = 'V1'; }
    if (!waves) { waves = D.parseEditor(u8); fmt = 'Editor'; }
    const exp = path.join(outDir, rel + '.expected');
    fs.mkdirSync(exp, { recursive: true });
    if (!waves) {
      fs.writeFileSync(path.join(exp, 'RESULT.txt'), 'unrecognized\n');
      manifest.push({ rel: rel + '.tci', format: 'unrecognized' });
      continue;
    }
    // naming as the reference app derives it from the relative path
    const parts = (rel + '.tci').split('/');
    const file = parts.pop();
    const base = file.replace(/\.tci$/i, '');
    const toks = base.split(/\s+/).filter(Boolean);
    const clean = (s, f) => (String(s || '').trim().replace(/[^A-Za-z0-9]+/g, '') || f);
    const mic = clean(toks.length > 1 ? clean(toks[toks.length - 1].toUpperCase(), 'MIC') : '', 'MIC');
    const fromDir = parts.length ? clean(parts[parts.length - 1], '') : '';
    const fromName = toks.length > 1 ? clean(toks.slice(0, -1).join(''), '') : clean(base, '');
    const family = clean(fromDir || fromName, 'Sample');
    const r = E.exportWaves(waves, family, mic);
    for (const f of r.files) fs.writeFileSync(path.join(exp, f.name), Buffer.from(f.wav));
    fs.writeFileSync(path.join(exp, 'MAP.txt'), r.mapText);
    fs.writeFileSync(path.join(exp, 'RESULT.txt'), `${fmt} ${family} ${mic}\n`);
    manifest.push({ rel: rel + '.tci', format: fmt, files: r.files.length, skipped: r.skipped.length });
  }
  fs.writeFileSync(path.join(outDir, 'manifest.json'), JSON.stringify(manifest, null, 1));
  console.log(JSON.stringify(manifest, null, 1));
})();
