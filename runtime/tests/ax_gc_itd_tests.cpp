// Tests the GameCube AX initial time delay kernel (src/hle/audio/ax_gc_itd.h).
#include "ax_gc_itd.h"

#include <cstdio>
#include <vector>

namespace {
int g_failures = 0;
void Check(bool ok, const char* what) {
    if (!ok) {
        std::fprintf(stderr, "FAIL: %s\n", what);
        ++g_failures;
    }
}

// Runs a ramp signal (sample n = n + 1) through the kernel in 1 ms blocks and returns left / right.
void Run(uint32_t ms, uint16_t shiftL, uint16_t shiftR, uint16_t targetL, uint16_t targetR, std::vector<int16_t>& left,
         std::vector<int16_t>& right, uint16_t* endL = nullptr, uint16_t* endR = nullptr) {
    int16_t history[AxGcItd::kHistory]{};
    left.assign(ms * 32, 0);
    right.assign(ms * 32, 0);
    for (uint32_t b = 0; b < ms; ++b) {
        int16_t in[32];
        for (uint32_t i = 0; i < 32; ++i) in[i] = static_cast<int16_t>(b * 32 + i + 1);
        AxGcItd::Process(in, left.data() + b * 32, right.data() + b * 32, 32, history, shiftL, shiftR, targetL, targetR);
    }
    if (endL) *endL = shiftL;
    if (endR) *endR = shiftR;
}
} // namespace

int main() {
    std::vector<int16_t> l, r;
    // Centred (16 / 16): both copies are the input delayed by 16 samples; the first 16 come from the empty history.
    Run(3, 16, 16, 16, 16, l, r);
    Check(l[0] == 0 && l[15] == 0 && l[16] == 1 && l[95] == 80, "centred left = input delayed by 16");
    Check(l == r, "centred left == right");

    // Hard left (0 / 32): left undelayed, right a full block late, across block boundaries through the history.
    Run(3, 0, 32, 0, 32, l, r);
    Check(l[0] == 1 && l[40] == 41 && l[95] == 96, "shift 0 = input");
    Check(r[31] == 0 && r[32] == 1 && r[64] == 33 && r[95] == 64, "shift 32 = input delayed by 32, via the history");

    // Shift 5 / 27 in the middle of the run.
    Run(4, 5, 27, 5, 27, l, r);
    Check(l[70] == 66 && r[70] == 44, "shift 5 / 27");

    // Targets: each shift moves one sample per millisecond and stops at the target.
    uint16_t endL = 0, endR = 0;
    Run(3, 16, 16, 18, 10, l, r, &endL, &endR);
    Check(endL == 18 && endR == 13, "shifts step one per ms towards the targets");
    Check(l[32] == 33 - 17 && r[32] == 33 - 15, "second ms uses the stepped shifts (17 / 15)");

    // Shifts above 32 are clamped to the buffer.
    Run(2, 40, 0, 40, 0, l, r);
    Check(l[32] == 1, "shift clamped to 32");

    if (g_failures == 0) std::printf("ax_gc_itd_tests: all passed\n");
    return g_failures == 0 ? 0 : 1;
}
