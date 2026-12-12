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
| M1 | `rebind`: runtime SDK bindings re-pointed at GOQEAF, `check-bindings.mjs` clean | first pass done (2026-12-12): 99/99 bindings ok; 110 TODO addresses and 255 unbound registrations open |
| M2 | Translate + compile + link with the GameCube aurora set | open |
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

## Current blocker

The OS thread layer has no GOQEAF address: `OSCreateThread`, `OSInitContext`, `OSLoadContext`, `OSExitThread`,
`__OSTimeToSystemTime` and `__OSDefaultPowerCallback` have no Dolphin signature match for this 2004 SDK build at all
(not even an ambiguous one), and are not in `MAP.txt` by name. What that leaves in the runtime:

- `OPGA_UNBOUND` (the game's own translated function runs instead of the HLE): `OSCreateThread` (`os_thread.cpp:379`),
  `OSExitThread` (`os_thread.cpp:405`) and `OSLoadContext` (`os_context.cpp:167`). The HLE for `OSLoadContext` exists
  because, per its comment (`os_context.cpp:84`), the real function's privileged `mtspr` / `rfi` cannot be translated,
  so the translated `OSLoadContext` is expected to be the first thing that breaks once thread switching starts.
- `OPGA_TODO` (poison address, fatal when reached): `OSInitContext` and `OSExitThread` inside `OSCreateThread_HLE`
  (`os_thread.cpp:303` / `:306`, unreachable while that HLE is unbound), `__OSTimeToSystemTime` (`os_alarm.cpp:422`),
  `__OSDefaultPowerCallback` (`os_interrupt.cpp:403`) and `OSLoadContext` in the native-dispatch check
  (`guest_abi/dispatch.h:235`).

They have to be named from the Ghidra project `opga` (which is not open in the Ghidra GUI yet: open
`E:\reverse_engineering\ghidra\opga.gpr`).

## Next steps

1. Open Ghidra project `opga` and name the OS thread functions above (SDK naming batch, `projects/opga/sdk_names.tsv`),
   then rerun `build.ps1 -Stage map` and `-Stage rebind`.
2. Settle the 21 ambiguous SDK names (`map_report.json` `sdkAmbiguousNames`) in `projects/opga/sdk_names.tsv`, and
   resolve the remaining OS / VI / DVD / GX / AX TODO rows (one `opga-recomp` rebind batch per library,
   `rebind_overrides.tsv` rows citing GOQEAF instructions).
3. `build.ps1 -Stage translate`, `configure`, `compile`: the first full link with the GameCube aurora set (M2).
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
  "measured": "2026-12-12T12:05:26.697Z",
  "mapStarts": 10974,
  "mapNamed": 546,
  "mapSdkNamed": 506,
  "rebindMappedDistinct": 104,
  "rebindUnbound": 255,
  "rebindTodoDistinct": 110,
  "executables": []
}
```
<!-- metrics:end -->
