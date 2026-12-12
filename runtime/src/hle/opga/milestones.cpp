// OPGA boot milestones and once-per-second status, read by tools/status.mjs.
// "[opga] milestone <name>" lines, one per name per run. Each marker sits in a game-agnostic SDK HLE whose first
// call proves it (the HLE addresses come from the rebind; none is confirmed for GOQEAF yet):
//   main        first GXInit
//   first-draw  first GXBegin
//   frame       first GXCopyDisp
//   disc-read   first DVDReadPrio / DVDReadAsyncPrio served from the disc root
// "[opga] status t=<s> copies=<n> (+<per second>)" every second after "main". The OPUA recomp also printed
// game objects (its Project, the fiber scheduler's task); OPGA's counterparts are not identified yet.
// "[opga] dvd read <path> off=<o> len=<n>" the first time each disc file is read.
// Switch: OPGA_HLE_STATUS=0 stops the status thread; the milestone lines stay (opga_hle_switch.h).
#include "hle/opga/milestones.h"
#include "hle/opga/opga_hle_switch.h"
#include "memory.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <set>
#include <string>
#include <thread>

extern "C" bool g_opgaTraceNative = false;

namespace {
std::atomic<uint64_t> g_copyDisp{0};
std::atomic<bool> g_backchainRequested{false};

// Native-call site histogram (racy by design: diagnostics only).
constexpr uint32_t kSites = 4096;
uint32_t g_siteLr[kSites];
uint32_t g_siteHits[kSites];

void PrintHotSites() {
    uint32_t lr[kSites], hits[kSites];
    for (uint32_t i = 0; i < kSites; ++i) { lr[i] = g_siteLr[i]; hits[i] = g_siteHits[i]; g_siteHits[i] = 0; }
    for (int k = 0; k < 5; ++k) {
        uint32_t best = 0;
        for (uint32_t i = 1; i < kSites; ++i) if (hits[i] > hits[best]) best = i;
        if (hits[best] == 0) break;
        std::fprintf(stderr, "[opga]   native site lr=0x%08X calls=%u\n", lr[best], hits[best]);
        hits[best] = 0;
    }
}

void StatusThread() {
    const auto start = std::chrono::steady_clock::now();
    uint64_t lastCopies = 0;
    for (;;) {
        std::this_thread::sleep_for(std::chrono::seconds(1));
        const auto t = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now() - start);
        const uint64_t copies = g_copyDisp.load(std::memory_order_relaxed);
        std::fprintf(stderr, "[opga] status t=%llds copies=%llu (+%llu)\n",
                     static_cast<long long>(t.count()), static_cast<unsigned long long>(copies),
                     static_cast<unsigned long long>(copies - lastCopies));
        std::fflush(stderr);
        static int stalledSeconds = 0;
        stalledSeconds = copies == lastCopies ? stalledSeconds + 1 : 0;
        lastCopies = copies;
        if (g_opgaTraceNative) {
            PrintHotSites();
            if (stalledSeconds == 3) g_backchainRequested.store(true, std::memory_order_relaxed);
        }
    }
}
} // namespace

static void StartStatusOnce() {
    static std::atomic<bool> started{false};
    if (started.exchange(true)) return;
    const char* trace = std::getenv("OPGA_TRACE_NATIVE");
    g_opgaTraceNative = trace && trace[0] == '1';
    if (OpgaHleEnabled("OPGA_HLE_STATUS")) std::thread(StatusThread).detach();
}

extern "C" void OpgaMilestone(const char* name) {
    static std::mutex mutex;
    static std::set<std::string> seen;
    std::lock_guard<std::mutex> lock(mutex);
    if (!seen.insert(name).second) return;
    std::fprintf(stderr, "[opga] milestone %s\n", name);
    std::fflush(stderr);
    if (std::string(name) == "main") StartStatusOnce();
}

namespace {
// OPGA_TRACE_NATIVE=1 arms the native-hit table and the status line at process start, so a hang before the first
// GXInit (the "main" milestone) still prints the hottest native call sites once a second.
const bool g_traceFromBoot = [] {
    const char* trace = std::getenv("OPGA_TRACE_NATIVE");
    if (trace && trace[0] == '1') StartStatusOnce();
    return true;
}();
} // namespace

extern "C" void OpgaNativeHit(uint32_t lr, uint32_t sp) {
    if (g_backchainRequested.load(std::memory_order_relaxed) && g_backchainRequested.exchange(false)) {
        // Stall diagnostics: the guest stack backchain of whichever thread makes the next native call.
        std::fprintf(stderr, "[opga] stall backchain: lr=0x%08X sp=0x%08X\n", lr, sp);
        uint32_t frame = sp;
        for (int depth = 0; depth < 24; ++depth) {
            uint32_t prev = 0, savedLr = 0;
            if (!Memory::TryRead32(frame, prev) || prev == 0 || prev == 0xFFFFFFFFu ||
                !Memory::TryRead32(prev + 4u, savedLr)) {
                break;
            }
            std::fprintf(stderr, "[opga]   #%d sp=0x%08X lr=0x%08X\n", depth, prev, savedLr);
            frame = prev;
        }
        std::fflush(stderr);
    }
    const uint32_t i = (lr >> 2) & (kSites - 1);
    g_siteLr[i] = lr;
    ++g_siteHits[i];
}

extern "C" void OpgaCountCopyDisp() { g_copyDisp.fetch_add(1, std::memory_order_relaxed); }

extern "C" void OpgaTraceDvdRead(const char* path, uint32_t offset, uint32_t length) {
    static std::mutex mutex;
    static std::set<std::string> seen;
    std::lock_guard<std::mutex> lock(mutex);
    if (!seen.insert(path ? path : "?").second) return;
    std::fprintf(stderr, "[opga] dvd read %s off=0x%X len=0x%X\n", path ? path : "?", offset, length);
    std::fflush(stderr);
}
