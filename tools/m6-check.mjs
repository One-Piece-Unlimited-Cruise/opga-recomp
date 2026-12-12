#!/usr/bin/env node
// M6 check: the keyboard and mouse drive the GameCube controller on port 1 (hle/opga/pad.cpp) and the game acts on it.
//
// Two runs of build/native/opga-recomp.exe through tools/run.ps1 with OPGA_INPUT_SCRIPT, which pushes real SDL key,
// mouse-button, wheel and motion events (the same path as a keyboard and a mouse: aurora's key bindings, the runtime
// mouse layer, the F10 overlay's input block). No OPGA_PAD_SCRIPT: every press comes from host input.
//   1  bindings (headless): every key and mouse input of the scheme once, then the F10 overlay case (F10 opens it,
//      left mouse and Space do nothing while it is open, Esc closes it without pressing START, left mouse works
//      again). The log has the guest PADStatus read back from guest memory and the game's own decoded input word.
//   2  play (windowed): from an empty memory card to the Sea Map with the keyboard and mouse only: left mouse on NO
//      retries the card, Left + left mouse cancels, Enter / Esc / left mouse get past the logos and the opening movie,
//      the mouse wheel moves the main-menu cursor down and back up, left mouse opens Grand Adventure, the captain, the
//      intro pages; then a middle-button drag pans the Sea Map and W moves its cursor. Screenshots go with it.
// Artifacts go to build/logs/m6/ (run1.log, run2.log, run2_<sec>.png, summary.json); tools/m6-gate.mjs judges them.
// The dev user-data card folder (build/native/UserData/USA) is moved aside and restored afterwards.
//
// Usage: node tools/m6-check.mjs   (about 2.5 minutes; opens the game window once)

import fs from 'node:fs';
import path from 'node:path';
import { spawnSync } from 'node:child_process';
import { fileURLToPath } from 'node:url';

const ROOT = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
const OUT = path.join(ROOT, 'build', 'logs', 'm6');
const USA = path.join(ROOT, 'build', 'native', 'UserData', 'USA');
const BACKUP = path.join(ROOT, 'build', 'native', 'UserData', 'USA.m6-backup');
const EXE = path.join(ROOT, 'build', 'native', 'opga-recomp.exe');

// Times count from the game's first PADRead. "INPUT:duration".
export const SCRIPT_1 = [
  '6:KEY_W:0.3', '7:KEY_A:0.3', '8:KEY_S:0.3', '9:KEY_D:0.3',
  '10:MOUSE_LEFT:0.3', '11:MOUSE_RIGHT:0.3', '12:KEY_F:0.3', '13:KEY_Space:0.3', '14:KEY_Q:0.3', '15:KEY_E:0.3',
  '16:KEY_Tab:0.3', '17:KEY_Return:0.3', '18:KEY_Escape:0.3',
  '19:KEY_Up:0.3', '20:KEY_Down:0.3', '21:KEY_Left:0.3', '22:KEY_Right:0.3',
  '23:WHEEL_UP', '24:WHEEL_DOWN',
  '25:DRAG_4_0:1', '27:DRAG_0_-4:1', '29:DRAG_-4_0:1', '31:DRAG_0_4:1',
  '33:KEY_I:0.3', '34:KEY_J:0.3', '35:KEY_K:0.3', '36:KEY_L:0.3',
  '37:MOUSE_MIDDLE:0.5',
  '38.5:KEY_F10:0.2', '39.5:MOUSE_LEFT:0.3', '40.5:KEY_Space:0.3', '41.5:KEY_Escape:0.2', '43:MOUSE_LEFT:0.3',
].join(';');

export const SCRIPT_2 = [
  '8:MOUSE_LEFT:0.2',                          // "Cancel load of save data?" on NO: check the card again
  '12:KEY_Left:0.2', '13:MOUSE_LEFT:0.2',      // YES: cancel
  '20:KEY_Return:0.2', '24:MOUSE_LEFT:0.2',    // past "Cancelled ..." to the logos
  '34:KEY_Escape:0.2', '38:MOUSE_LEFT:0.2',    // START: opening movie, left mouse skips it
  '48:KEY_Return:0.2',                         // title: START -> main menu
  '51:WHEEL_DOWN', '53:WHEEL_UP',              // main menu cursor down to Grand Battle and back to Grand Adventure
  '55:MOUSE_LEFT:0.2',                         // Grand Adventure: captain select
  '59:MOUSE_LEFT:0.2', '63:MOUSE_LEFT:0.2', '67:MOUSE_LEFT:0.2', '71:MOUSE_LEFT:0.2', '75:MOUSE_LEFT:0.2', // Luffy, pages
  '83:DRAG_4_0:2.5', '87:DRAG_0_-4:2.5',       // Sea Map: middle-button drag pans the view
  '91:KEY_W:1.5',                              // control stick: the Sea Map cursor
].join(';');
// Screenshot times (run time, about 1 to 1.5 s after script time).
export const SHOTS_2 = [10, 15, 52.5, 54.5, 80, 82, 84, 86, 88, 90, 94];

function run(seconds, script, extraArgs) {
  const started = Date.now();
  const r = spawnSync('powershell', ['-ExecutionPolicy', 'Bypass', '-File', path.join(ROOT, 'tools', 'run.ps1'), '-Seconds', String(seconds), ...extraArgs], {
    cwd: ROOT, encoding: 'utf8', env: { ...process.env, OPGA_PAD_SCRIPT: '', OPGA_INPUT_SCRIPT: script }, windowsHide: true,
  });
  const log = path.join(ROOT, 'build', 'logs', 'run.log');
  // run.ps1 exits 3 when another instance runs, and its log would then be the previous run's: never judge that.
  if (r.error || !fs.existsSync(log) || fs.statSync(log).mtimeMs < started) {
    throw new Error(`run.ps1 did not produce a new log (exit ${r.status}${r.error ? `, ${r.error.message}` : ''})`);
  }
  return fs.readFileSync(log, 'utf8');
}

if (process.argv[1] && path.resolve(process.argv[1]) === fileURLToPath(import.meta.url)) {
  fs.mkdirSync(OUT, { recursive: true });
  for (const f of fs.readdirSync(OUT)) fs.rmSync(path.join(OUT, f), { force: true, recursive: true });
  if (fs.existsSync(BACKUP)) throw new Error(`${BACKUP} exists: restore or remove it first`);
  const hadCard = fs.existsSync(USA);
  if (hadCard) fs.renameSync(USA, BACKUP);
  try {
    fs.writeFileSync(path.join(OUT, 'run1.log'), run(47, SCRIPT_1, ['-Headless']));
    fs.rmSync(USA, { recursive: true, force: true });
    fs.writeFileSync(path.join(OUT, 'run2.log'), run(97, SCRIPT_2, ['-ShotAt', SHOTS_2.join(',')]));
    const shots = [];
    for (const t of SHOTS_2) {
      const src = path.join(ROOT, 'build', 'logs', `run_${t}.png`);
      if (fs.existsSync(src)) { fs.copyFileSync(src, path.join(OUT, `run2_${t}.png`)); shots.push(t); }
    }
    fs.writeFileSync(path.join(OUT, 'summary.json'), JSON.stringify({ at: new Date().toISOString(), exe: EXE, exeMtimeMs: fs.statSync(EXE).mtimeMs, script1: SCRIPT_1, script2: SCRIPT_2, shots }, null, 1));
    console.log(`[m6-check] done: ${shots.length}/${SHOTS_2.length} screenshots`);
  } finally {
    fs.rmSync(USA, { recursive: true, force: true });
    if (hadCard) fs.renameSync(BACKUP, USA);
  }
}
