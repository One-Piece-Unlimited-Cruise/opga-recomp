# One Piece: Grand Recompilation: status

The hand-off between sessions. Read this first; update it last. One iteration of the loop is described in
[LOOP.md](LOOP.md). Measured numbers live in the metrics block below (rewritten by `node programs/Recomp/tools/status.mjs`).

**Baseline (2026-12-12, version 0.9.0, scaffold).** The recompilation targets One Piece Grand Adventure (GameCube
NTSC-U `GOQEAF`, project `projects/opga/`). The code base is a copy of the tracked tree of *One Piece: Recompiled
Adventure* 1.0.0 (Unlimited Adventure, Wii `RIPEAF`, repository `opua-recomp`), which began as the Unlimited Cruise 2
and Unlimited Cruise 1 recompilations, which began as WiiCompiled (Mario Kart Wii). All of those are **Wii** games;
OPGA is a **GameCube** game on an earlier Ganbarion engine with CRI middleware (ADX, AFS, Sofdec).

Done in the scaffold:

- **Identity.** Names, ids, the launcher (`OpgaRecomp.Setup.*`), the CMake target (`opga_recomp` → `opga-recomp.exe`),
  environment variables (`OPGA_*`), the log tag (`[opga]`), `.recomp.json` (system GameCube, serial `GOQEAF`) and the
  version (`launcher/Directory.Build.props`, 0.9.0). Region facts in `runtime/include/guest_abi/guest_region.h`: game
  code `GOQE`, NTSC; MEM1 arena lo `0x8040E4A0` is derived from the stack top and **not confirmed**.
- **Project inputs** `projects/opga/`: `recomp.yml` (DOL SHA-256, 24 MiB MEM1, r13 `0x803FFDA0`, r2 `0x80400FC0`, entry
  `0x80003154`), `ghidra_functions.txt` (9,209 functions, headless export of Ghidra project `opga`), `dsy_matches.txt`
  (Dolphin `totaldb.dsy`: 3,335 matched, 1,156 ambiguous), `map_config.json` (two SDK spans, four fixed boot symbols,
  the evidence in its `notes`) and `MAP.txt` / `map_report.json` (10,974 starts, 506 SDK names). The OPUA project data
  was not copied.
- **aurora for GameCube** (`runtime/CMakeLists.txt`, `MKW_AURORA_LINK_TARGETS`): `AURORA_TARGET_RVL` stays off (aurora's
  Dolphin SDK side), `AURORA_ENABLE_CARD` is on, and `aurora::os` (AR / ARQ) and `aurora::card` are linked beside
  `aurora::gx` / `pad` / `si` / `vi` / `mtx` everywhere aurora is linked (runtime library, products, prebuilt package
  export and its producers `launcher/Prepare-NativePrebuilt.*`, macOS compile check). `main.cpp` sets
  `AuroraConfig.mem2Size = ARAM_DEFAULT_SIZE` (16 MiB ARAM for `ARInit`) and `mem1Size = 0` (the runtime owns MEM1).
- **Removed** (Unlimited Adventure engine code, bound to `RIPEAF` addresses): `hle/opua` ai_view, dev_menu, dev_pages,
  fishing_pc, pc_pictures + `pc_art.inc` + `tools/pcart_gen`, wiimote_opua, wpad_info_opua, sound_opua, gx_opua, vi_opua
  and coroutine. Kept in `runtime/src/hle/opga/`: `guest_call.h`, `gx_texel.h`, the switch header and the milestone /
  status module (no game addresses: GXInit, GXBegin, GXCopyDisp and DVDReadPrio markers only).
- **Dev tools for the GameCube layout.** The disc is `data/extract/sys` + `data/extract/files` (no `DATA/` partition
  level): `tools/build.ps1` (translate entry read from `recomp.yml`), `tools/run.ps1`, `tools/make-icon.mjs` (product
  icon from the GameCube banner `files/opening.bnr`, BNR1 96x32 RGB5A3, centred on a square).
- The slim LLVM toolchain still comes from the `opua-recomp` release `toolchain-llvm-22.1.8-r4`
  (`launcher/prepare-portable-tools.sh`) until this repository publishes its own.

Comments in `runtime/src` that describe Unlimited Adventure behaviour say "OPUA"; every guest address in
`runtime/src/hle/**` (`MKW_GADDR`, `PPC_NATIVE_OVERRIDE`, `OPGA_TODO`, `OPGA_UNBOUND`) is still a `RIPEAF` address with
its `/*mkw:…*/` origin. None of them is evidence for OPGA.

## Milestones

| # | Milestone | State |
|---|---|---|
| M0 | Scaffold: identity, manifest, function map, aurora for GameCube | done (2026-12-12) |
| M1 | `rebind`: runtime SDK bindings re-pointed at GOQEAF, `check-bindings.mjs` clean | first pass done (2026-12-12): 103/103 bindings ok; 107 TODO addresses and 251 unbound registrations open |
| M2 | Translate + compile + link with the GameCube aurora set | done (2026-12-12): `opga-recomp.exe` links; not run yet |
| M3 | Wii-only runtime layers replaced (memory map, boot globals, DVD, IOS / NAND / SC / ES / WPAD / BT / WC24 off) | open |
| M4 | Boot to `main` (OSInit, `[opga] milestone main`) | open |
| M5 | First GX frame, VI | open |
| M6 | GameCube controller through PAD (aurora::pad), keyboard / mouse mapping | open |
| M7 | Audio: AI / DSP / AX or the game's own mixer, ARAM through aurora AR / ARQ, CRI ADX streams | open |
| M8 | Memory-card saves through CARD (aurora::card) | open |
| M9 | Sofdec movies (`movie/*.sfd`), title screen, a battle | open |
| M10 | Launcher: GameCube disc check and extraction (no partitions), memory card instead of NAND / SYSCONF | open |

**Rebind, first pass (2026-12-12).** `build.ps1 -Stage rebind` re-pointed the runtime at GOQEAF by symbol name
(`projects/opga/rebind_report.md`): 106 sites (104 addresses) mapped, 255 registrations `OPGA_UNBOUND` (the translated
SDK code runs instead), 125 address uses (110 distinct) `OPGA_TODO` (fatal when reached). `check-bindings.mjs`: 99
bindings, 99 ok (each on a MAP function start whose Dolphin-signature name matches the MKWii symbol). Bound by name:
OSReport / OSPanic, the OS thread switch and interrupt core (OSSaveContext, OSSetCurrentContext, OSSleepThread,
OSWakeupThread, OSResumeThread, OSCancelThread, SelectThread, __OSMaskInterrupts ...), alarms, cache, DVDLowRead /
LowSeek / LowInquiry / LowReadDiskID and DVDRead(Abs)AsyncPrio, VIInit / VIWaitForRetrace / VISetNextFrameBuffer /
VIFlush, 48 GX functions, AIInit / AIInitDMA, DSPInit / DSPAddTask, EXI, SIInit, PADReset / PADRecalibrate.
`rebind_overrides.tsv` and `native_entries.tsv` exist with no rows yet.

Open rows per library (TODO distinct / unbound): OS 23 / 65, VI 13 / 11, DVD 1 / 6, GX 19 / 84, AX/DSP/AI 26 / 16,
NAND/ISFS/IOS 27 / 55, SC 3 / 14, WPAD/KPAD/BT 0 / 3, NW4R 0 / 1. The NAND/ISFS/IOS, SC and WPAD rows are Wii-only
and go away with M3 rather than being bound. The bindings carry RVL-SDK semantics: GameCube versions of the same
function (DVDLow* on the DI registers instead of IOS `/dev/di`, OSInit without IOS, VI without the Wii modes) still have
to be checked against GOQEAF in Ghidra before the boot can be trusted.

**OS context and thread functions named (2026-12-12).** From their code in Ghidra `opga` (vault
`entities/main-dol-layout`, "OS context and thread functions"), in `projects/opga/sdk_names.tsv`: `OSGetCurrentContext`
801F7420, `OSLoadContext` 801F74AC, `OSClearContext` 801F75BC, `OSInitContext` 801F75E0, `__OSReschedule` 801FC9EC,
`OSCreateThread` 801FCA1C, `OSExitThread` 801FCC04. Not in GOQEAF, recorded as `unbound` in `rebind_overrides.tsv`:
`__OSTimeToSystemTime` (only `__OSGetSystemTime` reads 0x800030D8), `OSSetPeriodicAlarm` (dead-stripped: `OSSetAlarm`
801F62D0 is followed by `OSCancelAlarm` 801F6338) and `__OSDefaultPowerCallback` (RVL power button). After `map` +
`rebind`: 113 sites (109 addresses) mapped, 251 unbound, 122 TODO uses (107 distinct); `check-bindings.mjs` 103/103,
now including the `OSLoadContext`, `OSClearContext`, `OSCreateThread` and `OSExitThread` HLEs.

**Translator: absolute branches outside the image (2026-12-12).** The first `translate` stopped at depth 4 with
"Address 0x00000060 is outside the loaded RAM image": GOQEAF's `__OSDBJump` template (801F5E5C) is `bla 0x60`, which
`OSExceptionInit` copies to low memory and never runs at its DOL address (the Wii DOLs have no `bla`). Target discovery
(`Translator.Cli/Program.cs`, `DiscoverTranslationTargetsCore`) now skips branch and call targets outside the loaded
image; the call site still lowers to `InvokeDirectCpu<0x00000060u>`, which reports the missing target if reached. Test
`AbsoluteCallOutsideTheImageIsNotQueuedForTranslation` (fails without the fix); translator suite 744/744.

**Map: Ghidra loop splits (2026-12-12).** The second `translate` stopped in code generation: "State-free ABI at
0x802CB2F4 retained CpuContext access: InvokeDirectCpu<0x802CB314u>". 802CB2F4 is `b 802CB314`, and 802CB314 is the
loop test that branches back into 802CB2F8: one bottom-tested loop that Ghidra `opga` splits into a one-instruction
`thunk_FUN_802cb314` and a function at the test. A scan of all 17 Ghidra thunks found 11 such splits. `map_config.json`
now lists the 11 loop tests under `notStarts` (with the evidence), and `build-function-map.mjs` drops `notStarts`
from the map (10,963 starts). Ghidra itself is unchanged (its inline scripts are disabled, and recreating the function
by hand gives the same split). With that, `translate` completes: 11,061 functions, data init and build shards written.

**First full build (2026-12-12).** `build.ps1 -Stage translate` (11,061 functions), `-Stage configure` and
`-Stage compile` exit 0: `build/native/opga-recomp.exe` (54,711,296 bytes) links against `libaurora_gx`, `pad`, `si`,
`vi`, `mtx`, `core`, `os` and `card`. No runtime code calls CARD or AR / ARQ yet, so the linker pulls none of their
objects (`CARDInit` / `ARInit` are not in the exe; `PADRead` is). The executable has not been run. Note: a build
directory configured with `-DMKW_BUILD_PRODUCTS=OFF` keeps that in its cache; `build.ps1 -Stage configure` does not
reset it (`cmake -DMKW_BUILD_PRODUCTS=ON build/native` does).

## Current blocker

The first run (M3 / M4) has not been tried: the runtime still sets up the Wii memory map, low-memory globals and the
IOS / NAND layer, so the next step is the GameCube memory map and boot globals, then `tools/run.ps1 -Seconds 20`.

## Next steps

1. `tools/run.ps1 -Seconds 20 -Headless` once the GameCube memory map is in (step 6); read `build/logs/run.log`.
2. The bound `OSCreateThread` HLE (`os_thread.cpp`) still has `OPGA_TODO` uses at lines 322-323 (MKWii 80347130 /
   80385AA8): their `Memory::Contains` guard skips them, so it never runs GOQEAF's slow path (`*(0x80364A50) != 0`:
   SRR1 |= 0x900, the FPU flag at +0x1A2, FPRs filled with -1); it also writes 0 where the game writes 0xFFFFFFFF.
3. Settle the 21 ambiguous SDK names (`map_report.json` `sdkAmbiguousNames`) in `projects/opga/sdk_names.tsv`, and
   resolve the remaining OS / VI / DVD / GX / AX TODO rows (one `opga-recomp` rebind batch per library,
   `rebind_overrides.tsv` rows citing GOQEAF instructions).
4. Confirm the map's SDK span ends (801F5438, 80231254, 802B8434, 802BBB9C) and `memcpy` in Ghidra project `opga`.
5. Confirm the MEM1 arena lo in OPGA's OSInit (`guest_region.h`).
6. Memory map for GameCube in `memory.cpp` / `system_bridge.cpp`: no MEM2 / MEM2_PHYS / IOS regions, GameCube low-memory
   globals (`0x80000000` disc id with magic `0xC2339F3D` at `+0x1C`, console type, arena, bus / CPU clocks). The DVD
   layer reads `data/extract` (`sys/`, `files/`), and the Wii-only `DVDLowReadDiskID` path (IOS `/dev/di`) is replaced.
7. Port the input layer: `hle/input/pad.cpp` routes PADRead to aurora's PAD (aurora::pad), with the keyboard / mouse
   bindings of `input_bindings` mapped to the GameCube controller.
8. Port saves: CARD HLE onto aurora::card (GCI folder per game under the user data folder).
9. The launcher (Windows, Linux, macOS) still validates and extracts a Wii disc into `assets/DATA`; teach it the
   GameCube layout and drop the SYSCONF / NAND steps.

## Temporary debug edits

None.

<!-- metrics:begin (tools/status.mjs) -->
```json
{
  "measured": "2026-12-12T12:17:40.212Z",
  "mapStarts": 10963,
  "mapNamed": 553,
  "mapSdkNamed": 506,
  "rebindMappedDistinct": 109,
  "rebindUnbound": 251,
  "rebindTodoDistinct": 107,
  "translatedFunctions": 11061,
  "translateOk": true,
  "compileErrors": 0,
  "compileLastLine": "[546/547] Linking CXX executable opga-recomp.exe",
  "executables": [
    "opga-recomp.exe"
  ]
}
```
<!-- metrics:end -->
