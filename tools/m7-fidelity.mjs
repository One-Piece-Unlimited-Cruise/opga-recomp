#!/usr/bin/env node
// M7 fidelity: compares what the game played (an OPGA_AUDIO_DUMP capture, raw S16LE stereo at 32 kHz) with an
// independent decode of the same stream from the disc: a CRI ADX entry of an AFS archive, or the ADX audio of a
// Sofdec movie. Nothing here shares code with the runtime: the ADX decoder, the Sofdec demuxer and the resampler are
// written from the format descriptions.
//
// For one window of the capture it:
//   1. decodes the reference (ADX type 3, 4-bit, 18-byte frames) and resamples it to 32 kHz at the ratio the game's AX
//      voice uses (0x18000 = 48 kHz -> 32 kHz; the movie's 0x17FA0);
//   2. finds where the reference starts in the capture (100 Hz envelopes, then sample level);
//   3. walks the window in 0.5 s steps, finds each step's best lag near the previous one and its normalised
//      correlation with the reference (mono capture: against (L + R) / 2; stereo: per channel).
// A wrong pitch shows as a drifting lag and falling correlation; a gap or a repeat as a lag jump; a wrong decode as low
// correlation everywhere.
//
// Usage: node tools/m7-fidelity.mjs --dump <raw> --from <s> --to <s> (--afs <file> (--entry <name> | --index <n>) |
//        --sfd <file>) [--ratio 0x18000] [--out <json>]

import fs from 'node:fs';

const args = Object.fromEntries(process.argv.slice(2).reduce((a, v, i, all) => (v.startsWith('--') ? [...a, [v.slice(2), all[i + 1]]] : a), []));

// --- reference sources ---------------------------------------------------------------------------------------------
export function afsEntry(file, name, index = -1) {
  const fd = fs.openSync(file, 'r');
  const rd = (pos, len) => { const b = Buffer.alloc(len); fs.readSync(fd, b, 0, len, pos); return b; };
  const head = rd(0, 8);
  if (head.toString('ascii', 0, 3) !== 'AFS') throw new Error(`${file}: not AFS`);
  const n = head.readUInt32LE(4);
  const tab = rd(8, n * 8 + 8);
  let nameOff = tab.readUInt32LE(n * 8);
  if (nameOff === 0) nameOff = rd(tab.readUInt32LE(0) - 8, 4).readUInt32LE(0);
  const names = rd(nameOff, n * 0x30);
  for (let i = 0; i < n; i++) {
    const nm = names.toString('ascii', i * 0x30, i * 0x30 + 32).replace(/\0.*$/s, '');
    if (nm === name || i === index) {
      const data = rd(tab.readUInt32LE(i * 8), tab.readUInt32LE(i * 8 + 4));
      fs.closeSync(fd);
      return data;
    }
  }
  fs.closeSync(fd);
  throw new Error(`${name ?? '#' + index} not in ${file}`);
}

// Sofdec movie: an MPEG-1 program stream; the audio packets (stream id 0xC0) carry an ADX file.
export function sfdAudio(file, maxBytes = 64 << 20) {
  const fd = fs.openSync(file, 'r');
  const size = Math.min(fs.fstatSync(fd).size, maxBytes);
  const d = Buffer.alloc(size);
  fs.readSync(fd, d, 0, size, 0);
  fs.closeSync(fd);
  const parts = [];
  let p = 0;
  while (p + 4 <= d.length) {
    if (d[p] !== 0 || d[p + 1] !== 0 || d[p + 2] !== 1) { p++; continue; }
    const id = d[p + 3];
    if (id === 0xBA) { p += (d[p + 4] & 0xC0) === 0x40 ? 14 + (d[p + 13] & 7) : 12; continue; }  // pack header (MPEG-2 / MPEG-1)
    if (id === 0xB9) break;
    if (p + 6 > d.length) break;
    const len = d.readUInt16BE(p + 4), end = p + 6 + len;
    if (id === 0xC0) {
      let q = p + 6;
      while (d[q] === 0xFF) q++;
      if ((d[q] & 0xC0) === 0x40) q += 2;                 // STD buffer
      if ((d[q] & 0xF0) === 0x20) q += 5; else if ((d[q] & 0xF0) === 0x30) q += 10; else q += 1; // PTS / PTS+DTS / none
      parts.push(d.subarray(q, Math.min(end, d.length)));
    }
    p = end;
  }
  return Buffer.concat(parts);
}

// CRI ADX, encoding 3 (4-bit, 18-byte frames per channel, 32 samples each). Returns Float64Array per channel.
export function decodeAdx(buf, maxSamples = Infinity) {
  if (buf.readUInt16BE(0) !== 0x8000) throw new Error('not ADX');
  const dataOff = buf.readUInt16BE(2) + 4, enc = buf[4], blk = buf[5], ch = buf[7];
  const rate = buf.readUInt32BE(8), total = Math.min(buf.readUInt32BE(12), maxSamples), cutoff = buf.readUInt16BE(16);
  if (enc !== 3 || blk !== 18 || buf[6] !== 4) throw new Error(`unsupported ADX (enc ${enc}, block ${blk})`);
  if (buf[19] !== 0) throw new Error('encrypted ADX');
  const a = Math.SQRT2 - Math.cos(2 * Math.PI * cutoff / rate), b = Math.SQRT2 - 1;
  const c = (a - Math.sqrt((a + b) * (a - b))) / b;
  const c1 = Math.floor(c * 8192), c2 = Math.floor(c * c * -4096);
  const out = Array.from({ length: ch }, () => new Float64Array(total));
  const h1 = new Int32Array(ch), h2 = new Int32Array(ch);
  let pos = dataOff;
  for (let s0 = 0; s0 < total; s0 += 32) {
    for (let k = 0; k < ch; k++, pos += 18) {
      if (pos + 18 > buf.length) return { rate, ch, samples: out.map((x) => x.subarray(0, s0)) };
      const scale = buf.readUInt16BE(pos);
      for (let i = 0; i < 32 && s0 + i < total; i++) {
        const byte = buf[pos + 2 + (i >> 1)];
        let nib = (i & 1) ? byte & 0xF : byte >> 4;
        if (nib & 8) nib -= 16;
        let v = nib * scale + ((c1 * h1[k] + c2 * h2[k]) >> 12);
        v = v > 32767 ? 32767 : v < -32768 ? -32768 : v;
        h2[k] = h1[k]; h1[k] = v;
        out[k][s0 + i] = v;
      }
    }
  }
  return { rate, ch, samples: out };
}

// Linear resampler at an AX ratio (source samples per output sample, 16.16).
export function resample(x, ratio16) {
  const step = ratio16 / 65536, n = Math.floor((x.length - 1) / step), y = new Float64Array(n);
  for (let i = 0; i < n; i++) { const t = i * step, j = Math.floor(t), f = t - j; y[i] = x[j] * (1 - f) + x[j + 1] * f; }
  return y;
}

// --- comparison ----------------------------------------------------------------------------------------------------
function envelope(x, hop) {
  const n = Math.floor(x.length / hop), e = new Float64Array(n);
  for (let i = 0; i < n; i++) { let s = 0; for (let j = i * hop; j < (i + 1) * hop; j++) s += x[j] * x[j]; e[i] = Math.sqrt(s / hop); }
  return e;
}
function ncc(a, ao, b, bo, n) {
  let sab = 0, saa = 0, sbb = 0;
  for (let i = 0; i < n; i++) { const x = a[ao + i], y = b[bo + i]; sab += x * y; saa += x * x; sbb += y * y; }
  return saa > 0 && sbb > 0 ? sab / Math.sqrt(saa * sbb) : 0;
}
function bestLag(cap, co, ref, guess, radius, n) {
  let best = -2, lag = guess;
  for (let l = guess - radius; l <= guess + radius; l++) {
    const ro = co - l;
    if (ro < 0 || ro + n > ref.length) continue;
    const v = ncc(cap, co, ref, ro, n);
    if (v > best) { best = v; lag = l; }
  }
  return { lag, corr: best };
}

export function compare(cap, ref, rate = 32000) {
  // Coarse: envelopes at 100 Hz over the first 8 s of the capture window against the whole reference.
  const hop = rate / 100, ce = envelope(cap, hop), re = envelope(ref, hop);
  const span = Math.min(ce.length, re.length, 800);
  let coarse = { lag: 0, corr: -2 };
  // lag l: capture frame c <-> reference frame c - l. Either the capture or the reference may start first.
  for (let l = -(re.length - span); l <= ce.length - span; l++) {
    const c0 = Math.max(0, l), r0 = c0 - l;
    if (r0 < 0 || r0 + span > re.length || c0 + span > ce.length) continue;
    const v = ncc(ce, c0, re, r0, span);
    if (v > coarse.corr) coarse = { lag: l, corr: v };
  }
  const n = rate / 2, steps = [];
  let lag = coarse.lag * hop;
  let radius = hop * 2;
  for (let co = 0; co + n <= cap.length; co += n) {
    let energy = 0;
    for (let i = co; i < co + n; i++) energy += cap[i] * cap[i];
    if (Math.sqrt(energy / n) < 30) { steps.push({ t: co / rate, silent: true }); continue; }
    if (co - lag - radius < 0 || co - lag + radius + n > ref.length) { steps.push({ t: co / rate, outside: true }); continue; }
    const r = bestLag(cap, co, ref, lag, radius, n);
    steps.push({ t: co / rate, lag: r.lag, corr: r.corr });
    lag = r.lag;
    radius = 48;
  }
  return { coarseLag: coarse.lag * hop, coarseCorr: coarse.corr, steps };
}

export function summarize(steps) {
  const live = steps.filter((s) => !s.silent && !s.outside && s.corr > -2);
  const corrs = live.map((s) => s.corr).sort((a, b) => a - b);
  let jumps = 0, maxJump = 0;
  for (let i = 1; i < live.length; i++) { const d = Math.abs(live[i].lag - live[i - 1].lag); if (d > 2) jumps++; maxJump = Math.max(maxJump, d); }
  // Least-squares slope of lag over time: samples of drift per second (a pitch error shows here).
  const m = live.length, mt = live.reduce((a, s) => a + s.t, 0) / (m || 1), ml = live.reduce((a, s) => a + s.lag, 0) / (m || 1);
  const slope = m > 1 ? live.reduce((a, s) => a + (s.t - mt) * (s.lag - ml), 0) / live.reduce((a, s) => a + (s.t - mt) ** 2, 0) : 0;
  return { windows: m, minCorr: corrs[0] ?? 0, medianCorr: corrs[Math.floor(corrs.length / 2)] ?? 0, lagJumps: jumps, maxLagJump: maxJump, driftSamplesPerSecond: slope };
}

// Measures one window of a capture against a reference; opts as the command line (dump, from, to, afs, entry, index,
// sfd, ratio). Returns the result object (channels.mono or channels.left / right with summaries and steps).
export function measure(opts) {
  const raw = fs.readFileSync(opts.dump);
  const from = Math.floor(Number(opts.from) * 32000), to = Math.min(Math.floor(Number(opts.to) * 32000), raw.length / 4);
  const L = new Float64Array(Math.max(0, to - from)), R = new Float64Array(Math.max(0, to - from));
  for (let i = from; i < to; i++) { L[i - from] = raw.readInt16LE(i * 4); R[i - from] = raw.readInt16LE(i * 4 + 2); }
  let mono = true;
  for (let i = 0; i < L.length && mono; i += 7) if (L[i] !== R[i]) mono = false;
  const src = opts.afs ? afsEntry(opts.afs, opts.entry, opts.index !== undefined ? Number(opts.index) : -1) : sfdAudio(opts.sfd);
  const need = Math.ceil(((to - from) / 32000 + 120) * 48000);
  const adx = decodeAdx(src, need);
  // Default: the ADX's own rate played at 32 kHz (the movie's AX voice uses 0x17FA0 instead; pass ratio).
  const ratio = Number(opts.ratio ?? Math.round(adx.rate * 65536 / 32000));
  const ch = adx.samples.map((x) => resample(x, ratio));
  const result = { source: opts.afs ? `${opts.afs}:${opts.entry ?? '#' + opts.index}` : opts.sfd, adxRate: adx.rate, adxChannels: adx.ch, ratio, from: Number(opts.from), to: Number(opts.to), mono };
  if (mono || adx.ch === 1) {
    const ref = adx.ch === 1 ? ch[0] : ch[0].map((v, i) => (v + ch[1][i]) / 2);
    const c = compare(L, ref);
    result.channels = { mono: { coarseLagS: c.coarseLag / 32000, coarseCorr: c.coarseCorr, ...summarize(c.steps), steps: c.steps } };
  } else {
    result.channels = {};
    for (const [name, cap, ref] of [['left', L, ch[0]], ['right', R, ch[1]]]) {
      const c = compare(cap, ref);
      result.channels[name] = { coarseLagS: c.coarseLag / 32000, coarseCorr: c.coarseCorr, ...summarize(c.steps), steps: c.steps };
    }
  }
  return result;
}

// Two streams played together (the title screen: bgm_title on stream slot 0, bgm_titlefx on slot 1): aligns each
// reference on its own (the second against what the first leaves), then per 0.5 s window fits both gains by least
// squares and reports the share of the capture they explain, as a correlation (sqrt of R^2).
export function measureMix(opts) {
  const raw = fs.readFileSync(opts.dump);
  const from = Math.floor(Number(opts.from) * 32000), to = Math.min(Math.floor(Number(opts.to) * 32000), raw.length / 4);
  const cap = new Float64Array(Math.max(0, to - from));
  for (let i = from; i < to; i++) cap[i - from] = (raw.readInt16LE(i * 4) + raw.readInt16LE(i * 4 + 2)) / 2;
  const refs = opts.entries.map((e) => {
    const adx = decodeAdx(afsEntry(opts.afs, e, -1), Math.ceil(((to - from) / 32000 + 120) * 48000));
    const ch = adx.samples.map((x) => resample(x, Math.round(adx.rate * 65536 / 32000)));
    return adx.ch === 1 ? ch[0] : ch[0].map((v, i) => (v + ch[1][i]) / 2);
  });
  const rate = 32000, n = rate / 2;
  // Reference 1 on the capture, reference 2 on the residual of reference 1 (gain fitted per window).
  const a1 = compare(cap, refs[0]);
  const lag1 = a1.coarseLag + 0;
  const at = (ref, lag, i) => { const j = i - lag; return j >= 0 && j < ref.length ? ref[j] : 0; };
  const fine1 = (() => { const s = a1.steps.find((x) => x.lag !== undefined); return s ? s.lag : lag1; })();
  const resid = new Float64Array(cap.length);
  for (let co = 0; co + n <= cap.length; co += n) {
    let sxy = 0, sxx = 0;
    for (let i = co; i < co + n; i++) { const x = at(refs[0], fine1, i); sxy += x * cap[i]; sxx += x * x; }
    const g = sxx > 0 ? sxy / sxx : 0;
    for (let i = co; i < co + n; i++) resid[i] = cap[i] - g * at(refs[0], fine1, i);
  }
  const a2 = refs[1] ? compare(resid, refs[1]) : null;
  const fine2 = a2 ? (() => { const s = a2.steps.find((x) => x.lag !== undefined && x.corr > 0.5); return s ? s.lag : a2.coarseLag; })() : 0;
  const steps = [];
  for (let co = 0; co + n <= cap.length; co += n) {
    let e = 0;
    for (let i = co; i < co + n; i++) e += cap[i] * cap[i];
    if (Math.sqrt(e / n) < 30) { steps.push({ t: co / rate, silent: true }); continue; }
    // 2x2 least squares for the gains of the two references.
    let s11 = 0, s12 = 0, s22 = 0, s1y = 0, s2y = 0;
    for (let i = co; i < co + n; i++) {
      const x1 = at(refs[0], fine1, i), x2 = refs[1] ? at(refs[1], fine2, i) : 0, y = cap[i];
      s11 += x1 * x1; s12 += x1 * x2; s22 += x2 * x2; s1y += x1 * y; s2y += x2 * y;
    }
    const det = s11 * s22 - s12 * s12;
    let g1 = 0, g2 = 0;
    if (Math.abs(det) > 1e-9 * (s11 * s22 + 1)) { g1 = (s1y * s22 - s2y * s12) / det; g2 = (s2y * s11 - s1y * s12) / det; }
    else if (s11 > 0) g1 = s1y / s11;
    let res = 0;
    for (let i = co; i < co + n; i++) { const d = cap[i] - g1 * at(refs[0], fine1, i) - g2 * (refs[1] ? at(refs[1], fine2, i) : 0); res += d * d; }
    steps.push({ t: co / rate, corr: Math.sqrt(Math.max(0, 1 - res / e)), lag: fine1, lag2: fine2, g1, g2 });
  }
  const live = steps.filter((x) => !x.silent);
  const corrs = live.map((x) => x.corr).sort((a, b) => a - b);
  return { source: `${opts.afs}:${opts.entries.join('+')}`, from: Number(opts.from), to: Number(opts.to), lag1: fine1, lag2: fine2,
    alignCorr1: a1.coarseCorr, alignCorr2: a2 ? a2.coarseCorr : null,
    channels: { mix: { windows: live.length, minCorr: corrs[0] ?? 0, medianCorr: corrs[Math.floor(corrs.length / 2)] ?? 0,
      single: summarize(a1.steps), steps } } };
}

if (process.argv[1] && process.argv[1].endsWith('m7-fidelity.mjs')) {
  const result = measure(args);
  const text = JSON.stringify(result, null, 1);
  if (args.out) fs.writeFileSync(args.out, text);
  for (const [k, v] of Object.entries(result.channels)) {
    console.log(`[m7-fidelity] ${k}: windows ${v.windows}, corr median ${v.medianCorr.toFixed(4)} min ${v.minCorr.toFixed(4)}, lag jumps ${v.lagJumps} (max ${v.maxLagJump}), drift ${v.driftSamplesPerSecond.toFixed(3)} samples/s`);
  }
}
