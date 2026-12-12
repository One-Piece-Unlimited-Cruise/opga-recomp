// GameCube PAD library. OPGA is a GameCube game and reads its controls through PAD (PADRead), unlike the Wii
// recompilations this runtime came from, which read a virtual Wii Remote through KPAD. Routing PADInit / PADRead /
// PADControlMotor to aurora's PAD layer (aurora::pad, already linked) is a port step listed in STATUS.md; until
// then only PADReset / PADRecalibrate are answered here. The addresses below are still the Unlimited Adventure
// (RIPEAF) ones from the code base this runtime was copied from; tools/rebind-runtime.mjs re-points them.
#include "hle_stubs.h"

#include <atomic>
#include <cstdint>

#include <dolphin/pad.h>

namespace {
std::atomic<bool> g_rumbleEnabled{true};
} // namespace

// Vibration switch shared with paired real Wii Remotes (wiimote/wiimote_host.cpp) and the settings overlay.
extern "C" bool PAD_HLE_RumbleEnabled()
{
    return g_rumbleEnabled.load(std::memory_order_relaxed);
}

extern "C" void PAD_HLE_SetRumbleEnabled(bool enabled)
{
    g_rumbleEnabled.store(enabled, std::memory_order_relaxed);
}

extern "C" uint32_t PAD__Reset_HLE(uint32_t mask)
{
    return PADReset(mask) ? 1u : 0u;
}
PPC_NATIVE_OVERRIDE(80309768 /*mkw:801AF0DC*/, PAD__Reset_HLE, uint32_t, (uint32_t mask), (mask));

extern "C" uint32_t PAD__Recalibrate_HLE(uint32_t mask)
{
    return PADRecalibrate(mask) ? 1u : 0u;
}
PPC_NATIVE_OVERRIDE(80309870 /*mkw:801AF1E4*/, PAD__Recalibrate_HLE, uint32_t, (uint32_t mask), (mask));
