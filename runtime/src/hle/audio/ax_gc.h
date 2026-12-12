#pragma once

// GameCube AX DSP microcode HLE (Dolphin's AXUCode): command lists of 5 ms frames at 32 kHz, nine mix buses (main /
// AUX A / AUX B, each L R S), voices read from ARAM. The Wii AX path in ax_mix.cpp hands a command list here when the
// running task's microcode is a GameCube AX one.

#include <cstdint>

namespace AxDspHle {

// True for the GameCube AX microcodes this HLE implements (by the task's IRAM hash, HashEctorGuest).
bool IsGameCubeAxUCode(uint32_t crc);

// Points the accelerator at aurora's ARAM (g_gcAramHost) or, with attach false, back at the Wii aliases.
void GcAxAttachAram(bool attach);

// Forgets the mix state between AX sessions.
void GcAxReset();

// Runs one command list (CMD_MORE continues into the next one). coeffs is the DSP coefficient ROM (dsp_coef.bin,
// 0x800 halfwords) or null for linear resampling.
void GcAxRunCommandList(uint32_t addr, uint16_t sizeWords, uint32_t ucodeCrc, const int16_t* coeffs);

} // namespace AxDspHle
