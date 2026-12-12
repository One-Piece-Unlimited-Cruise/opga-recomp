#pragma once

#include "isa/big_endian.h"

// AX/DSP mix-buffer marshalling kernels: host int32 <-> big-endian guest words, used by ReadGuestS32Buffer /
// WriteGuestS32Buffer (ax_memory.cpp) for every bus the GameCube AX mixer (ax_gc.cpp) uploads or downloads.
// Each has a scalar reference and architecture-specific SIMD forms.

#include <cstddef>
#include <cstdint>
#include <cstring>

#if defined(__AVX2__)
#include <immintrin.h>
#define MKW_AX_MIX_AVX2 1
#else
#define MKW_AX_MIX_AVX2 0
#endif

#if !MKW_AX_MIX_AVX2 && defined(__aarch64__) && defined(__ARM_NEON) && !defined(__AARCH64EB__)
#include <arm_neon.h>
#define MKW_AX_MIX_NEON 1
#else
#define MKW_AX_MIX_NEON 0
#endif

namespace AxMixKernels {

inline void StoreBigEndian32Scalar(uint8_t* dst, const int32_t* src, size_t count) {
    for (size_t i = 0; i < count; ++i) {
        BigEndian::Write32(dst + i * sizeof(uint32_t), static_cast<uint32_t>(src[i]));
    }
}

inline void LoadBigEndian32Scalar(int32_t* dst, const uint8_t* src, size_t count) {
    for (size_t i = 0; i < count; ++i) {
        dst[i] = static_cast<int32_t>(BigEndian::Read32(src + i * sizeof(uint32_t)));
    }
}

#if MKW_AX_MIX_AVX2
inline __m256i ByteSwapMask32() {
    return _mm256_setr_epi8(3, 2, 1, 0, 7, 6, 5, 4, 11, 10, 9, 8, 15, 14, 13, 12,
                            3, 2, 1, 0, 7, 6, 5, 4, 11, 10, 9, 8, 15, 14, 13, 12);
}

inline void StoreBigEndian32Avx2(uint8_t* dst, const int32_t* src, size_t count) {
    const __m256i mask = ByteSwapMask32();
    size_t i = 0;
    for (; i + 8 <= count; i += 8) {
        const __m256i value =
            _mm256_loadu_si256(reinterpret_cast<const __m256i*>(src + i));
        _mm256_storeu_si256(reinterpret_cast<__m256i*>(dst + i * sizeof(uint32_t)),
                            _mm256_shuffle_epi8(value, mask));
    }
    StoreBigEndian32Scalar(dst + i * sizeof(uint32_t), src + i, count - i);
}

inline void LoadBigEndian32Avx2(int32_t* dst, const uint8_t* src, size_t count) {
    const __m256i mask = ByteSwapMask32();
    size_t i = 0;
    for (; i + 8 <= count; i += 8) {
        const __m256i value = _mm256_loadu_si256(
            reinterpret_cast<const __m256i*>(src + i * sizeof(uint32_t)));
        _mm256_storeu_si256(reinterpret_cast<__m256i*>(dst + i),
                            _mm256_shuffle_epi8(value, mask));
    }
    LoadBigEndian32Scalar(dst + i, src + i * sizeof(uint32_t), count - i);
}
#endif

#if MKW_AX_MIX_NEON
inline void StoreBigEndian32Neon(uint8_t* dst, const int32_t* src, size_t count) {
    size_t i = 0;
    for (; count - i >= 4; i += 4) {
        const uint8x16_t bytes = vreinterpretq_u8_s32(vld1q_s32(src + i));
        vst1q_u8(dst + i * sizeof(uint32_t), vrev32q_u8(bytes));
    }
    StoreBigEndian32Scalar(dst + i * sizeof(uint32_t), src + i, count - i);
}

inline void LoadBigEndian32Neon(int32_t* dst, const uint8_t* src, size_t count) {
    size_t i = 0;
    for (; count - i >= 4; i += 4) {
        const uint8x16_t bytes = vld1q_u8(src + i * sizeof(uint32_t));
        vst1q_s32(dst + i, vreinterpretq_s32_u8(vrev32q_u8(bytes)));
    }
    LoadBigEndian32Scalar(dst + i, src + i * sizeof(uint32_t), count - i);
}
#endif

inline void StoreBigEndian32(uint8_t* dst, const int32_t* src, size_t count) {
#if MKW_AX_MIX_AVX2
    StoreBigEndian32Avx2(dst, src, count);
#elif MKW_AX_MIX_NEON
    StoreBigEndian32Neon(dst, src, count);
#else
    StoreBigEndian32Scalar(dst, src, count);
#endif
}

inline void LoadBigEndian32(int32_t* dst, const uint8_t* src, size_t count) {
#if MKW_AX_MIX_AVX2
    LoadBigEndian32Avx2(dst, src, count);
#elif MKW_AX_MIX_NEON
    LoadBigEndian32Neon(dst, src, count);
#else
    LoadBigEndian32Scalar(dst, src, count);
#endif
}

} // namespace AxMixKernels
