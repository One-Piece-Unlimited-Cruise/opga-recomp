#pragma once

#include <cstddef>
#include <cstdint>
#include <mutex>
#include <vector>

#include <SDL3/SDL_audio.h>

class AudioBackend {
public:
    static AudioBackend& Instance();

    bool Init(uint32_t sampleRate, uint32_t channels);
    void Shutdown();

    // AI DMA frames (the AX microcode's OUTPUT) are big-endian and ordered right, left.
    // SDL expects native-endian interleaved left, right samples.
    bool PushAiSamplesBE16(const uint8_t* data, size_t bytes);
    bool PushSamplesLE16(const int16_t* samples, size_t sampleCount);

    // Applied to the final host output, covering both AX and direct AI DMA.
    void SetMasterVolume(float volume);
    void SetMuted(bool muted);
    // Mutes output without touching the user's persisted mute setting.
    void SetSilenced(bool silenced);

private:
    AudioBackend() = default;
    ~AudioBackend() = default;
    AudioBackend(const AudioBackend&) = delete;
    AudioBackend& operator=(const AudioBackend&) = delete;

    bool EnsureInitializedLocked(uint32_t sampleRate, uint32_t channels);
    bool QueueHasCapacityLocked(int incomingBytes);
    uint32_t QueueLimitBytesLocked() const;
    float EffectiveGainLocked() const;
    void ApplyGainLocked();

    mutable std::mutex m_mutex;
    SDL_AudioStream* m_stream = nullptr;
    SDL_AudioSpec m_spec{};
    uint32_t m_sampleRate = 0;
    uint32_t m_channels = 0;
    bool m_initialized = false;
    bool m_audioSubsystemReady = false;
    float m_masterVolume = 1.0f;
    bool m_muted = false;
    bool m_silenced = false;
    bool m_reportedDroppedBlock = false;
    // Host queue statistics, logged every 5 s by NoteBlockLocked: frames handed to SDL, blocks dropped because the
    // queue was full, pushes that found the queue empty (the device had run dry: an audible gap), and when.
    uint64_t m_statFrames = 0;
    uint64_t m_statDropped = 0;
    uint64_t m_statStarved = 0;
    uint64_t m_statStartNs = 0;
    uint64_t m_statLastNs = 0;
    void NoteBlockLocked(size_t frames, int queuedBefore, bool dropped);
    std::vector<int16_t> m_convertBuffer;
};
