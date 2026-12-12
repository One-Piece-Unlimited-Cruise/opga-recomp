#pragma once

#include <cstdint>

// GameCube processor interface (PI) registers the runtime answers directly. Interrupts are dispatched by the runtime,
// not through PI, but GOQEAF's OSGetResetButtonState 801FB40C (from the controller poll 80257BFC, which the main loop reaches through the table walker 80257E10)
// reads the interrupt cause register INTSR (0xCC003000) and tests bit 16, the reset switch: set means released.
// The runtime has no reset switch, so the read reports it released and no interrupt cause pending. Every other PI
// register, and writes to INTSR, stay blocked.
inline constexpr uint32_t kGcPiInterruptCause = 0xCC003000u;
inline constexpr uint32_t kGcPiResetSwitchReleased = 0x00010000u;

inline bool GcPiRegs_Read32(uint32_t address, uint32_t& value) {
    if (address != kGcPiInterruptCause) return false;
    value = kGcPiResetSwitchReleased;
    return true;
}
