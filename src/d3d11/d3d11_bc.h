#pragma once

#include <algorithm>
#include <climits>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <type_traits>

#include <vulkan/vulkan_core.h>

#define BCDEC_BC4BC5_PRECISE
#define BCDECDEF static inline
#define BCDEC_IMPLEMENTATION
#include "bcdec.h"
#undef BCDEC_IMPLEMENTATION
#undef BCDECDEF
#undef BCDEC_BC4BC5_PRECISE

namespace dxvk {

  template<size_t BlockSize, size_t PixelSize, typename Decoder>
  static inline void DecodeBcBlocks(void* dst, const void* src, size_t srcPitch,
      uint32_t width, uint32_t height, size_t dstPitch, Decoder decode) {
    const auto* source = static_cast<const uint8_t*>(src);
    auto* output = static_cast<uint8_t*>(dst);
    const size_t fullWidth = width & ~3u;
    const size_t fullHeight = height & ~3u;

    for (size_t y = 0; y < height; y += 4) {
      const auto* block = source + (y / 4) * srcPitch;
      auto* dest = output + y * dstPitch;
      size_t x = 0;

      if (y < fullHeight && dstPitch <= INT_MAX) {
        for (; x < fullWidth; x += 4, block += BlockSize, dest += 4 * PixelSize)
          decode(block, dest, int(dstPitch));
      }

      const size_t rows = std::min<size_t>(4, height - y);
      for (; x < width; x += 4, block += BlockSize) {
        uint8_t pixels[16 * PixelSize];
        decode(block, pixels, 4 * PixelSize);
        const size_t bytes = std::min<size_t>(4, width - x) * PixelSize;
        for (size_t row = 0; row < rows; row++)
          std::memcpy(dest + row * dstPitch, pixels + row * 4 * PixelSize, bytes);
        dest += bytes;
      }
    }
  }

  template<bool Signed>
  static inline void DecodeBc6hRgba(const void* block, uint8_t* dest, int pitch) {
    uint16_t rgb[4][4][3];
    bcdec_bc6h_half(block, rgb, 12, Signed);

    for (size_t row = 0; row < 4; row++) {
      for (size_t col = 0; col < 4; col++) {
        const uint16_t rgba[] = { rgb[row][col][0], rgb[row][col][1], rgb[row][col][2], 0x3c00 };
        std::memcpy(dest + row * size_t(pitch) + col * sizeof(rgba), rgba, sizeof(rgba));
      }
    }
  }

  // A zero destination pitch selects tightly packed output.
  static inline void DecodeBc(void* dst, const void* src, size_t srcPitch,
      uint32_t width, uint32_t height, VkFormat format, size_t dstPitch = 0) {
    if (!width || !height)
      return;

    const auto decode = [&](auto blockSize, auto pixelSize, auto decoder) {
      DecodeBcBlocks<decltype(blockSize)::value, decltype(pixelSize)::value>(
        dst, src, srcPitch, width, height, dstPitch ? dstPitch : size_t(width) * pixelSize, decoder);
    };

    using B8 = std::integral_constant<size_t, 8>;
    using B16 = std::integral_constant<size_t, 16>;
    using P1 = std::integral_constant<size_t, 1>;
    using P2 = std::integral_constant<size_t, 2>;
    using P4 = std::integral_constant<size_t, 4>;
    using P8 = std::integral_constant<size_t, 8>;

    switch (format) {
      case VK_FORMAT_BC1_RGB_UNORM_BLOCK:
      case VK_FORMAT_BC1_RGB_SRGB_BLOCK:
        decode(B8{}, P4{}, [](const void* block, uint8_t* pixels, int pitch) {
          bcdec__color_block(block, pixels, pitch, 0, 1);
        });
        break;
      case VK_FORMAT_BC1_RGBA_UNORM_BLOCK:
      case VK_FORMAT_BC1_RGBA_SRGB_BLOCK:
        decode(B8{}, P4{}, bcdec_bc1);
        break;
      case VK_FORMAT_BC2_UNORM_BLOCK:
      case VK_FORMAT_BC2_SRGB_BLOCK:
        decode(B16{}, P4{}, bcdec_bc2);
        break;
      case VK_FORMAT_BC3_UNORM_BLOCK:
      case VK_FORMAT_BC3_SRGB_BLOCK:
        decode(B16{}, P4{}, bcdec_bc3);
        break;
      case VK_FORMAT_BC4_UNORM_BLOCK:
        decode(B8{}, P1{}, [](const void* b, uint8_t* d, int p) { bcdec_bc4(b, d, p, 0); });
        break;
      case VK_FORMAT_BC4_SNORM_BLOCK:
        decode(B8{}, P1{}, [](const void* b, uint8_t* d, int p) { bcdec_bc4(b, d, p, 1); });
        break;
      case VK_FORMAT_BC5_UNORM_BLOCK:
        decode(B16{}, P2{}, [](const void* b, uint8_t* d, int p) { bcdec_bc5(b, d, p, 0); });
        break;
      case VK_FORMAT_BC5_SNORM_BLOCK:
        decode(B16{}, P2{}, [](const void* b, uint8_t* d, int p) { bcdec_bc5(b, d, p, 1); });
        break;
      case VK_FORMAT_BC6H_UFLOAT_BLOCK:
        decode(B16{}, P8{}, DecodeBc6hRgba<false>);
        break;
      case VK_FORMAT_BC6H_SFLOAT_BLOCK:
        decode(B16{}, P8{}, DecodeBc6hRgba<true>);
        break;
      case VK_FORMAT_BC7_UNORM_BLOCK:
      case VK_FORMAT_BC7_SRGB_BLOCK:
        decode(B16{}, P4{}, bcdec_bc7);
        break;
      default:
        break;
    }
  }

}
