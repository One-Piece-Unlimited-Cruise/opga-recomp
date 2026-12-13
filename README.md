<img width="1651" height="430" alt="One Piece: Grand Recompilation" src="docs/banner.png" />

# One Piece: Grand Recompilation

<p align="center">
  <img alt="Windows 10 / 11, x64" src="https://img.shields.io/badge/Windows-10%20%2F%2011%20%C2%B7%20x64-0078D4">
  <img alt="PowerPC static recompilation" src="https://img.shields.io/badge/PowerPC-static%20recompilation-FF9F0A">
  <img alt="Status: playable" src="https://img.shields.io/badge/status-playable-2EA44F">
  <a href="LICENSE"><img alt="License: GPLv3" src="https://img.shields.io/badge/license-GPLv3-2EA44F?logo=gnu&amp;logoColor=white"></a>
</p>

A native PC build of **Shonen Jump's One Piece: Grand Adventure** (GameCube, NTSC-U `GOQEAF`), made with static
recompilation: the game's `main.dol` is translated to C++ ahead of time and compiled into a normal Windows executable.

There is no emulator in the loop, no interpreter, no JIT and no PowerPC code at run time.

> [!IMPORTANT]
> There is no game code, no assets and no game data anywhere in this repository.
> You need your own dump of the NTSC-U disc. The translation runs on your machine against your dump, and nothing in this
> project uploads anything.

---

## State

> [!NOTE]
> Version 1.0.0. The game boots and plays: the memory-card prompt, the opening movie (also as the title screen's attract
> mode), the title screen and menus, Grand Battle (a Versus battle against the CPU through the fight, the KO and back to
> the character select), Grand Adventure up to the Sea Map, Options and memory-card saves that load on the next boot. It
> runs at 60 FPS with sound. Not every mode and stage has been played through yet. [STATUS.md](STATUS.md) has each
> milestone with its evidence and the next steps.

What works:

- **Translation**: GOQEAF's `main.dol` (checked by SHA-256, `projects/opga/recomp.yml`) is translated to C++ with the
  function map `projects/opga/MAP.txt` (10,974 function starts) and compiled with LLVM-MinGW.
- **GameCube runtime on aurora**: GX graphics, VI at 60 Hz, DVD on the extracted disc, ARAM, the GameCube AX audio
  microcode (CRI ADX music and voices, Sofdec movies), memory-card saves as GCI files in the user folder.
- **Controls**: GameCube controllers through SDL, or keyboard and mouse (see [Controls](#controls)).
- **Settings** (F10): display, audio volumes per category (music, sound effects, voices), controllers, vibration.
- **Setup**: the installer checks the disc (NTSC-U `GOQEAF` only), extracts it, translates and compiles on your machine.

## Requirements

- Windows 10 or 11, 64-bit
- A GPU with Direct3D 12 or Vulkan support
- A clean, unmodified **NTSC-U `GOQEAF`** disc image of One Piece: Grand Adventure, dumped by you.
  `main.dol` is checked by SHA-256 (`projects/opga/recomp.yml`); any other region or a modified executable is rejected.

> [!NOTE]
> Nobody here will tell you where to get the game. Dumping your own disc is on you, and links to game files won't be
> provided or tolerated.

## Controls

Gamepads connected through SDL take GameCube controller ports 1 to 4. The keyboard and mouse also drive port 1:

| Key / mouse | GameCube | Used for |
|---|---|---|
| Left mouse button | A | Accept; first attack chain |
| Right mouse button | B | Back; throw (close range) |
| F | X | Second attack chain |
| Space | Y | Jump |
| Q | L | Super, support and secret attacks (L + A / B / X) |
| E | R | Range and specialty attacks (R + A / X / B) |
| Tab | Z | Z (in Training it seems to change the Set CPU option) |
| Enter, Esc | START | Pause menu; confirm on some screens |
| W A S D | Control stick | Move, menu cursor |
| Drag with the middle mouse button | C-stick | Camera: pans the Sea Map, moves menu cursors (the fight camera frames both fighters by itself) |
| I J K L | C-stick | The same as the drag |
| Mouse wheel | D-pad up / down | Lists and menus, one press per notch |
| Arrow keys | D-pad | Menus |

The middle mouse button alone presses nothing: the game has no lock-on. Esc is START only while the F10 menu is closed;
with it open, Esc closes it. F10 opens the settings menu, where Controller lists the same table; while it is open the
game sees an idle controller. Keys rebound there are kept in `keyboard_bindings.dat` in the user folder; the wheel, the
drag and Esc are fixed.

## Audio

F10 > Audio has Master, Music (background music, jingles, the movies), Sound Effects (menu, battle and field sounds)
and Voices (spoken lines), plus Mute and its shortcut. The game's own Options > Sound (Mono by default, or Stereo) still
decides whether it mixes in stereo.

## Building from source

Owning the game is still required even if you compile everything yourself.

You'll need: .NET 11 SDK, Node.js 20+, CMake 3.25+, Ninja and LLVM-MinGW clang
(`winget install MartinStorsjo.LLVM-MinGW.UCRT`, or point `OPGA_LLVM_MINGW` at its `bin` folder).

1. Extract your disc into `data/extract` at the repository root, so that `data/extract/sys/main.dol` and
   `data/extract/files/` exist (a GameCube disc has no partitions). With Wiimm's ISO Tools:
   `wit extract <your image> <temp>` and move `<temp>/P-GOQE/sys` and `<temp>/P-GOQE/files` into `data/extract/`.
   `data/` is ignored by git; it can be a folder or a directory link.
2. Put Dolphin's `Sys/totaldb.dsy` at `data/totaldb.dsy` (or point `OPGA_DOLPHIN_DSY` at it) if you want to rerun `map`.
3. Translate and compile:

```powershell
powershell -ExecutionPolicy Bypass -File tools/build.ps1 -Stage translate
powershell -ExecutionPolicy Bypass -File tools/build.ps1 -Stage configure
powershell -ExecutionPolicy Bypass -File tools/build.ps1 -Stage compile
```

The full pipeline is `map` → `rebind` → `translate` → `configure` → `compile` (`tools/build.ps1` with no `-Stage`
runs all of them). `map` and `rebind` regenerate files that are committed: `map` needs `data/totaldb.dsy` and the
Ghidra function list `projects/opga/ghidra_functions.txt`. Logs go to `build/logs/<stage>.log`.

The translator builds and tests on its own, with no game data:

```powershell
dotnet build translator/Translator.sln -c Release
dotnet test translator/Translator.sln -c Release
```

### Layout

| Path | What |
|---|---|
| `translator/` | C# translator: DOL → IR/SSA → one C++ function per guest function |
| `runtime/` | C++ runtime: HLE of the SDK (still the Wii RVL SDK + IOS of the base) and game HLE in `runtime/src/hle/opga/` |
| `third_party/aurora/` | aurora (GX / VI / PAD / SI / CARD / AR on WebGPU + SDL3), configured for GameCube |
| `projects/opga/recomp.yml` | translator manifest: DOL hash, memory, SDA bases, entry, function map |
| `projects/opga/MAP.txt` | generated function map (Ghidra starts + Dolphin SDK signatures + thunk families) |
| `projects/opga/map_config.json` | SDK spans and fixed boot symbols for the map, with the evidence for each |
| `projects/mkwii-reference/MAP.txt` | reference SDK symbol map, used only to rebind the runtime's SDK addresses |
| `tools/` | build, run, map, rebind and status scripts (developer checkout) |
| `launcher/` | the player setup and launcher (still the Wii flow; see STATUS.md) |
| `docs/` | design notes ([reference-study.md](docs/reference-study.md)) |
| `generated/`, `build/` | outputs, never committed: they contain translated game code |

## FAQ

**Is this an emulator?**
No. Everything is compiled to native code before you press play. At run time nothing emulates a GameCube CPU or GPU.

**Do you provide the game or a prebuilt executable?**
No. The translated code is derived from the game, so it is never committed or released. You build it from your own dump.

**Which game version works?**
Only the NTSC-U release `GOQEAF`. Translating another executable against this manifest would
give a subtly broken game.

**Is it done?**
Mostly. The game boots and plays at 60 FPS with sound; not every mode and stage has been played through. See
[STATUS.md](STATUS.md).

## AI usage

AI coding tools were used during development of this project. Game behaviour is checked against the original game
running in Dolphin.

## Credits

- **[WiiCompiled](https://github.com/patchzyy/wiicompiled)** - the basis of this project: its translator, runtime,
  aurora fork and setup (`launcher/`) were taken as the starting point, through the One Piece Unlimited Cruise and
  Unlimited Adventure recompilations. GPL-3.0.
- **[aurora](https://github.com/encounter/aurora)** - the GX rendering / windowing / GameCube SDK backend. MIT.
- **[Dawn](https://dawn.googlesource.com/dawn)** - Google's WebGPU implementation behind aurora's Direct3D, Vulkan and
  OpenGL backends.
- **[Dolphin Emulator](https://github.com/dolphin-emu/dolphin)** - the reference for GameCube hardware behaviour, the SDK
  signature database used to name SDK functions, and the source of the free DSP coefficient ROM bundled with the
  runtime.

Bundled third-party components and their licenses are listed in [`THIRD-PARTY-NOTICES.md`](THIRD-PARTY-NOTICES.md).

## License

One Piece: Grand Recompilation is free software: you can redistribute it and/or modify it under the terms
of the [GNU General Public License, version 3](LICENSE) as published by the Free Software Foundation.

It is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License for more details.

Not affiliated with, endorsed by, or associated with Nintendo, Bandai Namco, Ganbarion, Eiichiro Oda, Shueisha, Toei
Animation or CRI Middleware. One Piece is a trademark of its respective owners. No game code, assets or other
intellectual property of those companies is contained in, distributed with, or obtainable through this project.
