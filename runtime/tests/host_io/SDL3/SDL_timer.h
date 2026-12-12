#pragma once
// Test double for SDL_timer.h: audio_backend_ownership_tests.cpp defines SDL_GetTicksNS.
#include <cstdint>

extern "C" {
uint64_t SDL_GetTicksNS();
}
