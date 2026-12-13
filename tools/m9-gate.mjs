#!/usr/bin/env node
// M9 gate: judges the artifacts of tools/m9-check.mjs (build/logs/m9/). Exit 0 when every check passes.
// Run node tools/m9-check.mjs first (again after any rebuild).

import fs from 'node:fs';
import path from 'node:path';
import zlib from 'node:zlib';
import { fileURLToPath } from 'node:url';

const ROOT = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
const OUT = path.join(ROOT, 'build', 'logs', 'm9');
const EXE = path.join(ROOT, 'build', 'native', 'opga-recomp.exe');
const results = [];
const check = (name, ok, detail = '') => results.push({ name, ok: !!ok, detail });
const read = (p) => (fs.existsSync(p) ? fs.readFileSync(p, 'utf8') : '');
const json = (p) => { try { return JSON.parse(read(p)); } catch { return null; } };
const mtime = (p) => (fs.existsSync(p) ? fs.statSync(p).mtimeMs : 0);

// --- freshness -----------------------------------------------------------------------------------------------------
const summary = json(path.join(OUT, 'summary.json'));
const sources = ['runtime/src/hle/opga/pad.cpp', 'runtime/src/hle/opga/milestones.cpp', 'runtime/src/hle/audio/ax_gc.cpp'].map((p) => path.join(ROOT, p));
check('m9-check artifacts exist', summary && fs.existsSync(path.join(OUT, 'movie.log')) && fs.existsSync(path.join(OUT, 'battle.log')), 'run node tools/m9-check.mjs');
check('exe is newer than the sources the check relies on', sources.every((s) => mtime(EXE) >= mtime(s)), 'rebuild');
check('artifacts are from the current exe and check scripts', summary && summary.exeMtimeMs === mtime(EXE) &&
  ['m9-check.mjs', 'm7-fidelity.mjs'].every((t) => mtime(path.join(OUT, 'summary.json')) >= mtime(path.join(ROOT, 'tools', t))), 're-run node tools/m9-check.mjs');

const movieLog = read(path.join(OUT, 'movie.log'));
const battleLog = read(path.join(OUT, 'battle.log'));

// --- shared: frame rate, errors, screenshots -----------------------------------------------------------------------
function frameRate(log, from = 5) {
  const per = [...log.matchAll(/\[opga\] status t=(\d+)s copies=\d+ \(\+(\d+)\)/g)].map((m) => ({ t: Number(m[1]), n: Number(m[2]) })).filter((x) => x.t >= from);
  const low = per.filter((x) => x.n < 58);
  return { seconds: per.length, low: low.length, lows: low.slice(0, 6).map((x) => `${x.t}s:+${x.n}`).join(' ') };
}
const errorRx = /fatal|unknown AX command|OPGA_TODO|unhandled|unimplemented|panic|assert(ion)? fail|access violation|guest crash/i;
for (const [name, log] of [['movie', movieLog], ['battle', battleLog]]) {
  const fr = frameRate(log);
  // Loading a scene (movie start, the battle stage) can cost a frame or two in one second, never more.
  check(`${name} run: 60 FPS (at most 4 seconds below 58 copies, for scene loads)`, fr.seconds > 60 && fr.low <= 4, `${fr.seconds} s, ${fr.low} below 58: ${fr.lows}`);
  const errs = log.split(/\r?\n/).filter((l) => errorRx.test(l));
  check(`${name} run: no fatal / unknown / unimplemented lines`, errs.length === 0, errs.slice(0, 3).join(' | '));
}

function decodePng(file) {
  const d = fs.readFileSync(file);
  let i = 8, w = 0, h = 0, ct = 0;
  const idat = [];
  while (i < d.length) {
    const n = d.readUInt32BE(i), type = d.toString('ascii', i + 4, i + 8), c = d.subarray(i + 8, i + 8 + n);
    if (type === 'IHDR') { w = c.readUInt32BE(0); h = c.readUInt32BE(4); ct = c[9]; }
    if (type === 'IDAT') idat.push(c);
    i += 12 + n;
  }
  const bpp = ct === 6 ? 4 : 3, stride = w * bpp, raw = zlib.inflateSync(Buffer.concat(idat)), px = Buffer.alloc(h * stride);
  for (let y = 0; y < h; y++) {
    const f = raw[y * (stride + 1)], src = raw.subarray(y * (stride + 1) + 1, (y + 1) * (stride + 1));
    for (let x = 0; x < stride; x++) {
      const a = x >= bpp ? px[y * stride + x - bpp] : 0, b = y > 0 ? px[(y - 1) * stride + x] : 0, c = x >= bpp && y > 0 ? px[(y - 1) * stride + x - bpp] : 0;
      let v = src[x];
      if (f === 1) v += a; else if (f === 2) v += b; else if (f === 3) v += (a + b) >> 1;
      else if (f === 4) { const pp = a + b - c, pa = Math.abs(pp - a), pb = Math.abs(pp - b), pc = Math.abs(pp - c); v += pa <= pb && pa <= pc ? a : pb <= pc ? b : c; }
      px[y * stride + x] = v & 0xFF;
    }
  }
  return { w, h, bpp, px };
}
// Image statistics below the title bar: mean brightness, and the 32 x 32 block-average difference between two shots.
function stats(file) {
  const A = decodePng(file);
  let s = 0, n = 0;
  for (let y = Math.floor(A.h * 0.06); y < A.h; y += 2) for (let x = 0; x < A.w; x += 2) { const o = (y * A.w + x) * A.bpp; s += A.px[o] + A.px[o + 1] + A.px[o + 2]; n += 3; }
  return { img: A, mean: s / n };
}
function blockDiff(A, B) {
  if (A.w !== B.w || A.h !== B.h) return -1;
  const S = 32, y0 = Math.floor(A.h * 0.06);
  let sum = 0, n = 0;
  for (let by = y0; by + S <= A.h; by += S) for (let bx = 0; bx + S <= A.w; bx += S) for (let k = 0; k < 3; k++) {
    let sa = 0, sb = 0;
    for (let y = by; y < by + S; y++) for (let x = bx; x < bx + S; x++) { sa += A.px[(y * A.w + x) * A.bpp + k]; sb += B.px[(y * B.w + x) * B.bpp + k]; }
    sum += Math.abs(sa - sb) / (S * S); n++;
  }
  return sum / n;
}
const shot = (run, t) => { const f = path.join(OUT, `${run}_${t}.png`); return fs.existsSync(f) ? stats(f) : null; };

// --- movie: boot and attract ---------------------------------------------------------------------------------------
const movieReads0 = [...movieLog.matchAll(/dvd read #\d+ \/movie\/oga2op\.sfd off=0x0 /g)].length;
check('the opening movie is read from its start twice: at boot and in the title\'s attract mode', movieReads0 >= 2, `${movieReads0} reads of movie/oga2op.sfd at offset 0; attract at ${summary?.runs?.movie?.attractAt} s`);
check('no other movie is read (main.dol names only movie/oga2op.sfd)', !/\/movie\/(?!oga2op\.sfd)/.test(movieLog + battleLog));
const bootShots = [38, 42, 46, 50, 54].map((t) => shot('movie', t));
const bootDiffs = bootShots.slice(1).map((s, i) => (s && bootShots[i] ? blockDiff(bootShots[i].img, s.img) : -1));
// The movie has its own fades to black, so one dark shot is allowed.
check('boot movie: the picture moves (each 4 s apart pair of shots differs) and is lit (at most one shot dark, a fade)',
  bootDiffs.every((d) => d > 3) && bootShots.filter((s) => s && s.mean > 12).length >= bootShots.length - 1, `diffs ${bootDiffs.map((d) => d.toFixed(1)).join(' ')}, brightness ${bootShots.map((s) => (s ? s.mean.toFixed(0) : '?')).join(' ')}`);
const at = summary?.runs?.movie?.attractAt;
const attractTimes = (summary?.runs?.movie?.shots ?? []).filter((t) => at != null && t >= at + 3);
const attractShots = attractTimes.map((t) => shot('movie', t));
const attractDiffs = attractShots.slice(1).map((s, i) => (s && attractShots[i] ? blockDiff(attractShots[i].img, s.img) : -1));
check('attract movie: the picture moves and is lit (at most one shot dark)', attractShots.length >= 2 && attractDiffs.every((d) => d > 3) && attractShots.filter((s) => s && s.mean > 12).length >= attractShots.length - 1,
  `shots ${attractTimes.join(',')}: diffs ${attractDiffs.map((d) => d.toFixed(1)).join(' ')}, brightness ${attractShots.map((s) => (s ? s.mean.toFixed(0) : '?')).join(' ')}`);
for (const [k, label] of [['boot', 'boot movie'], ['attract', 'attract movie']]) {
  const r = json(path.join(OUT, `fidelity_${k}.json`))?.channels?.mono;
  check(`${label} sound = independent decode of oga2op.sfd (pitch, no gaps)`, r && r.windows >= 20 && r.medianCorr >= 0.99 && r.minCorr >= 0.98 && r.lagJumps === 0 && Math.abs(r.driftSamplesPerSecond) < 0.05,
    r ? `windows ${r.windows}, corr median ${r.medianCorr.toFixed(4)} min ${r.minCorr.toFixed(4)}, lag jumps ${r.lagJumps}, drift ${r.driftSamplesPerSecond.toFixed(3)}/s` : 'missing');
}
const title = shot('movie', 64), title2 = shot('movie', 72);
check('title screen after the skip: bgm_title (oga_bgm.afs 0x80BD) plays and the picture is up', /-> music \(stream: slot \d file 0x80BD\)/.test(movieLog) && title && title.mean > 40 && title2 && blockDiff(title.img, title2.img) < 25,
  title ? `brightness ${title.mean.toFixed(0)}, 64 s vs 72 s diff ${title2 ? blockDiff(title.img, title2.img).toFixed(1) : '?'}` : 'missing');

// --- battle --------------------------------------------------------------------------------------------------------
const trace = [...battleLog.matchAll(/\[opga\] battle t=(\d+)s retraces=(\d+) start=([-\d.]+) remaining=([-\d.]+) elapsed=([-\d.]+)/g)]
  .map((m) => ({ t: Number(m[1]), retraces: Number(m[2]), start: Number(m[3]), rem: Number(m[4]) }));
const live = trace.filter((x) => x.start > 6000 && x.start < 6200);
check('battle settings took: round timer starts at 6099 (Time Limit 60: 60 x 100 + 99)', live.length > 10, `${live.length} traced seconds with start 6099`);
// Timer rate while it runs: 10/9 per frame at 60 Hz = 66.67 per second. The game itself holds the countdown at times
// (800A2C38 skips it while some battle flags are set, e.g. during a special's cut-in), so the median of the per-second
// decrements is judged, not the end-to-end average.
const deltas = [];
for (let i = 1; i < live.length; i++) if (live[i].t === live[i - 1].t + 1 && live[i].rem < live[i - 1].rem) deltas.push(live[i - 1].rem - live[i].rem);
deltas.sort((a, b) => a - b);
const rate = deltas.length ? deltas[Math.floor(deltas.length / 2)] : 0;
check('battle timer runs at the game\'s rate (10/9 per frame: 66.67 per second, one count per 1.5 s)', deltas.length > 20 && Math.abs(rate - 66.667) < 1.2,
  `median ${rate.toFixed(2)} per second over ${deltas.length} s (min ${deltas[0]?.toFixed(1)}, max ${deltas[deltas.length - 1]?.toFixed(1)})`);
const vi = trace.length > 20 ? (trace[trace.length - 1].retraces - trace[0].retraces) / (trace[trace.length - 1].t - trace[0].t) : 0;
check('VI retraces at 60 Hz', Math.abs(vi - 60) < 1, `${vi.toFixed(2)} per second`);
// The end: the timer stops (KO: above 0; time out: at 0), then the battle parameters are cleared.
const lastLive = live[live.length - 1];
const endIdx = live.findIndex((x, i) => i > 3 && x.rem === live[i - 1].rem && live[i - 1].rem === live[i - 2].rem);
const ended = endIdx > 0 || (lastLive && lastLive.rem <= 0);
const cleared = lastLive ? trace.some((x) => x.t > lastLive.t && x.start === 0) : false;
const endT = endIdx > 0 ? live[endIdx - 2].t : lastLive?.t;
check('the round ends (timer stops: KO, or runs out) and the battle is left', ended && cleared,
  ended ? `ended at ${endT} s with ${(live[Math.max(0, endIdx - 2)]?.rem ?? 0).toFixed(1)} left (${(live[Math.max(0, endIdx - 2)]?.rem ?? 0) > 0 ? 'KO' : 'time'}), parameters cleared ${cleared}` : 'timer never stopped');
// Sound of the battle in order: stage music, the fighters' opening lines, the announcer, the victory jingle, a win line.
const ids = [...battleLog.matchAll(/-> (?:music|voices) \(stream: slot \d file 0x([0-9A-F]{4})\)/g)].map((m) => parseInt(m[1], 16) - 0x8000);
const firstAt = (pred) => ids.findIndex(pred);
const stageBgm = firstAt((n) => n >= 143 && n <= 192 && n !== 189 && n !== 190 && n !== 192);
const startLine = firstAt((n) => n >= 228 && n <= 290);   // bs_*: a fighter's line at the start
const fightCall = firstAt((n) => n === 866);               // sa_def_ft
const winJingle = firstAt((n) => n === 441);               // jing_win
const winLine = ids.findIndex((n, i) => i > winJingle && n >= 762 && n <= 815);   // ws_*: the winner's line
check('battle sounds in order: stage music, opening lines (bs_*), "fight" call (sa_def_ft), victory jingle (jing_win), win line (ws_*)',
  stageBgm >= 0 && startLine > stageBgm && fightCall > startLine && winJingle > fightCall && winLine > winJingle,
  `stream ids: ${ids.map((n) => `0x${(n + 0x8000).toString(16)}`).join(' ')}`);
const eff = [...battleLog.matchAll(/categories music \d+ effects (\d+)/g)].map((m) => Number(m[1]));
check('battle effects (hits, specials) are heard', eff.filter((x) => x > 1000).length >= 10, `${eff.filter((x) => x > 1000).length} seconds with effects`);
// Screenshots: the fight is drawn; after the end the game is back at the character select.
const fightShots = [126, 150, 180].map((t) => shot('battle', t));
check('the fight is drawn (bright, changing shots at 126 / 150 / 180 s)', fightShots.every((s) => s && s.mean > 30) && blockDiff(fightShots[0].img, fightShots[1].img) > 3,
  fightShots.map((s) => (s ? s.mean.toFixed(0) : '?')).join(' '));
const after = (summary?.runs?.battle?.shots ?? []).filter((t) => endT != null && t >= endT + 20).map((t) => ({ t, s: shot('battle', t) }));
check('after the round the game is back in the menus (a later shot is drawn, bgm_modsel or the character select music plays again)',
  after.length >= 1 && after.every((x) => x.s && x.s.mean > 20) && ids.lastIndexOf(142) > winJingle,
  `shots ${after.map((x) => x.t).join(',')}; bgm_modsel after the jingle: ${ids.lastIndexOf(142) > winJingle}`);

// --- docs ----------------------------------------------------------------------------------------------------------
const status = read(path.join(ROOT, 'STATUS.md'));
const m9 = status.split(/\r?\n/).find((l) => /^\|\s*M9\s*\|/.test(l)) || '';
check('STATUS.md M9 row is done', /\|\s*done\s*\|/.test(m9), m9.slice(0, 120));

let failed = 0;
for (const r of results) {
  if (!r.ok) failed++;
  console.log(`${r.ok ? 'PASS' : 'FAIL'}  ${r.name}${r.detail ? `  (${r.detail})` : ''}`);
}
console.log(`[m9-gate] ${results.length - failed}/${results.length} checks pass`);
process.exit(failed ? 1 : 0);
