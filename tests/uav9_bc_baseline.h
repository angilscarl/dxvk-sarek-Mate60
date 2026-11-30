#pragma once

// Previous upload decoder, retained as the timing baseline.
#include "d3d11_bc.h"

namespace baseline {

  // Decode one pitched BC subresource to tightly packed texels.
  [[gnu::noinline]] inline void DecodeBc(void* dst, const void* src, size_t srcPitch,
      uint32_t width, uint32_t height, VkFormat format) {
    const bool bc1 = format >= VK_FORMAT_BC1_RGB_UNORM_BLOCK && format <= VK_FORMAT_BC1_RGBA_SRGB_BLOCK;
    const bool bc4 = format == VK_FORMAT_BC4_UNORM_BLOCK || format == VK_FORMAT_BC4_SNORM_BLOCK;
    const bool bc5 = format == VK_FORMAT_BC5_UNORM_BLOCK || format == VK_FORMAT_BC5_SNORM_BLOCK;
    const bool hdr = format == VK_FORMAT_BC6H_UFLOAT_BLOCK || format == VK_FORMAT_BC6H_SFLOAT_BLOCK;
    const bool rgb = format == VK_FORMAT_BC1_RGB_UNORM_BLOCK || format == VK_FORMAT_BC1_RGB_SRGB_BLOCK;
    const size_t blockSize = bc1 || bc4 ? 8 : 16;
    const size_t pixelSize = hdr ? 8 : bc4 ? 1 : bc5 ? 2 : 4;
    const size_t dstPitch = size_t(width) * pixelSize;
    const auto* source = static_cast<const uint8_t*>(src);
    auto* output = static_cast<uint8_t*>(dst);

    for (uint32_t y = 0; y < height; y += 4) {
      for (uint32_t x = 0; x < width; x += 4) {
        unsigned long long block[2];
        std::memcpy(block, source + size_t(y / 4) * srcPitch + size_t(x / 4) * blockSize, blockSize);
        const uint32_t columns = std::min(4u, width - x);
        const uint32_t rows = std::min(4u, height - y);
        uint8_t* dest = output + size_t(y) * dstPitch + size_t(x) * pixelSize;
        alignas(uint32_t) uint8_t pixels[64];
        const int blockPitch = int(pixelSize * 4);

        switch (format) {
          case VK_FORMAT_BC1_RGB_UNORM_BLOCK:
          case VK_FORMAT_BC1_RGB_SRGB_BLOCK:
          case VK_FORMAT_BC1_RGBA_UNORM_BLOCK:
          case VK_FORMAT_BC1_RGBA_SRGB_BLOCK:
            bcdec_bc1(block, pixels, blockPitch);
            if (rgb) {
              for (size_t i = 3; i < sizeof(pixels); i += 4)
                pixels[i] = 255;
            }
            break;
          case VK_FORMAT_BC2_UNORM_BLOCK:
          case VK_FORMAT_BC2_SRGB_BLOCK:
            bcdec_bc2(block, pixels, blockPitch);
            break;
          case VK_FORMAT_BC3_UNORM_BLOCK:
          case VK_FORMAT_BC3_SRGB_BLOCK:
            bcdec_bc3(block, pixels, blockPitch);
            break;
          case VK_FORMAT_BC4_UNORM_BLOCK:
          case VK_FORMAT_BC4_SNORM_BLOCK:
            bcdec_bc4(block, pixels, blockPitch, format == VK_FORMAT_BC4_SNORM_BLOCK);
            break;
          case VK_FORMAT_BC5_UNORM_BLOCK:
          case VK_FORMAT_BC5_SNORM_BLOCK:
            bcdec_bc5(block, pixels, blockPitch, format == VK_FORMAT_BC5_SNORM_BLOCK);
            break;
          case VK_FORMAT_BC6H_UFLOAT_BLOCK:
          case VK_FORMAT_BC6H_SFLOAT_BLOCK: {
            uint16_t rgbBlock[4][4][3];
            bcdec_bc6h_half(block, rgbBlock, 12, format == VK_FORMAT_BC6H_SFLOAT_BLOCK);
            for (uint32_t row = 0; row < rows; row++) {
              for (uint32_t col = 0; col < columns; col++) {
                const uint16_t rgba[] = {
                  rgbBlock[row][col][0], rgbBlock[row][col][1], rgbBlock[row][col][2], 0x3c00
                };
                std::memcpy(dest + size_t(row) * dstPitch + col * 8, rgba, sizeof(rgba));
              }
            }
            continue;
          }
          case VK_FORMAT_BC7_UNORM_BLOCK:
          case VK_FORMAT_BC7_SRGB_BLOCK:
            bcdec_bc7(block, pixels, blockPitch);
            break;
          default:
            return;
        }

        for (uint32_t row = 0; row < rows; row++)
          std::memcpy(dest + size_t(row) * dstPitch, pixels + row * blockPitch, columns * pixelSize);
      }
    }
  }

}
