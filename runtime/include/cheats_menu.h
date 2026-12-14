#pragma once

// The Cheats item in the battle pause menu ([game] cheats_menu, on by default; cheats_menu.cpp): the Dolphin patch
// BP-001 (programs/CheatsMenu, opga-work catalog) done by the runtime instead of in main.dol.

#include "guest_abi/guest_region.h"
#include "runtime_config.h"

#include <cstdint>
#include <cstdlib>

namespace CheatsMenu {

// Guest memory for the cheat flags, the selector table and the label textures: the start of the OS arena, which the
// game's OSInit takes from BootInfo arenaLo (0x80000030) when it is set (801F57DC-801F57FC). With the menu on, the
// runtime seeds arenaLo this much higher (system_bridge.cpp), so the game's heaps start after the block.
inline constexpr uint32_t kBlockSize = 0x10000;  // the tables and 11 label textures take about 0xC300
inline uint32_t BlockBase() { return ::GuestRegion::CurrentFacts().mem1ArenaLo; }

// Whether the menu is on for this run ([game] cheats_menu; OPGA_HLE_CHEATS=0 turns it off for one run). Inline, so
// system_bridge.cpp (and its unit test) can decide the arena without linking cheats_menu.cpp.
inline bool Enabled() {
    static const bool enabled = [] {
        const char* v = std::getenv("OPGA_HLE_CHEATS");
        return RuntimeConfigFile::CheatsMenu() && !(v && v[0] == '0');
    }();
    return enabled;
}

} // namespace CheatsMenu
