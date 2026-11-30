#pragma once

#include <cstddef>
#include <cstdint>

#if defined(__SSE2__) || defined(_M_X64) || (defined(_M_IX86_FP) && _M_IX86_FP >= 2)
#include <emmintrin.h>
#endif

namespace dxvk {

  // Supports unaligned buffers and exact in-place conversion.
  inline void SwapBgraToRgba(void* dst, const void* src, size_t count) {
    auto* output = static_cast<uint8_t*>(dst);
    const auto* input = static_cast<const uint8_t*>(src);

#if defined(__SSE2__) || defined(_M_X64) || (defined(_M_IX86_FP) && _M_IX86_FP >= 2)
    const auto greenAlpha = _mm_set1_epi32(-16711936); // 0xFF00FF00
    const auto red = _mm_set1_epi32(0x00FF0000);
    const auto blue = _mm_set1_epi32(0x000000FF);

    for (; count >= 4; count -= 4, input += 16, output += 16) {
      auto pixels = _mm_loadu_si128(reinterpret_cast<const __m128i*>(input));
      auto swapped = _mm_or_si128(_mm_and_si128(pixels, greenAlpha),
        _mm_or_si128(_mm_srli_epi32(_mm_and_si128(pixels, red), 16),
                     _mm_slli_epi32(_mm_and_si128(pixels, blue), 16)));
      _mm_storeu_si128(reinterpret_cast<__m128i*>(output), swapped);
    }
#endif

    for (; count; --count, input += 4, output += 4) {
      const uint8_t blue = input[0];
      output[0] = input[2];
      output[1] = input[1];
      output[2] = blue;
      output[3] = input[3];
    }
  }

}
