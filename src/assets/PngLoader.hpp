#pragma once

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <vector>

namespace mc {

struct ImageData {
    int width = 0;
    int height = 0;
    std::vector<uint8_t> pixels; // RGBA8, top-to-bottom

    bool valid() const { return width > 0 && height > 0 && pixels.size() == static_cast<size_t>(width * height * 4); }

    uint32_t sampleRGBA(int x, int y) const {
        if (!valid()) return 0xFFFFFFFFu;
        x = std::clamp(x, 0, width - 1);
        y = std::clamp(y, 0, height - 1);
        size_t idx = static_cast<size_t>((y * width + x) * 4);
        return (static_cast<uint32_t>(pixels[idx]) << 24) |
               (static_cast<uint32_t>(pixels[idx + 1]) << 16) |
               (static_cast<uint32_t>(pixels[idx + 2]) << 8) |
               static_cast<uint32_t>(pixels[idx + 3]);
    }
};

class PngLoader {
public:
    static bool load(const std::filesystem::path& path, ImageData& out);
    static bool saveRGBA(const std::filesystem::path& path, int width, int height, const uint8_t* rgbaTopDown);
};

} // namespace mc
