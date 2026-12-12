#pragma once
#include <atomic>
#include <cstdint>
// Prints "[opga] milestone <name>" to stderr the first time a name is reached (see milestones.cpp).
extern "C" void OpgaMilestone(const char* name);
// Counted by the GXCopyDisp HLE; reported once per second by the status thread.
extern "C" void OpgaCountCopyDisp();
// First read of each disc file (DVDReadPrio HLE).
extern "C" void OpgaTraceDvdRead(const char* path, uint32_t offset, uint32_t length);
// Per-call-site guard so hot HLEs (GXBegin) pay one relaxed load after the first call.
#define OPGA_MILESTONE(name)                                                       \
    do {                                                                           \
        static std::atomic<bool> opgaMilestoneSeen{false};                          \
        if (!opgaMilestoneSeen.load(std::memory_order_relaxed) &&                   \
            !opgaMilestoneSeen.exchange(true)) {                                    \
            OpgaMilestone(name);                                                   \
        }                                                                          \
    } while (0)
