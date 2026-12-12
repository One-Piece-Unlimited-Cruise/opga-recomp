// GameCube DVD interface registers (see hle/gc_di_regs.h). Register layout from the GameCube hardware
// documentation (YAGCD 5.7): 0x00 DISR, 0x04 DICVR, 0x08-0x10 DICMDBUF0-2, 0x14 DIMAR, 0x18 DILENGTH, 0x1C DICR,
// 0x20 DIIMMBUF, 0x24 DICFG.
#include "hle/gc_di_regs.h"

#include "runtime_log.h"

#include <array>
#include <atomic>
#include <mutex>

namespace {

constexpr uint32_t kDisr = 0x00;
constexpr uint32_t kDicvr = 0x04;
constexpr uint32_t kDicr = 0x1C;

// DISR: BRKINT 6, BRKINTMASK 5, TCINT 4, TCINTMASK 3, DEINT 2, DEINTMASK 1, BRK 0. Only the mask bits latch; the
// interrupt bits are write-1-to-clear and never set, because no transfer runs through the registers.
constexpr uint32_t kDisrMaskBits = (1u << 5) | (1u << 3) | (1u << 1);
// DICVR: CVRINT 2, CVRINTMASK 1, CVR 0 (1 = lid open). The lid stays closed and no cover interrupt is pending.
constexpr uint32_t kDicvrMaskBits = 1u << 1;
constexpr uint32_t kDicrTstart = 1u << 0;

std::mutex g_mutex;
std::array<uint32_t, 16> g_regs{};

bool InRange(uint32_t address) {
    return address >= kGcDiRegsBase && address < kGcDiRegsBase + kGcDiRegsSize && (address & 3u) == 0;
}

} // namespace

bool GcDiRegs_Read32(uint32_t address, uint32_t& value) {
    if (!InRange(address)) return false;
    const uint32_t offset = address - kGcDiRegsBase;
    std::lock_guard<std::mutex> lock(g_mutex);
    value = g_regs[offset / 4];
    return true;
}

bool GcDiRegs_Write32(uint32_t address, uint32_t value) {
    if (!InRange(address)) return false;
    const uint32_t offset = address - kGcDiRegsBase;
    std::lock_guard<std::mutex> lock(g_mutex);
    switch (offset) {
    case kDisr:
        g_regs[kDisr / 4] = value & kDisrMaskBits;
        break;
    case kDicvr:
        g_regs[kDicvr / 4] = value & kDicvrMaskBits;
        break;
    case kDicr:
        if (value & kDicrTstart) {
            static std::atomic<bool> logged{false};
            if (!logged.exchange(true)) {
                RT_LOG(RT_TAG_DVD) << "DI: the game started a drive transfer through DICR (command 0x" << std::hex
                                   << g_regs[0x08 / 4] << ", length 0x" << g_regs[0x18 / 4] << std::dec
                                   << ") instead of a replaced DVDLow* call; it will not complete" << std::endl;
            }
        }
        g_regs[kDicr / 4] = value & ~kDicrTstart;
        break;
    default:
        g_regs[offset / 4] = value;
        break;
    }
    return true;
}
