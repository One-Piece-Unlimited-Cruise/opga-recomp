#pragma once

#include <cstdint>

// GameCube video interface (VI) registers the runtime answers directly. VI itself is replaced at the function level
// (hle/vi.cpp), but GOQEAF's OS font code reads one VI register inline: OSGetFontEncode 801F9994, OSLoadFont 801F9D1C
// and the font texel routine 801F9F98 each read the DTV status register (VIDTVSTATUS, 0xCC00206E) when
// *(u32*)0x800000CC is 0 (NTSC) and pick Shift-JIS when bit 1 is set, ANSI otherwise. A retail NTSC-U console reports 0
// there: no Japanese-console bit and no component cable (bit 0). Every other VI register stays blocked.
inline constexpr uint32_t kGcViDtvStatus = 0xCC00206Eu;

inline bool GcViRegs_Read16(uint32_t address, uint16_t& value) {
    if (address != kGcViDtvStatus) return false;
    value = 0;
    return true;
}
