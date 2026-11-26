#include "assets/Texture.hpp"

#include <fstream>
#include <nlohmann/json.hpp>

namespace mc {

bool Texture2D::loadFromFile(const std::filesystem::path& path, bool linear, bool repeat) {
    ImageData img;
    if (!PngLoader::load(path, img)) return false;

    nineSlice_ = {};
    auto mcmeta = std::filesystem::path(path.string() + ".mcmeta");
    if (std::filesystem::is_regular_file(mcmeta)) {
        try {
            std::ifstream in(mcmeta);
            nlohmann::json j;
            in >> j;
            if (j.contains("gui") && j["gui"].contains("scaling")) {
                const auto& sc = j["gui"]["scaling"];
                if (sc.value("type", "") == "nine_slice") {
                    nineSlice_.valid = true;
                    nineSlice_.width = sc.value("width", img.width);
                    nineSlice_.height = sc.value("height", img.height);
                    if (sc.contains("border")) {
                        const auto& b = sc["border"];
                        if (b.is_number_integer()) {
                            int v = b.get<int>();
                            nineSlice_.borderLeft = nineSlice_.borderRight = v;
                            nineSlice_.borderTop = nineSlice_.borderBottom = v;
                        } else if (b.is_object()) {
                            nineSlice_.borderLeft = b.value("left", 0);
                            nineSlice_.borderRight = b.value("right", 0);
                            nineSlice_.borderTop = b.value("top", 0);
                            nineSlice_.borderBottom = b.value("bottom", 0);
                        }
                    }
                }
            }
        } catch (...) {
        }
    }

    return loadFromImage(img, linear, repeat);
}

bool Texture2D::loadFromImage(const ImageData& img, bool linear, bool repeat) {
    if (!img.valid()) return false;
    destroy();

    glGenTextures(1, &id_);
    glBindTexture(GL_TEXTURE_2D, id_);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, linear ? GL_LINEAR : GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, linear ? GL_LINEAR : GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, repeat ? GL_REPEAT : GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, repeat ? GL_REPEAT : GL_CLAMP_TO_EDGE);

    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, img.width, img.height, 0, GL_RGBA, GL_UNSIGNED_BYTE, img.pixels.data());

    width_ = img.width;
    height_ = img.height;
    return true;
}

void Texture2D::destroy() {
    if (id_ != 0) {
        glDeleteTextures(1, &id_);
        id_ = 0;
    }
    width_ = 0;
    height_ = 0;
}

} // namespace mc
