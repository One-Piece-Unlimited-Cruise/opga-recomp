#include "audio_categories.h"

#include <algorithm>
#include <atomic>
#include <cmath>

namespace AudioCategories {
namespace {
std::atomic<float> g_volume[static_cast<size_t>(Category::Count)] = {1.0f, 1.0f, 1.0f};
} // namespace

const char* Name(Category category) noexcept {
    switch (category) {
    case Category::Music: return "music";
    case Category::Effects: return "effects";
    case Category::Voices: return "voices";
    default: return "?";
    }
}

void SetVolume(Category category, float volume) noexcept {
    if (category >= Category::Count) return;
    g_volume[static_cast<size_t>(category)].store(std::clamp(volume, 0.0f, 1.0f), std::memory_order_relaxed);
}

float Volume(Category category) noexcept {
    return category < Category::Count ? g_volume[static_cast<size_t>(category)].load(std::memory_order_relaxed) : 1.0f;
}

int32_t GainQ15(Category category) noexcept {
    return static_cast<int32_t>(std::lround(Volume(category) * 32768.0f));
}

} // namespace AudioCategories
