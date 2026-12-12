#pragma once

// Initial time delay (ITD) of the GameCube AX microcode, as a pure kernel (ax_gc.cpp runs it; ax_gc_itd_tests.cpp tests
// it). GOQEAF's sound driver turns ITD on per voice (PB +0x36 = 1 at voice start in 80246C70, when a sound-bank macro
// used opcode 0x58) and gives each voice a 32-sample delay buffer (PB +0x38/+0x3A, allocated in 802462C4). The shifts
// come from the voice's pan: left = table[pan], right = 32 - table[pan] (0..32 samples; 16 / 16 centred), and when the
// pan changes the driver writes only the targets (PB +0x40 / +0x42).
//
// The microcode's own ITD code is not documented and Dolphin leaves it as a TODO; this follows the SDK's description
// (delay the left and right copies of the voice by their shifts, move each shift one sample per millisecond towards
// its target) ^[inferred]. The buffer holds the last 32 input samples, so a shift of up to 32 reaches into the previous
// millisecond.

#include <algorithm>
#include <cstddef>
#include <cstdint>

namespace AxGcItd {

constexpr uint32_t kHistory = 32;  // samples kept in the voice's ITD buffer (0x40 bytes)

// One millisecond (count <= 32 samples) of a voice. history holds the previous kHistory input samples (oldest first)
// and is updated; shiftLeft / shiftRight move one step towards their targets after the block.
inline void Process(const int16_t* in, int16_t* left, int16_t* right, uint32_t count, int16_t* history,
                    uint16_t& shiftLeft, uint16_t& shiftRight, uint16_t targetLeft, uint16_t targetRight) {
    const uint32_t sl = std::min<uint32_t>(shiftLeft, kHistory);
    const uint32_t sr = std::min<uint32_t>(shiftRight, kHistory);
    auto delayed = [&](uint32_t i, uint32_t shift) -> int16_t {
        // Sample i of this block delayed by shift: earlier in this block, or from the history.
        return i >= shift ? in[i - shift] : history[kHistory - shift + i];
    };
    for (uint32_t i = 0; i < count; ++i) {
        left[i] = delayed(i, sl);
        right[i] = delayed(i, sr);
    }
    // Keep the last kHistory input samples.
    if (count >= kHistory) {
        std::copy(in + count - kHistory, in + count, history);
    } else {
        std::copy(history + count, history + kHistory, history);
        std::copy(in, in + count, history + kHistory - count);
    }
    auto step = [](uint16_t& shift, uint16_t target) {
        if (shift < target) ++shift;
        else if (shift > target) --shift;
    };
    step(shiftLeft, targetLeft);
    step(shiftRight, targetRight);
}

} // namespace AxGcItd
