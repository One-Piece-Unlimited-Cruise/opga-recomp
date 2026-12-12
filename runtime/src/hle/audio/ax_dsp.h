#pragma once

// DSP HLE: the DSP mailbox and task list of the Dolphin SDK's DSP library, with the GameCube AX microcode (ax_gc.cpp)
// behind it. Every entry point runs on the guest thread; command lists are mixed synchronously at mail time.

#include <cstdint>

struct CpuContext;

namespace AxDspHle {

void Init();
void Stop();

uint32_t AddTask(uint32_t taskPtr);
void SendMailToDSP(uint32_t mail);
uint32_t CheckMailToDSP();
uint32_t CheckMailFromDSP();
uint32_t ReadMailFromDSP();
uint32_t AssertTask(uint32_t taskPtr);
void ServiceDeferredCallbacks();

// No-ops kept for callers outside hle/audio (os_reset.cpp, settings_overlay.cpp): there is no mix worker thread, the
// GameCube AX mix runs on the guest thread inside DSPSendMailToDSP.

}
