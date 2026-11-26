#pragma once

#include "assets/PngLoader.hpp"
#include "render/GLPlatform.hpp"
#include <filesystem>

namespace mc {

struct NineSliceInfo {
    bool valid = false;
    int width = 0;
    int height = 0;
    int borderLeft = 0;
    int borderRight = 0;
    int borderTop = 0;
    int borderBottom = 0;
};

class Texture2D {
public:
    Texture2D() = default;
    ~Texture2D() { destroy(); }

    Texture2D(const Texture2D&) = delete;
    Texture2D& operator=(const Texture2D&) = delete;
    Texture2D(Texture2D&& o) noexcept { moveFrom(std::move(o)); }
    Texture2D& operator=(Texture2D&& o) noexcept {
        if (this != &o) {
            destroy();
            moveFrom(std::move(o));
        }
        return *this;
    }

    bool loadFromFile(const std::filesystem::path& path, bool linear = false, bool repeat = false);
    bool loadFromImage(const ImageData& img, bool linear = false, bool repeat = false);
    void destroy();

    void bind(int unit = 0) const {
        glActiveTexture(GL_TEXTURE0 + unit);
        glBindTexture(GL_TEXTURE_2D, id_);
    }

    GLuint id() const { return id_; }
    int width() const { return width_; }
    int height() const { return height_; }
    bool valid() const { return id_ != 0; }
    const NineSliceInfo& nineSlice() const { return nineSlice_; }

private:
    GLuint id_ = 0;
    int width_ = 0;
    int height_ = 0;
    NineSliceInfo nineSlice_{};

    void moveFrom(Texture2D&& o) noexcept {
        id_ = o.id_;
        width_ = o.width_;
        height_ = o.height_;
        nineSlice_ = o.nineSlice_;
        o.id_ = 0;
        o.width_ = 0;
        o.height_ = 0;
    }
};

} // namespace mc
