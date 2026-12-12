#include "ax_mix_kernels.h"

#include <algorithm>
#include <charconv>
#include <chrono>
#include <cstdio>
#include <iterator>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

#if defined(MKW_AX_MIX_REQUIRE_NEON) && !MKW_AX_MIX_NEON
#error The ARM kernel fixture must select NEON
#endif

namespace {

struct Backend {
    const char* name;
    decltype(&AxMixKernels::StoreBigEndian32Scalar) store;
    decltype(&AxMixKernels::LoadBigEndian32Scalar) load;
};

constexpr Backend kScalar = {"scalar", AxMixKernels::StoreBigEndian32Scalar, AxMixKernels::LoadBigEndian32Scalar};
#if MKW_AX_MIX_NEON
constexpr const char* kSelectedName = "NEON";
#elif MKW_AX_MIX_AVX2
constexpr const char* kSelectedName = "AVX2";
#else
constexpr const char* kSelectedName = "selected scalar";
#endif
constexpr Backend kSelected = {kSelectedName, AxMixKernels::StoreBigEndian32, AxMixKernels::LoadBigEndian32};

uint32_t g_random = 0x12345678u;

char g_case[192]{};

uint32_t NextRandom() {
    g_random ^= g_random << 13;
    g_random ^= g_random >> 17;
    g_random ^= g_random << 5;
    return g_random;
}

void Require(bool condition, const char* message) {
    if (condition) return;
    if (g_case[0]) std::fprintf(stderr, "%s: ", g_case);
    throw std::runtime_error(message);
}

int32_t Wrap32(int64_t value) {
    const uint32_t bits = static_cast<uint32_t>(value);
    return bits <= 0x7fffffffu ? static_cast<int32_t>(bits)
        : static_cast<int32_t>(static_cast<int64_t>(bits) - 0x100000000ll);
}

constexpr int32_t kWords[] = {std::numeric_limits<int32_t>::min(),
    std::numeric_limits<int32_t>::max(), -2147483647, 2147450880,
    -65537, 65537, -1, 0, 1};

void TestEndian(const Backend& backend, size_t count, size_t offset) {
    std::snprintf(g_case, sizeof(g_case), "%s count=%zu offset=%zu seed=%u",
                  backend.name, count, offset, g_random);
    std::vector<int32_t> source(offset + count, 0x13579bdf);
    for (size_t i = 0; i < count; ++i) {
        source[offset + i] = i % 2 == 0 ? kWords[(i / 2) % std::size(kWords)] : Wrap32(NextRandom());
    }
    const auto original = source;
    std::vector<uint8_t> expected(offset + count * 4 + 1, 0xa5);
    for (size_t i = 0; i < count; ++i) {
        const uint32_t word = static_cast<uint32_t>(source[offset + i]);
        for (unsigned byte = 0; byte < 4; ++byte) {
            expected[offset + i * 4 + byte] = static_cast<uint8_t>(word >> (24 - byte * 8));
        }
    }
    auto bytes = std::vector<uint8_t>(expected.size(), 0xa5);
    backend.store(bytes.data() + offset, source.data() + offset, count);
    Require(bytes == expected, "big-endian store or sentinel");
    Require(source == original, "store modified its source");

    // Drop the trailing sentinel before loading to expose overreads to ASan.
    std::vector<uint8_t> loadBytes(expected.begin(), expected.end() - 1);
    std::vector<int32_t> loaded(offset + count + 1, 0x13579bdf);
    auto expectedWords = loaded;
    std::copy(source.begin() + offset, source.end(), expectedWords.begin() + offset);
    backend.load(loaded.data() + offset, loadBytes.data() + offset, count);
    Require(loaded == expectedWords, "big-endian load or sentinel");
    Require(std::equal(loadBytes.begin(), loadBytes.end(), expected.begin()), "load modified source");
}

void TestBackend(const Backend& backend) {
    // 160 is the GameCube AX frame (5 ms at 32 kHz); the sizes around it cover every SIMD tail.
    for (size_t count = 0; count <= 161; ++count) for (size_t offset = 1; offset <= 15; ++offset) {
        TestEndian(backend, count, offset);
    }
}

uint64_t Checksum(uint64_t hash, uint32_t value) {
    return (hash ^ value) * 1099511628211ull;
}

#if defined(_MSC_VER)
#define AX_TEST_NOINLINE __declspec(noinline)
#else
#define AX_TEST_NOINLINE __attribute__((noinline))
#endif

AX_TEST_NOINLINE uint64_t Benchmark(const Backend& backend, const std::string& kernel,
                                   uint32_t count, uint32_t iterations) {
    std::vector<int32_t> source(count), bus(count);
    std::vector<uint8_t> bytes(count * 4 + 1);
    for (uint32_t i = 0; i < count; ++i) {
        source[i] = kWords[i % std::size(kWords)];
        bus[i] = source[i];
    }
    AxMixKernels::StoreBigEndian32Scalar(bytes.data() + 1, source.data(), count);
    const auto start = std::chrono::steady_clock::now();
    if (kernel == "store") {
        for (uint32_t i = 0; i < iterations; ++i) {
            source[i % count] = Wrap32(i);
            backend.store(bytes.data() + 1, source.data(), count);
        }
    } else if (kernel == "load") {
        for (uint32_t i = 0; i < iterations; ++i) {
            bytes[1 + i % (count * 4)] = static_cast<uint8_t>(i);
            backend.load(bus.data(), bytes.data() + 1, count);
        }
    }
    const auto elapsed = std::chrono::duration<double, std::nano>(
        std::chrono::steady_clock::now() - start).count();
    uint64_t hash = 14695981039346656037ull;
    for (int32_t value : bus) hash = Checksum(hash, static_cast<uint32_t>(value));
    for (uint8_t value : bytes) hash = Checksum(hash, value);
    std::printf("%s,%s,%u,%u,%.3f,%.3f,%016llx\n", backend.name, kernel.c_str(), count,
        iterations, elapsed / iterations, elapsed / (static_cast<double>(iterations) * count),
        static_cast<unsigned long long>(hash));
    return hash;
}

void RunBenchmarks(uint32_t iterations) {
    std::puts("backend,kernel,samples,iterations,ns_per_block,ns_per_sample,checksum");
    for (uint32_t count : {32u, 160u, 480u}) {
        for (const char* kernel : {"store", "load"}) {
            const uint64_t scalar = Benchmark(kScalar, kernel, count, iterations);
            const uint64_t selected = Benchmark(kSelected, kernel, count, iterations);
            Require(scalar == selected, "benchmark checksum differs");
        }
    }
}

} // namespace

int main(int argc, char** argv) {
    try {
        if (argc >= 2 && std::string(argv[1]) == "--benchmark") {
            uint32_t iterations = 200000;
            if (argc == 3) {
                const std::string argument = argv[2];
                const auto result = std::from_chars(argument.data(), argument.data() + argument.size(), iterations);
                Require(result.ec == std::errc{} && result.ptr == argument.data() + argument.size() &&
                        iterations > 0 && iterations <= 100000000, "invalid benchmark iterations");
            }
            Require(argc <= 3, "usage: ax_mix_kernels_tests [--benchmark [iterations]]");
            RunBenchmarks(iterations);
        } else {
            Require(argc == 1, "usage: ax_mix_kernels_tests [--benchmark [iterations]]");
            g_random = 0x12345678u;
            TestBackend(kScalar);
            g_random = 0x12345678u;
            TestBackend(kSelected);
            std::printf("AX mix kernels (%s): passed\n", kSelected.name);
        }
        return 0;
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
}
