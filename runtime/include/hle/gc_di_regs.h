#pragma once

#include <cstdint>

// GameCube DVD interface (DI) registers, 0xCC006000-0xCC00603F. Every disc access of the game is replaced at the
// function level (DVDInit, DVDLowRead / Seek / Inquiry / ReadDiskID, DVDReadAsyncPrio, ... in hle/storage/dvd.cpp),
// but GOQEAF's DVD state machine still touches the registers around those calls: DVDInit writes the status and
// cover registers, and the command dispatcher 80200F0C (its cases, e.g. 80200F50) clears the cover interrupt with `__DIRegs[1] = __DIRegs[1]`
// before each command. This device answers those accesses for a drive that is always ready, cover closed, with no
// interrupt pending. Starting a real transfer (DICR TSTART) bypassed the function-level HLE and is logged.
inline constexpr uint32_t kGcDiRegsBase = 0xCC006000u;
inline constexpr uint32_t kGcDiRegsSize = 0x40u;

bool GcDiRegs_Read32(uint32_t address, uint32_t& value);
bool GcDiRegs_Write32(uint32_t address, uint32_t value);
