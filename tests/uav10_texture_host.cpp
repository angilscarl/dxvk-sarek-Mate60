#include "d3d11_bc.h"
#include "d3d11_bgra.h"
#include "uav9_bc_baseline.h"

#include <array>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <random>
#include <vector>

struct Format {
  VkFormat vk;
  const char* name;
  unsigned blockBytes;
  unsigned pixelBytes;
};

constexpr Format formats[] = {
  {VK_FORMAT_BC1_RGB_UNORM_BLOCK, "BC1 RGB", 8, 4},
  {VK_FORMAT_BC1_RGB_SRGB_BLOCK, "BC1 RGB sRGB", 8, 4},
  {VK_FORMAT_BC1_RGBA_UNORM_BLOCK, "BC1 RGBA", 8, 4},
  {VK_FORMAT_BC1_RGBA_SRGB_BLOCK, "BC1 RGBA sRGB", 8, 4},
  {VK_FORMAT_BC2_UNORM_BLOCK, "BC2", 16, 4},
  {VK_FORMAT_BC2_SRGB_BLOCK, "BC2 sRGB", 16, 4},
  {VK_FORMAT_BC3_UNORM_BLOCK, "BC3", 16, 4},
  {VK_FORMAT_BC3_SRGB_BLOCK, "BC3 sRGB", 16, 4},
  {VK_FORMAT_BC4_UNORM_BLOCK, "BC4 UNORM", 8, 1},
  {VK_FORMAT_BC4_SNORM_BLOCK, "BC4 SNORM", 8, 1},
  {VK_FORMAT_BC5_UNORM_BLOCK, "BC5 UNORM", 16, 2},
  {VK_FORMAT_BC5_SNORM_BLOCK, "BC5 SNORM", 16, 2},
  {VK_FORMAT_BC6H_UFLOAT_BLOCK, "BC6H UFLOAT", 16, 8},
  {VK_FORMAT_BC6H_SFLOAT_BLOCK, "BC6H SFLOAT", 16, 8},
  {VK_FORMAT_BC7_UNORM_BLOCK, "BC7", 16, 4},
  {VK_FORMAT_BC7_SRGB_BLOCK, "BC7 sRGB", 16, 4},
};

constexpr unsigned bc6Modes[] = {0, 1, 2, 6, 10, 14, 18, 22, 26, 30, 3, 7, 11, 15, 19, 23, 27, 31};
std::mt19937 randomBytes(0xD311);

void FillBlocks(uint8_t* src, size_t pitch, unsigned width, unsigned height,
    Format format, unsigned firstMode) {
  unsigned blockIndex = firstMode;
  for (unsigned y = 0; y < (height + 3) / 4; ++y) {
    for (unsigned x = 0; x < (width + 3) / 4; ++x, ++blockIndex) {
      auto* block = src + y * pitch + x * format.blockBytes;
      for (unsigned i = 0; i < format.blockBytes; ++i)
        block[i] = uint8_t(randomBytes());

      if (format.vk <= VK_FORMAT_BC1_RGBA_SRGB_BLOCK) {
        // Greater, less, and equal endpoints, with at least one palette index 3.
        block[0] = (blockIndex % 3 == 0) ? 255 : 0;
        block[1] = 0;
        block[2] = (blockIndex % 3 == 1) ? 255 : 0;
        block[3] = 0;
        block[4] |= 3;
      } else if (format.vk >= VK_FORMAT_BC7_UNORM_BLOCK) {
        const unsigned mode = blockIndex % 9;
        block[0] = mode == 8 ? 0 : (block[0] & (0xfeu << mode)) | (1u << mode);
      } else if (format.pixelBytes == 8) {
        const unsigned mode = bc6Modes[blockIndex % std::size(bc6Modes)];
        const unsigned mask = mode < 2 ? 3 : 31;
        block[0] = (block[0] & ~mask) | mode;
      }
    }
  }
}

// Decode each block in isolation with the previous tight-output decoder,
// then place and clip each individual texel in the pitched reference image.
void ReferenceBc(uint8_t* dst, const uint8_t* src, size_t dstPitch, size_t srcPitch,
    unsigned width, unsigned height, Format format) {
  for (unsigned y = 0; y < height; y += 4) {
    for (unsigned x = 0; x < width; x += 4) {
      uint8_t pixels[16 * 8];
      baseline::DecodeBc(pixels, src + (y / 4) * srcPitch + (x / 4) * format.blockBytes,
        format.blockBytes, 4, 4, format.vk);
      for (unsigned row = 0; row < 4 && y + row < height; ++row) {
        for (unsigned col = 0; col < 4 && x + col < width; ++col) {
          std::memcpy(dst + (y + row) * dstPitch + (x + col) * format.pixelBytes,
            pixels + (row * 4 + col) * format.pixelBytes, format.pixelBytes);
        }
      }
    }
  }
}

void TestBc() {
  const unsigned sizes[][2] = {{4, 4}, {640, 360}, {640, 368}, {1024, 1024},
    {1, 1}, {2, 3}, {3, 2}, {5, 7}, {13, 9}, {640, 361}, {641, 368}};
  unsigned cases = 0;
  for (auto format : formats) {
    for (const auto& size : sizes) {
      const auto width = size[0];
      const auto height = size[1];
      for (unsigned layout = 0; layout < 4; ++layout) {
        const size_t srcBytes = ((width + 3) / 4) * format.blockBytes;
        const size_t srcPitch = srcBytes + (layout & 1 ? 19 : 0);
        const size_t dstBytes = size_t(width) * format.pixelBytes;
        const size_t dstPitch = dstBytes + (layout & 2 ? 13 : 0);
        const size_t srcOffset = layout & 1 ? 1 : 0;
        const size_t dstOffset = 16 + (layout & 2 ? 3 : 0);

        std::vector<uint8_t> source(srcOffset + (((height + 3) / 4) - 1) * srcPitch + srcBytes);
        std::vector<uint8_t> expected(dstOffset + height * dstPitch + 16, 0xa5);
        auto actual = expected;
        FillBlocks(source.data() + srcOffset, srcPitch, width, height, format, layout);
        ReferenceBc(expected.data() + dstOffset, source.data() + srcOffset,
          dstPitch, srcPitch, width, height, format);
        dxvk::DecodeBc(actual.data() + dstOffset, source.data() + srcOffset, srcPitch,
          width, height, format.vk, layout & 2 ? dstPitch : 0);

        if (actual != expected) {
          std::fprintf(stderr, "FAIL %s %ux%u layout %u byte %td\n", format.name,
            width, height, layout, std::mismatch(actual.begin(), actual.end(), expected.begin()).first - actual.begin());
          std::exit(1);
        }
        ++cases;
      }
    }
  }
  std::printf("PASS BC: %u bit-exact cases, including padding/canaries and every BC6H/BC7 mode\n", cases);
}

[[gnu::noinline]] void ReferenceSwap(void* dst, const void* src, size_t count) {
  auto* d = static_cast<uint8_t*>(dst);
  const auto* s = static_cast<const uint8_t*>(src);
  for (size_t i = 0; i < count; ++i) {
    d[4 * i + 0] = s[4 * i + 2];
    d[4 * i + 1] = s[4 * i + 1];
    d[4 * i + 2] = s[4 * i + 0];
    d[4 * i + 3] = s[4 * i + 3];
  }
}

void TestSwap() {
  const size_t counts[] = {0, 1, 3, 4, 7, 8, 15, 16, 640 * 368};
  unsigned cases = 0;
  for (size_t count : counts) {
    for (size_t srcOffset = 0; srcOffset < 16; ++srcOffset) {
      std::vector<uint8_t> source(srcOffset + 4 * count + 16, 0xa5);
      for (size_t i = 0; i < 4 * count; ++i)
        source[srcOffset + i] = uint8_t(randomBytes());

      for (size_t dstOffset = 16; dstOffset < 32; ++dstOffset) {
        std::vector<uint8_t> expected(dstOffset + 4 * count + 16, 0x5a);
        auto actual = expected;
        ReferenceSwap(expected.data() + dstOffset, source.data() + srcOffset, count);
        dxvk::SwapBgraToRgba(actual.data() + dstOffset, source.data() + srcOffset, count);
        if (actual != expected)
          std::exit(EXIT_FAILURE);
        ++cases;
      }

      auto expected = source;
      auto actual = source;
      ReferenceSwap(expected.data() + srcOffset, source.data() + srcOffset, count);
      dxvk::SwapBgraToRgba(actual.data() + srcOffset, actual.data() + srcOffset, count);
      if (actual != expected)
        std::exit(EXIT_FAILURE);
      ++cases;
    }
  }
  dxvk::SwapBgraToRgba(nullptr, nullptr, 0);
  std::printf("PASS BGRA: %u bit-exact cases plus null/zero, including in-place and every byte alignment\n", cases);
}

[[gnu::noinline]] void ScalarSwap(uint32_t* pixels, size_t count) {
  for (size_t i = 0; i < count; ++i) {
    const uint32_t px = pixels[i];
    pixels[i] = (px & 0xFF00FF00u) | ((px & 0x00FF0000u) >> 16) | ((px & 0x000000FFu) << 16);
  }
}

template<typename Baseline, typename Optimized>
void Bench(const char* name, unsigned w, unsigned h, unsigned iterations,
    Baseline baselineFn, Optimized optimizedFn) {
  std::array<double, 7> oldTimes, newTimes;
  auto measure = [=](auto fn) {
    const auto start = std::chrono::steady_clock::now();
    for (unsigned i = 0; i < iterations; ++i)
      fn();
    return std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - start).count() / iterations;
  };

  baselineFn();
  optimizedFn();
  for (size_t round = 0; round < oldTimes.size(); ++round) {
    if (round % 2) {
      newTimes[round] = measure(optimizedFn);
      oldTimes[round] = measure(baselineFn);
    } else {
      oldTimes[round] = measure(baselineFn);
      newTimes[round] = measure(optimizedFn);
    }
  }
  std::sort(oldTimes.begin(), oldTimes.end());
  std::sort(newTimes.begin(), newTimes.end());
  const double oldTime = oldTimes[oldTimes.size() / 2], newTime = newTimes[newTimes.size() / 2];
  std::printf("%-8s %4ux%-4u %9.2f %9.2f %6.2fx\n", name, w, h, oldTime, newTime, oldTime / newTime);
}

void BenchConversions() {
  std::puts("Format       Extent     uav9 us  uav10 us  Speedup");
  for (auto format : {formats[2], formats[6], formats[14]}) {
    for (unsigned width : {640, 1024}) {
      const unsigned height = width == 640 ? 360 : 1024;
      const size_t pitch = (width / 4) * format.blockBytes;
      std::vector<uint8_t> source(pitch * (height / 4));
      std::vector<uint8_t> dst(size_t(width) * height * format.pixelBytes);
      FillBlocks(source.data(), pitch, width, height, format, 0);
      Bench(format.name, width, height, 32,
        [&] { baseline::DecodeBc(dst.data(), source.data(), pitch, width, height, format.vk); },
        [&] { dxvk::DecodeBc(dst.data(), source.data(), pitch, width, height, format.vk); });
    }
  }

  std::vector<uint32_t> pixels(640 * 368);
  for (auto& pixel : pixels)
    pixel = randomBytes();
  Bench("BGRA", 640, 368, 1024,
    [&] { ScalarSwap(pixels.data(), pixels.size()); },
    [&] { dxvk::SwapBgraToRgba(pixels.data(), pixels.data(), pixels.size()); });
}

int main() {
  TestBc();
  TestSwap();
  BenchConversions();
}
