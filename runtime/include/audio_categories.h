#pragma once

// Per-category volume for the game's sound (the settings overlay's Music / Sound Effects / Voices sliders). The GameCube
// AX mixer (hle/audio/ax_gc.cpp) classifies each voice when it mixes it and scales its samples by the category's gain;
// the game's own volumes, envelopes and Sound (Mono / Stereo) setting stay as they are.

#include <cstdint>

namespace AudioCategories {

enum class Category : uint8_t { Music, Effects, Voices, Count };

const char* Name(Category category) noexcept;
void SetVolume(Category category, float volume) noexcept;  // 0..1, clamped
float Volume(Category category) noexcept;
// The gain in 1.15 fixed point (0x8000 = unity) the mixer applies.
int32_t GainQ15(Category category) noexcept;

} // namespace AudioCategories
