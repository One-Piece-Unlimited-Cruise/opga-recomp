#pragma once
#include <atomic>
#include <cstdint>
// Prints "[opga] milestone <name>" to stderr the first time a name is reached (see milestones.cpp).
extern "C" void OpgaMilestone(const char* name);
// Counted by the GXCopyDisp HLE; reported once per second by the status thread.
extern "C" void OpgaCountCopyDisp();
// Draw statistics for the status line under OPGA_TRACE_NATIVE=1: GXBegin calls / vertices, GXCallDisplayList calls.
extern "C" void OpgaCountDraw(uint32_t primitive, uint32_t vertexFormat, uint32_t vertices);
extern "C" void OpgaCountDisplayList(uint32_t bytes);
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
