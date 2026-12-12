// GameCube AX DSP microcode HLE, after Dolphin's AXUCode (Source/Core/Core/HW/DSPHLE/UCodes/AX.cpp, AXStructs.h,
// AXVoice.h; GPL-2.0-or-later). See ax_gc.h.
//
// Frame: 5 ms of 32 kHz, 160 samples per bus. Buses: main L/R/S, AUX A L/R/S, AUX B L/R/S. A voice is one parameter
// block (AXPBGC) in main memory, chained through next_pb; its samples come from ARAM through the DSP accelerator.
// Microcode 0x4e8a8b21 (One Piece Grand Adventure, GOQEAF) has no low-pass filter in its parameter block and uses
// the old mixer-control bits.
#include "ax_gc.h"

#include "ax_internal.h"
#include "runtime_log.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <string>

extern "C" uint8_t* OPGA_AramHost(uint32_t* size);

namespace AxDspHle {
namespace {

constexpr uint32_t kSamplesPerMs = 32;
constexpr uint32_t kMsPerFrame = 5;
constexpr uint32_t kSamplesPerFrame = kSamplesPerMs * kMsPerFrame;  // 160
constexpr uint32_t kCmdListWords = 512;
constexpr uint32_t kOldUCode = 0x4e8a8b21u;

struct PBMixerGC {
    VolumeData main_left, main_right;
    VolumeData auxA_left, auxA_right;
    VolumeData auxB_left, auxB_right;
    // This order lets the microcode mix (auxB_s, main_s) and (main_s, auxA_s) as pairs.
    VolumeData auxB_surround;
    VolumeData main_surround;
    VolumeData auxA_surround;
};

struct PBUpdatesGC {
    uint16_t num_updates[5];
    uint16_t data_hi;
    uint16_t data_lo;
};

struct PBDpopGC {
    int16_t main_left;
    int16_t auxA_left;
    int16_t auxB_left;
    int16_t main_right;
    int16_t auxA_right;
    int16_t auxB_right;
    int16_t main_surround;
    int16_t auxA_surround;
    int16_t auxB_surround;
};

struct AXPBGC {
    uint16_t next_pb_hi;
    uint16_t next_pb_lo;
    uint16_t this_pb_hi;
    uint16_t this_pb_lo;
    uint16_t src_type;
    uint16_t coef_select;
    uint16_t mixer_control;
    uint16_t running;
    uint16_t is_stream;
    PBMixerGC mixer;
    PBInitialTimeDelay itd;
    PBUpdatesGC updates;
    PBDpopGC dpop;
    PBVolumeEnvelope vol_env;
    uint16_t unknown3[3];
    PBAudioAddr audio_addr;
    PBADPCMInfo adpcm;
    PBSampleRateConverter src;
    PBADPCMLoopInfo adpcm_loop_info;
    PBLowPassFilter lpf;  // not in microcode 0x4e8a8b21's parameter block
    uint16_t loop_counter;
};
static_assert(sizeof(AXPBGC) == 196, "GameCube AX parameter block through loop_counter");
static_assert(offsetof(AXPBGC, audio_addr) == 110, "AXPBGC.audio_addr");
static_assert(offsetof(AXPBGC, lpf) == 186, "AXPBGC.lpf");
static_assert(offsetof(AXPBGC, loop_counter) == 194, "AXPBGC.loop_counter");

using GcAccelerator = AcceleratorT<AXPBGC>;

bool HasLpf(uint32_t crc) {
    return crc != kOldUCode;
}

enum Cmd : uint16_t {
    CMD_SETUP = 0x00,
    CMD_DL_AND_VOL_MIX = 0x01,
    CMD_PB_ADDR = 0x02,
    CMD_PROCESS = 0x03,
    CMD_MIX_AUXA = 0x04,
    CMD_MIX_AUXB = 0x05,
    CMD_UPLOAD_LRS = 0x06,
    CMD_SET_LR = 0x07,
    CMD_UNK_08 = 0x08,
    CMD_MIX_AUXB_NOWRITE = 0x09,
    CMD_UNK_0A = 0x0A,
    CMD_UNK_0B = 0x0B,
    CMD_UNK_0C = 0x0C,
    CMD_MORE = 0x0D,
    CMD_OUTPUT = 0x0E,
    CMD_END = 0x0F,
    CMD_MIX_AUXB_LR = 0x10,
    CMD_SET_OPPOSITE_LR = 0x11,
    CMD_COMPRESSOR = 0x12,
    CMD_SEND_AUX_AND_MIX = 0x13,
};

enum Bus : size_t {
    kMainL, kMainR, kMainS, kAuxAL, kAuxAR, kAuxAS, kAuxBL, kAuxBR, kAuxBS, kBusCount
};

struct State {
    std::array<std::array<int, kSamplesPerFrame>, kBusCount> bus{};
    std::array<uint16_t, kCmdListWords> cmdList{};
    uint32_t cmdListSize = 0;
    uint16_t compressorPos = 0;
    uint32_t crc = 0;
    const int16_t* coeffs = nullptr;
    // Diagnostics.
    uint64_t frames = 0;
    bool loggedUnknown = false;
    bool loggedFirstVoice = false;
    bool loggedTooLarge = false;
    uint32_t traceListsLeft = 0;
    bool traceInit = false;
    std::array<uint64_t, 24> shapes{};
    uint32_t shapeCount = 0;
    uint64_t voiceMs = 0;     // voice-milliseconds processed with running == 1
    uint64_t pbVisits = 0;    // parameter blocks walked
    uint64_t peak = 0;        // largest |main L/R| output sample since the last report
};

State& S() {
    static State state;
    return state;
}

bool TraceEnabled() {
    static const bool trace = std::getenv("OPGA_TRACE_AX") != nullptr;
    return trace;
}

int* BusPtr(Bus bus) {
    return S().bus[bus].data();
}

bool CopyCmdList(uint32_t addr, uint32_t size) {
    State& s = S();
    if (size >= kCmdListWords) {
        if (!s.loggedTooLarge) {
            s.loggedTooLarge = true;
            RT_LOGF(RT_TAG_AUDIO, "AX(GC): command list at 0x%08X is too large (%u words)\n", addr, size);
        }
        return false;
    }
    for (uint32_t i = 0; i < size; ++i) {
        s.cmdList[i] = MixRead16(addr + i * 2u);
    }
    s.cmdListSize = size;
    // Trace: each new shape of list (its command sequence), up to 24 of them.
    uint64_t shape = 1469598103934665603ull;
    for (uint32_t i = 0; i < size && i < 8; ++i) shape = (shape ^ s.cmdList[i]) * 1099511628211ull;
    bool newShape = false;
    if (TraceEnabled() && s.traceListsLeft > 0) {
        newShape = std::find(s.shapes.begin(), s.shapes.begin() + s.shapeCount, shape) == s.shapes.begin() + s.shapeCount;
        if (newShape && s.shapeCount < s.shapes.size()) s.shapes[s.shapeCount++] = shape;
    }
    if (newShape) {
        --s.traceListsLeft;
        std::string words;
        char buf[8];
        for (uint32_t i = 0; i < size && i < 96; ++i) {
            std::snprintf(buf, sizeof(buf), "%04X ", s.cmdList[i]);
            words += buf;
        }
        RT_LOGF(RT_TAG_AUDIO, "AX(GC): command list 0x%08X (%u words): %s\n", addr, size, words.c_str());
    }
    return true;
}

// The parameter block as the microcode stores it: without lpf for the old microcode.
void ReadPB(uint32_t addr, AXPBGC& pb) {
    std::memset(&pb, 0, sizeof(pb));
    auto* words = reinterpret_cast<uint16_t*>(&pb);
    const uint32_t lpfWord = offsetof(AXPBGC, lpf) / 2;
    const uint32_t loopWord = offsetof(AXPBGC, loop_counter) / 2;
    const uint32_t totalWords = sizeof(AXPBGC) / 2;
    if (HasLpf(S().crc)) {
        for (uint32_t i = 0; i < totalWords; ++i) words[i] = MixRead16(addr + i * 2u);
        return;
    }
    for (uint32_t i = 0; i < lpfWord; ++i) words[i] = MixRead16(addr + i * 2u);
    for (uint32_t i = loopWord; i < totalWords; ++i) words[i] = MixRead16(addr + (i - (loopWord - lpfWord)) * 2u);
}

void WritePB(uint32_t addr, const AXPBGC& pb) {
    const auto* words = reinterpret_cast<const uint16_t*>(&pb);
    const uint32_t lpfWord = offsetof(AXPBGC, lpf) / 2;
    const uint32_t loopWord = offsetof(AXPBGC, loop_counter) / 2;
    const uint32_t totalWords = sizeof(AXPBGC) / 2;
    if (HasLpf(S().crc)) {
        for (uint32_t i = 0; i < totalWords; ++i) MixWrite16(addr + i * 2u, words[i]);
        return;
    }
    for (uint32_t i = 0; i < lpfWord; ++i) MixWrite16(addr + i * 2u, words[i]);
    for (uint32_t i = loopWord; i < totalWords; ++i) MixWrite16(addr + (i - (loopWord - lpfWord)) * 2u, words[i]);
}

AXMixControl ConvertMixerControl(uint32_t mixerControl) {
    uint32_t ret = 0;
    if (S().crc == kOldUCode) {
        if (mixerControl & 0x0010) {
            // DPL2 mixing
            ret |= MIX_MAIN_L | MIX_MAIN_R;
            if ((mixerControl & 0x0006) == 0) ret |= MIX_AUXB_L | MIX_AUXB_R;
            if ((mixerControl & 0x0007) == 1) ret |= MIX_AUXA_L | MIX_AUXA_R | MIX_AUXA_S;
        } else {
            ret |= MIX_MAIN_L | MIX_MAIN_R;
            if (mixerControl & 0x0001) ret |= MIX_AUXA_L | MIX_AUXA_R;
            if (mixerControl & 0x0002) ret |= MIX_AUXB_L | MIX_AUXB_R;
            if (mixerControl & 0x0004) {
                ret |= MIX_MAIN_S;
                if (ret & MIX_AUXA_L) ret |= MIX_AUXA_S;
                if (ret & MIX_AUXB_L) ret |= MIX_AUXB_S;
            }
        }
        if (mixerControl & 0x0008) {
            ret |= MIX_MAIN_L_RAMP | MIX_MAIN_R_RAMP | MIX_MAIN_S_RAMP | MIX_AUXA_L_RAMP | MIX_AUXA_R_RAMP |
                   MIX_AUXA_S_RAMP | MIX_AUXB_L_RAMP | MIX_AUXB_R_RAMP | MIX_AUXB_S_RAMP;  // MIX_ALL_RAMPS (no AUX C here)
        }
    } else {
        if (mixerControl & 0x0001) ret |= MIX_MAIN_L;
        if (mixerControl & 0x0002) ret |= MIX_MAIN_R;
        if (mixerControl & 0x0004) ret |= MIX_MAIN_S;
        if (mixerControl & 0x0008) ret |= MIX_MAIN_L_RAMP | MIX_MAIN_R_RAMP | MIX_MAIN_S_RAMP;
        if (mixerControl & 0x0010) ret |= MIX_AUXA_L;
        if (mixerControl & 0x0020) ret |= MIX_AUXA_R;
        if (mixerControl & 0x0040) ret |= MIX_AUXA_L_RAMP | MIX_AUXA_R_RAMP;
        if (mixerControl & 0x0080) ret |= MIX_AUXA_S;
        if (mixerControl & 0x0100) ret |= MIX_AUXA_S_RAMP;
        if (mixerControl & 0x0200) ret |= MIX_AUXB_L;
        if (mixerControl & 0x0400) ret |= MIX_AUXB_R;
        if (mixerControl & 0x0800) ret |= MIX_AUXB_L_RAMP | MIX_AUXB_R_RAMP;
        if (mixerControl & 0x1000) ret |= MIX_AUXB_S;
        if (mixerControl & 0x2000) ret |= MIX_AUXB_S_RAMP;
    }
    return static_cast<AXMixControl>(ret);
}

void MixAdd(int* out, const int16_t* input, uint32_t count, VolumeData& vd, int16_t& dpop, bool ramp) {
    const uint16_t delta = ramp ? vd.volume_delta : 0;
    for (uint32_t i = 0; i < count; ++i) {
        const int16_t sample = ClampS16((static_cast<int64_t>(input[i]) * vd.volume) >> 15);
        out[i] += sample;
        vd.volume = static_cast<uint16_t>(vd.volume + delta);
        dpop = sample;
    }
}

void LowPassFilter(int16_t* samples, uint32_t count, PBLowPassFilter& f) {
    for (uint32_t i = 0; i < count; ++i) {
        f.yn1 = samples[i] = ClampS16((f.a0 * static_cast<int32_t>(samples[i]) + f.b0 * static_cast<int32_t>(f.yn1)) >> 15);
    }
}

const int16_t* VoiceCoefficients(uint16_t coefSelect) {
    const int16_t* base = S().coeffs;
    if (base == nullptr) return nullptr;
    const uint32_t offset = static_cast<uint32_t>(coefSelect) * 0x200u;
    if (offset + 0x200u > kResamplingCoefficientCount) return nullptr;
    return base + offset;
}

void ProcessVoice(AXPBGC& pb, std::array<int*, kBusCount>& buffers, uint32_t count, AXMixControl control) {
    if (pb.running != 1) return;
    ++S().voiceMs;

    GcAccelerator accel;
    accel.Setup(&pb);
    std::array<int16_t, kSamplesPerMs> samples{};
    pb.src.cur_addr_frac = static_cast<uint16_t>(AxResampleAudio(
        [&accel](uint32_t) { return accel.ReadSample(); }, samples.data(), count, pb.src.last_samples,
        pb.src.cur_addr_frac, Hilo(pb.src.ratio_hi, pb.src.ratio_lo), pb.src_type, VoiceCoefficients(pb.coef_select)));

    // The volume envelope is signed on the GameCube.
    for (uint32_t i = 0; i < count; ++i) {
        const int32_t volume = pb.vol_env.cur_volume;
        samples[i] = ClampS16((static_cast<int32_t>(samples[i]) * volume) >> 15);
        pb.vol_env.cur_volume = static_cast<int16_t>(static_cast<uint16_t>(pb.vol_env.cur_volume) +
                                                     static_cast<uint16_t>(pb.vol_env.cur_volume_delta));
    }
    if (pb.lpf.on != 0) LowPassFilter(samples.data(), count, pb.lpf);

    auto mix = [&](uint32_t bit, uint32_t rampBit, Bus bus, VolumeData& vd, int16_t& dpop) {
        if ((control & bit) != 0) MixAdd(buffers[bus], samples.data(), count, vd, dpop, (control & rampBit) != 0);
    };
    mix(MIX_MAIN_L, MIX_MAIN_L_RAMP, kMainL, pb.mixer.main_left, pb.dpop.main_left);
    mix(MIX_MAIN_R, MIX_MAIN_R_RAMP, kMainR, pb.mixer.main_right, pb.dpop.main_right);
    mix(MIX_MAIN_S, MIX_MAIN_S_RAMP, kMainS, pb.mixer.main_surround, pb.dpop.main_surround);
    mix(MIX_AUXA_L, MIX_AUXA_L_RAMP, kAuxAL, pb.mixer.auxA_left, pb.dpop.auxA_left);
    mix(MIX_AUXA_R, MIX_AUXA_R_RAMP, kAuxAR, pb.mixer.auxA_right, pb.dpop.auxA_right);
    mix(MIX_AUXA_S, MIX_AUXA_S_RAMP, kAuxAS, pb.mixer.auxA_surround, pb.dpop.auxA_surround);
    mix(MIX_AUXB_L, MIX_AUXB_L_RAMP, kAuxBL, pb.mixer.auxB_left, pb.dpop.auxB_left);
    mix(MIX_AUXB_R, MIX_AUXB_R_RAMP, kAuxBR, pb.mixer.auxB_right, pb.dpop.auxB_right);
    mix(MIX_AUXB_S, MIX_AUXB_S_RAMP, kAuxBS, pb.mixer.auxB_surround, pb.dpop.auxB_surround);
}

// Updates are (word offset, value) pairs in main memory, num_updates[ms] of them per millisecond. The offset counts
// words of the stored parameter block, so for the old microcode an offset past lpf's slot lands four words later in
// AXPBGC.
std::array<PBUpdate, 32> LoadPBUpdates(const AXPBGC& pb) {
    std::array<PBUpdate, 32> updates{};
    const uint32_t addr = Hilo(pb.updates.data_hi, pb.updates.data_lo);
    if (addr == 0) return updates;
    for (size_t i = 0; i < updates.size(); ++i) {
        updates[i].pb_offset = MixRead16(addr + static_cast<uint32_t>(i * 4));
        updates[i].new_value = MixRead16(addr + static_cast<uint32_t>(i * 4 + 2));
    }
    return updates;
}

void ApplyUpdatesForMs(AXPBGC& pb, const std::array<PBUpdate, 32>& updates, uint32_t ms) {
    uint32_t start = 0;
    for (uint32_t i = 0; i < ms; ++i) start += pb.updates.num_updates[i];
    const uint32_t count = pb.updates.num_updates[ms];
    auto* words = reinterpret_cast<uint16_t*>(&pb);
    constexpr uint32_t lpfWord = offsetof(AXPBGC, lpf) / 2;
    constexpr uint32_t lpfWords = sizeof(PBLowPassFilter) / 2;
    for (uint32_t i = start; i < start + count && i < updates.size(); ++i) {
        uint32_t offset = updates[i].pb_offset;
        if (!HasLpf(S().crc) && offset >= lpfWord) offset += lpfWords;
        if (offset < sizeof(AXPBGC) / 2) words[offset] = updates[i].new_value;
    }
}

void TraceVoice(uint32_t addr, const AXPBGC& pb) {
    State& s = S();
    if (pb.running != 1) return;
    const bool trace = TraceEnabled();
    if (s.loggedFirstVoice && !trace) return;
    s.loggedFirstVoice = true;
    RT_LOGF(RT_TAG_AUDIO,
            "AX(GC): voice pb 0x%08X fmt 0x%X loop %u stream %u cur 0x%08X end 0x%08X ratio 0x%08X src %u ctl 0x%04X "
            "vol %04X/%04X env %04X\n",
            addr, pb.audio_addr.sample_format, pb.audio_addr.looping, pb.is_stream,
            Hilo(pb.audio_addr.cur_addr_hi, pb.audio_addr.cur_addr_lo),
            Hilo(pb.audio_addr.end_addr_hi, pb.audio_addr.end_addr_lo), Hilo(pb.src.ratio_hi, pb.src.ratio_lo),
            pb.src_type, pb.mixer_control, pb.mixer.main_left.volume, pb.mixer.main_right.volume,
            static_cast<uint16_t>(pb.vol_env.cur_volume));
}

void ProcessPBList(uint32_t pbAddr) {
    uint32_t guard = 0;
    while (pbAddr != 0 && guard++ < 256) {
        AXPBGC pb{};
        ReadPB(pbAddr, pb);
        ++S().pbVisits;
        if (TraceEnabled() || !S().loggedFirstVoice) TraceVoice(pbAddr, pb);
        std::array<int*, kBusCount> buffers{};
        for (size_t b = 0; b < kBusCount; ++b) buffers[b] = S().bus[b].data();
        const AXMixControl control = ConvertMixerControl(pb.mixer_control);
        const uint32_t totalUpdates = pb.updates.num_updates[0] + pb.updates.num_updates[1] +
                                      pb.updates.num_updates[2] + pb.updates.num_updates[3] +
                                      pb.updates.num_updates[4];
        const auto updates = totalUpdates != 0 ? LoadPBUpdates(pb) : std::array<PBUpdate, 32>{};
        for (uint32_t ms = 0; ms < kMsPerFrame; ++ms) {
            if (totalUpdates != 0) ApplyUpdatesForMs(pb, updates, ms);
            ProcessVoice(pb, buffers, kSamplesPerMs, control);
            for (int*& p : buffers) p += kSamplesPerMs;
        }
        WritePB(pbAddr, pb);
        pbAddr = Hilo(pb.next_pb_hi, pb.next_pb_lo);
    }
}

void SetupProcessing(uint32_t initAddr) {
    for (size_t i = 0; i < kBusCount; ++i) {
        const uint32_t base = initAddr + static_cast<uint32_t>(i * 6);
        const int32_t value = static_cast<int32_t>((static_cast<uint32_t>(MixRead16(base)) << 16) | MixRead16(base + 2));
        const int16_t delta = static_cast<int16_t>(MixRead16(base + 4));
        int* buffer = S().bus[i].data();
        for (uint32_t j = 0; j < kSamplesPerFrame; ++j) buffer[j] = value == 0 ? 0 : value + static_cast<int32_t>(j) * delta;
    }
}

void ReadS32(uint32_t addr, int* dst) {
    ReadGuestS32Buffer(addr, dst, kSamplesPerFrame);
}

void WriteS32(uint32_t addr, const int* src) {
    WriteGuestS32Buffer(addr, src, kSamplesPerFrame);
}

void DownloadAndMixWithVolume(uint32_t addr, uint16_t volMain, uint16_t volAuxA, uint16_t volAuxB) {
    // As DSPHLE does it: each of the three groups reads the same three 160-sample blocks at addr.
    const Bus groups[3][3] = {{kMainL, kMainR, kMainS}, {kAuxAL, kAuxAR, kAuxAS}, {kAuxBL, kAuxBR, kAuxBS}};
    const uint16_t volumes[3] = {volMain, volAuxA, volAuxB};
    std::array<int, kSamplesPerFrame> in{};
    for (uint32_t g = 0; g < 3; ++g) {
        for (uint32_t j = 0; j < 3; ++j) {
            ReadS32(addr + j * kSamplesPerFrame * 4u, in.data());
            int* out = BusPtr(groups[g][j]);
            for (uint32_t k = 0; k < kSamplesPerFrame; ++k) {
                out[k] += static_cast<int32_t>((static_cast<int64_t>(in[k]) * volumes[g]) >> 15);
            }
        }
    }
}

void MixAUXSamples(int auxId, uint32_t writeAddr, uint32_t readAddr) {
    const Bus aux[2][3] = {{kAuxAL, kAuxAR, kAuxAS}, {kAuxBL, kAuxBR, kAuxBS}};
    if (writeAddr != 0) {
        for (uint32_t j = 0; j < 3; ++j) WriteS32(writeAddr + j * kSamplesPerFrame * 4u, BusPtr(aux[auxId][j]));
    }
    const Bus main[3] = {kMainL, kMainR, kMainS};
    std::array<int, kSamplesPerFrame> in{};
    for (uint32_t j = 0; j < 3; ++j) {
        ReadS32(readAddr + j * kSamplesPerFrame * 4u, in.data());
        int* out = BusPtr(main[j]);
        for (uint32_t k = 0; k < kSamplesPerFrame; ++k) out[k] += in[k];
    }
}

void UploadLRS(uint32_t dst) {
    WriteS32(dst, BusPtr(kMainL));
    WriteS32(dst + kSamplesPerFrame * 4u, BusPtr(kMainR));
    WriteS32(dst + 2 * kSamplesPerFrame * 4u, BusPtr(kMainS));
}

void SetMainLR(uint32_t src) {
    std::array<int, kSamplesPerFrame> in{};
    ReadS32(src, in.data());
    for (uint32_t i = 0; i < kSamplesPerFrame; ++i) {
        BusPtr(kMainL)[i] = in[i];
        BusPtr(kMainR)[i] = in[i];
        BusPtr(kMainS)[i] = 0;
    }
}

void SetOppositeLR(uint32_t src) {
    std::array<int, kSamplesPerFrame> in{};
    ReadS32(src, in.data());
    for (uint32_t i = 0; i < kSamplesPerFrame; ++i) {
        BusPtr(kMainL)[i] = -in[i];
        BusPtr(kMainR)[i] = in[i];
        BusPtr(kMainS)[i] = 0;
    }
}

void MixAUXBLR(uint32_t upload, uint32_t download) {
    WriteS32(upload, BusPtr(kAuxBL));
    WriteS32(upload + kSamplesPerFrame * 4u, BusPtr(kAuxBR));
    std::array<int, kSamplesPerFrame> in{};
    ReadS32(download, in.data());
    for (uint32_t i = 0; i < kSamplesPerFrame; ++i) {
        BusPtr(kAuxBL)[i] = in[i];
        BusPtr(kMainL)[i] += in[i];
    }
    ReadS32(download + kSamplesPerFrame * 4u, in.data());
    for (uint32_t i = 0; i < kSamplesPerFrame; ++i) {
        BusPtr(kAuxBR)[i] = in[i];
        BusPtr(kMainR)[i] -= in[i];
    }
}

void SendAUXAndMix(uint32_t auxaLrsUp, uint32_t auxbSUp, uint32_t mainLDl, uint32_t mainRDl, uint32_t auxbLDl,
                   uint32_t auxbRDl) {
    WriteS32(auxaLrsUp, BusPtr(kAuxAL));
    WriteS32(auxaLrsUp + kSamplesPerFrame * 4u, BusPtr(kAuxAR));
    WriteS32(auxaLrsUp + 2 * kSamplesPerFrame * 4u, BusPtr(kAuxAS));
    WriteS32(auxbSUp, BusPtr(kAuxBS));
    const Bus dst[4] = {kMainL, kMainR, kAuxBL, kAuxBR};
    const uint32_t src[4] = {mainLDl, mainRDl, auxbLDl, auxbRDl};
    std::array<int, kSamplesPerFrame> in{};
    for (uint32_t i = 0; i < 4; ++i) {
        ReadS32(src[i], in.data());
        int* out = BusPtr(dst[i]);
        for (uint32_t k = 0; k < kSamplesPerFrame; ++k) out[k] += in[k];
    }
}

void RunCompressor(uint16_t threshold, uint16_t releaseFrames, uint32_t tableAddr) {
    State& s = S();
    bool triggered = false;
    for (uint32_t i = 0; i < kSamplesPerFrame; ++i) {
        if (std::abs(BusPtr(kMainL)[i]) > threshold || std::abs(BusPtr(kMainR)[i]) > threshold) {
            triggered = true;
            break;
        }
    }
    constexpr uint32_t kFrameBytes = kSamplesPerFrame * 2;
    constexpr uint32_t kAttackEntries = 11;
    uint32_t tableOffset = 0;
    if (triggered) {
        tableOffset = s.compressorPos * kFrameBytes;
        s.compressorPos = releaseFrames;
    } else if (s.compressorPos != 0) {
        --s.compressorPos;
        tableOffset = (kAttackEntries + s.compressorPos) * kFrameBytes;
    } else {
        return;
    }
    for (uint32_t i = 0; i < kSamplesPerFrame; ++i) {
        const uint16_t coef = MixRead16(tableAddr + tableOffset + i * 2u);
        BusPtr(kMainL)[i] = static_cast<int>((static_cast<int64_t>(BusPtr(kMainL)[i]) * coef) >> 15);
        BusPtr(kMainR)[i] = static_cast<int>((static_cast<int64_t>(BusPtr(kMainR)[i]) * coef) >> 15);
    }
}

// lr: 160 big-endian stereo frames, right then left. surround: 160 big-endian s32.
void OutputSamples(uint32_t lrAddr, uint32_t surroundAddr) {
    WriteS32(surroundAddr, BusPtr(kMainS));
    for (uint32_t i = 0; i < kSamplesPerFrame; ++i) {
        MixWrite16(lrAddr + i * 4u, static_cast<uint16_t>(ClampS16(BusPtr(kMainR)[i])));
        MixWrite16(lrAddr + i * 4u + 2u, static_cast<uint16_t>(ClampS16(BusPtr(kMainL)[i])));
    }
    State& s = S();
    for (uint32_t i = 0; i < kSamplesPerFrame; ++i) {
        s.peak = std::max<uint64_t>(s.peak, static_cast<uint64_t>(std::abs(ClampS16(BusPtr(kMainL)[i]))));
        s.peak = std::max<uint64_t>(s.peak, static_cast<uint64_t>(std::abs(ClampS16(BusPtr(kMainR)[i]))));
    }
    // Every 200 frames (1 s): output frames, parameter blocks walked, voice-milliseconds mixed, output peak.
    if (++s.frames % 200 == 0) {
        RT_LOGF(RT_TAG_AUDIO, "AX(GC): %llu frames, %llu PBs, %llu voice-ms, peak %llu\n",
                static_cast<unsigned long long>(s.frames), static_cast<unsigned long long>(s.pbVisits),
                static_cast<unsigned long long>(s.voiceMs), static_cast<unsigned long long>(s.peak));
        s.peak = 0;
    }
}

void ReportUnknown(uint16_t cmd, uint32_t word) {
    State& s = S();
    if (s.loggedUnknown) return;
    s.loggedUnknown = true;
    RT_LOGF(RT_TAG_AUDIO, "AX(GC): unknown command 0x%04X at word %u; ending the command list\n", cmd, word);
}

} // namespace

bool IsGameCubeAxUCode(uint32_t crc) {
    // GOQEAF's AX microcode (0x19E0 bytes at 0x80354840). Other GameCube AX hashes would go here once a game needs them.
    return crc == kOldUCode;
}

void GcAxAttachAram(bool attach) {
    if (!attach) {
        g_gcAramHost.store(nullptr, std::memory_order_relaxed);
        g_gcAramSize.store(0, std::memory_order_relaxed);
        return;
    }
    uint32_t size = 0;
    uint8_t* host = OPGA_AramHost(&size);
    g_gcAramSize.store(host ? size : 0, std::memory_order_relaxed);
    g_gcAramHost.store(host, std::memory_order_relaxed);
    RT_LOGF(RT_TAG_AUDIO, "AX(GC): accelerator reads ARAM (%u MiB)\n", size >> 20);
}

void GcAxReset() {
    State& s = S();
    for (auto& bus : s.bus) bus.fill(0);
    s.cmdListSize = 0;
    s.compressorPos = 0;
    if (!s.traceInit) {
        s.traceInit = true;
        s.traceListsLeft = TraceEnabled() ? 24 : 0;
    }
}

void GcAxRunCommandList(uint32_t addr, uint16_t sizeWords, uint32_t ucodeCrc, const int16_t* coeffs) {
    State& s = S();
    if (!s.traceInit) GcAxReset();
    s.crc = ucodeCrc;
    s.coeffs = coeffs;
    if (!CopyCmdList(addr, sizeWords)) return;

    uint32_t pbAddr = 0;
    uint32_t idx = 0;
    uint32_t moreHops = 0;
    auto word = [&]() -> uint16_t { return idx < s.cmdListSize ? s.cmdList[idx++] : (idx++, uint16_t{0}); };
    auto address = [&]() -> uint32_t {
        const uint16_t hi = word();
        const uint16_t lo = word();
        return Hilo(hi, lo);
    };
    bool end = false;
    while (!end) {
        if (idx >= s.cmdListSize) break;  // ran off the end without CMD_END
        const uint32_t at = idx;
        const uint16_t cmd = word();
        switch (cmd) {
        case CMD_SETUP: SetupProcessing(address()); break;
        case CMD_DL_AND_VOL_MIX: {
            const uint32_t a = address();
            const uint16_t vMain = word();
            const uint16_t vAuxA = word();
            const uint16_t vAuxB = word();
            DownloadAndMixWithVolume(a, vMain, vAuxA, vAuxB);
            break;
        }
        case CMD_PB_ADDR: pbAddr = address(); break;
        case CMD_PROCESS: ProcessPBList(pbAddr); break;
        case CMD_MIX_AUXA:
        case CMD_MIX_AUXB: {
            const uint32_t write = address();
            const uint32_t read = address();
            MixAUXSamples(cmd - CMD_MIX_AUXA, write, read);
            break;
        }
        case CMD_UPLOAD_LRS: UploadLRS(address()); break;
        case CMD_SET_LR: SetMainLR(address()); break;
        case CMD_UNK_08: idx += 10; break;
        case CMD_MIX_AUXB_NOWRITE: MixAUXSamples(1, 0, address()); break;
        case CMD_UNK_0A:
        case CMD_UNK_0B:
        case CMD_UNK_0C: break;
        case CMD_MORE: {
            const uint32_t a = address();
            const uint16_t size = word();
            if (++moreHops > 64 || !CopyCmdList(a, size)) {
                end = true;
                break;
            }
            idx = 0;
            break;
        }
        case CMD_OUTPUT: {
            const uint32_t surround = address();
            const uint32_t lr = address();
            OutputSamples(lr, surround);
            break;
        }
        case CMD_END: end = true; break;
        case CMD_MIX_AUXB_LR: {
            const uint32_t up = address();
            const uint32_t down = address();
            MixAUXBLR(up, down);
            break;
        }
        case CMD_SET_OPPOSITE_LR: SetOppositeLR(address()); break;
        case CMD_COMPRESSOR: {
            const uint16_t threshold = word();
            const uint16_t frames = word();
            RunCompressor(threshold, frames, address());
            break;
        }
        case CMD_SEND_AUX_AND_MIX: {
            uint32_t a[6];
            for (uint32_t& v : a) v = address();
            SendAUXAndMix(a[0], a[1], a[2], a[3], a[4], a[5]);
            break;
        }
        default:
            ReportUnknown(cmd, at);
            end = true;
            break;
        }
    }
}

} // namespace AxDspHle
