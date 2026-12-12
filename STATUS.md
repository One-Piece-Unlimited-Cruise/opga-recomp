# One Piece: Recompiled Grand Adventure: status

The hand-off between sessions. Read this first; update it last. One iteration of the loop is described in
[LOOP.md](LOOP.md). Measured numbers live in the metrics block below (rewritten by `node programs/Recomp/tools/status.mjs`).

**Baseline (2026-12-12, version 0.1.0, scaffold).** The recompilation targets One Piece Grand Adventure (GameCube
NTSC-U `GOQEAF`, project `projects/opga/`). The code base is a copy of the tracked tree of *One Piece: Recompiled
Adventure* 1.0.0 (Unlimited Adventure, Wii `RIPEAF`, repository `opua-recomp`), which began as the Unlimited Cruise 2
and Unlimited Cruise 1 recompilations, which began as WiiCompiled (Mario Kart Wii). All of those are **Wii** games;
OPGA is a **GameCube** game on an earlier Ganbarion engine with CRI middleware (ADX, AFS, Sofdec).

Done in the scaffold:

- **Identity.** Names, ids, the launcher (`OpgaRecomp.Setup.*`), the CMake target (`opga_recomp` → `opga-recomp.exe`),
  environment variables (`OPGA_*`), the log tag (`[opga]`), `.recomp.json` (system GameCube, serial `GOQEAF`) and the
  version (`launcher/Directory.Build.props`, 0.1.0). Region facts in `runtime/include/guest_abi/guest_region.h`: game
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
| M1 | `rebind`: runtime SDK bindings re-pointed at GOQEAF, `check-bindings.mjs` clean | open |
| M2 | Translate + compile + link with the GameCube aurora set | open |
| M3 | Wii-only runtime layers replaced (memory map, boot globals, DVD, IOS / NAND / SC / ES / WPAD / BT / WC24 off) | open |
| M4 | Boot to `main` (OSInit, `[opga] milestone main`) | open |
| M5 | First GX frame, VI | open |
| M6 | GameCube controller through PAD (aurora::pad), keyboard / mouse mapping | open |
| M7 | Audio: AI / DSP / AX or the game's own mixer, ARAM through aurora AR / ARQ, CRI ADX streams | open |
| M8 | Memory-card saves through CARD (aurora::card) | open |
| M9 | Sofdec movies (`movie/*.sfd`), title screen, a battle | open |
| M10 | Launcher: GameCube disc check and extraction (no partitions), memory card instead of NAND / SYSCONF | open |

## Current blocker

`rebind` has not run for OPGA: `projects/opga/rebind_report.md` does not exist and the runtime's bindings are all
`RIPEAF` addresses. The translate stage registers natives at those addresses, so it cannot give a valid build yet.

## Next steps

1. Run `powershell -File programs/Recomp/tools/build.ps1 -Stage rebind` and read `projects/opga/rebind_report.md`.
   GameCube SDK functions share most names with the RVL SDK (OSInit, DVDReadPrio, GXInit, VIInit, PADRead, AIInit,
   DSPInit, ARInit), so most SDK bindings should map by name; Wii-only ones (IOS, NAND, ISFS, ES, SC, WPAD, KPAD, WUD,
   BTE, USB, WENC, HBM, WC24) become `OPGA_UNBOUND`. Check the 21 ambiguous SDK names (`map_report.json`
   `sdkAmbiguousNames`) and settle them in `projects/opga/sdk_names.tsv`.
2. Confirm the map's SDK span ends (801F5438, 80231254, 802B8434, 802BBB9C) and `memcpy` in Ghidra project `opga`.
3. Confirm the MEM1 arena lo in OPGA's OSInit (`guest_region.h`).
4. Memory map for GameCube in `memory.cpp` / `system_bridge.cpp`: no MEM2 / MEM2_PHYS / IOS regions, GameCube low-memory
   globals (`0x80000000` disc id with magic `0xC2339F3D` at `+0x1C`, console type, arena, bus / CPU clocks). The DVD
   layer reads `data/extract` (`sys/`, `files/`), and the Wii-only `DVDLowReadDiskID` path (IOS `/dev/di`) is replaced.
5. Port the input layer: `hle/input/pad.cpp` routes PADRead to aurora's PAD (aurora::pad), with the keyboard / mouse
   bindings of `input_bindings` mapped to the GameCube controller.
6. Port saves: CARD HLE onto aurora::card (GCI folder per game under the user data folder).
7. The launcher (Windows, Linux, macOS) still validates and extracts a Wii disc into `assets/DATA`; teach it the
   GameCube layout and drop the SYSCONF / NAND steps.

## Temporary debug edits

None.

<!-- metrics:begin (tools/status.mjs) -->
```json
{
  "measured": "2026-12-12T11:50:11.546Z",
  "mapStarts": 10974,
  "mapNamed": 546,
  "mapSdkNamed": 506,
  "executables": []
}
```
<!-- metrics:end -->
