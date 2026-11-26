#include "assets/TextureAtlas.hpp"
#include "core/Logger.hpp"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <nlohmann/json.hpp>

namespace mc {

void TextureAtlas::init(const std::filesystem::path& mcAssetsDir) {
    destroy();
    assetsDir_ = mcAssetsDir;

    // Layer 0: classic magenta/black missing texture
    std::vector<uint8_t> missing(TILE_SIZE * TILE_SIZE * 4, 255);
    for (int y = 0; y < TILE_SIZE; ++y) {
        for (int x = 0; x < TILE_SIZE; ++x) {
            bool magenta = ((x / 8) + (y / 8)) % 2 == 0;
            size_t idx = static_cast<size_t>((y * TILE_SIZE + x) * 4);
            missing[idx + 0] = magenta ? 248 : 0;
            missing[idx + 1] = 0;
            missing[idx + 2] = magenta ? 248 : 0;
            missing[idx + 3] = 255;
        }
    }
    layers_.push_back(std::move(missing));
    avgColors_.push_back(glm::vec3(0.9f, 0.1f, 0.9f));
    nameToLayer_["missing"] = 0;

    PngLoader::load(assetsDir_ / "textures" / "colormap" / "grass.png", grassColormap_);
    PngLoader::load(assetsDir_ / "textures" / "colormap" / "foliage.png", foliageColormap_);
}

void TextureAtlas::destroy() {
    if (arrayTex_ != 0) {
        glDeleteTextures(1, &arrayTex_);
        arrayTex_ = 0;
    }
    if (arrayTex2_ != 0) {
        glDeleteTextures(1, &arrayTex2_);
        arrayTex2_ = 0;
    }
    built_ = false;
    nameToLayer_.clear();
    layers_.clear();
    avgColors_.clear();
    animations_.clear();
}

std::string TextureAtlas::normalizeResourceName(const std::string& name) {
    std::string res = name;
    if (res.rfind("minecraft:", 0) == 0) {
        res = res.substr(10);
    }
    if (res.size() > 4 && res.substr(res.size() - 4) == ".png") {
        res.resize(res.size() - 4);
    }
    return res;
}

void TextureAtlas::downsampleTo16x16(const ImageData& src, int srcYOffset, int frameDim, std::vector<uint8_t>& out16) {
    out16.assign(TILE_SIZE * TILE_SIZE * 4, 0);
    if (frameDim == TILE_SIZE && src.width == TILE_SIZE) {
        for (int y = 0; y < TILE_SIZE; ++y) {
            int sy = std::min(srcYOffset + y, src.height - 1);
            const uint8_t* row = src.pixels.data() + static_cast<size_t>(sy * src.width * 4);
            std::copy(row, row + TILE_SIZE * 4, out16.data() + static_cast<size_t>(y * TILE_SIZE * 4));
        }
        return;
    }

    float scaleX = static_cast<float>(src.width) / static_cast<float>(TILE_SIZE);
    float scaleY = static_cast<float>(frameDim) / static_cast<float>(TILE_SIZE);
    for (int y = 0; y < TILE_SIZE; ++y) {
        for (int x = 0; x < TILE_SIZE; ++x) {
            int sx0 = std::clamp(static_cast<int>(x * scaleX), 0, src.width - 1);
            int sy0 = std::clamp(srcYOffset + static_cast<int>(y * scaleY), 0, src.height - 1);
            int sx1 = std::clamp(static_cast<int>((x + 1) * scaleX), sx0 + 1, src.width);
            int sy1 = std::clamp(srcYOffset + static_cast<int>((y + 1) * scaleY), sy0 + 1, src.height);

            uint32_t r = 0, g = 0, b = 0, a = 0, cnt = 0;
            for (int sy = sy0; sy < sy1; ++sy) {
                for (int sx = sx0; sx < sx1; ++sx) {
                    size_t si = static_cast<size_t>((sy * src.width + sx) * 4);
                    uint32_t pa = src.pixels[si + 3];
                    r += src.pixels[si + 0] * pa;
                    g += src.pixels[si + 1] * pa;
                    b += src.pixels[si + 2] * pa;
                    a += pa;
                    ++cnt;
                }
            }
            size_t di = static_cast<size_t>((y * TILE_SIZE + x) * 4);
            if (a > 0) {
                out16[di + 0] = static_cast<uint8_t>(r / a);
                out16[di + 1] = static_cast<uint8_t>(g / a);
                out16[di + 2] = static_cast<uint8_t>(b / a);
                out16[di + 3] = static_cast<uint8_t>(a / std::max(1u, cnt));
            }
        }
    }
}

glm::vec3 TextureAtlas::computeAverageColor(const std::vector<uint8_t>& rgba16) {
    double r = 0, g = 0, b = 0, w = 0;
    for (size_t i = 0; i + 3 < rgba16.size(); i += 4) {
        double a = rgba16[i + 3] / 255.0;
        if (a > 0.05) {
            r += (rgba16[i + 0] / 255.0) * a;
            g += (rgba16[i + 1] / 255.0) * a;
            b += (rgba16[i + 2] / 255.0) * a;
            w += a;
        }
    }
    if (w <= 0.001) return glm::vec3(1.0f);
    return glm::vec3(static_cast<float>(r / w), static_cast<float>(g / w), static_cast<float>(b / w));
}

int TextureAtlas::registerTexture(const std::string& resourceName) {
    if (resourceName.empty()) return 0;
    std::string norm = normalizeResourceName(resourceName);
    auto it = nameToLayer_.find(norm);
    if (it != nameToLayer_.end()) return it->second;

    std::filesystem::path pngPath = assetsDir_ / "textures" / (norm + ".png");
    ImageData img;
    if (!PngLoader::load(pngPath, img)) {
        nameToLayer_[norm] = 0;
        return 0;
    }

    int layerIndex = static_cast<int>(layers_.size());
    nameToLayer_[norm] = layerIndex;

    auto mcmetaPath = std::filesystem::path(pngPath.string() + ".mcmeta");
    bool hasAnimMeta = std::filesystem::is_regular_file(mcmetaPath);
    int frameDim = img.width;
    int rawFrameCount = (frameDim > 0 && img.height >= frameDim) ? (img.height / frameDim) : 1;

    std::vector<uint8_t> firstFrame;
    downsampleTo16x16(img, 0, std::min(frameDim, img.height), firstFrame);
    layers_.push_back(firstFrame);
    avgColors_.push_back(computeAverageColor(firstFrame));

    if (rawFrameCount > 1 && (hasAnimMeta || img.height > img.width)) {
        AnimatedLayer anim;
        anim.layerIndex = layerIndex;
        anim.frametime = 2;
        anim.interpolate = false;

        for (int f = 0; f < rawFrameCount; ++f) {
            std::vector<uint8_t> frame16;
            downsampleTo16x16(img, f * frameDim, frameDim, frame16);
            anim.frames.push_back(std::move(frame16));
        }

        if (hasAnimMeta) {
            try {
                std::ifstream in(mcmetaPath);
                nlohmann::json j;
                in >> j;
                if (j.contains("animation")) {
                    const auto& a = j["animation"];
                    anim.frametime = std::max(1, a.value("frametime", 1));
                    anim.interpolate = a.value("interpolate", false);
                    if (a.contains("frames") && a["frames"].is_array()) {
                        for (const auto& fe : a["frames"]) {
                            if (fe.is_number_integer()) {
                                int idx = fe.get<int>();
                                if (idx >= 0 && idx < rawFrameCount) anim.frameOrder.push_back(idx);
                            } else if (fe.is_object() && fe.contains("index")) {
                                int idx = fe["index"].get<int>();
                                int t = std::max(1, fe.value("time", 1));
                                if (idx >= 0 && idx < rawFrameCount) {
                                    for (int k = 0; k < t; ++k) anim.frameOrder.push_back(idx);
                                }
                            }
                        }
                    }
                }
            } catch (...) {
            }
        }
        if (anim.frameOrder.empty()) {
            for (int f = 0; f < rawFrameCount; ++f) anim.frameOrder.push_back(f);
        }
        animations_.push_back(std::move(anim));
    }

    return layerIndex;
}

int TextureAtlas::registerExternalPng(const std::string& key, const std::filesystem::path& pngPath) {
    if (key.empty()) return 0;
    auto it = nameToLayer_.find(key);
    if (it != nameToLayer_.end()) return it->second;
    ImageData img;
    if (!PngLoader::load(pngPath, img) || !img.valid()) return 0;
    int layerIndex = static_cast<int>(layers_.size());
    nameToLayer_[key] = layerIndex;
    std::vector<uint8_t> out16;
    downsampleTo16x16(img, 0, std::min(img.width, img.height), out16);
    avgColors_.push_back(computeAverageColor(out16));
    layers_.push_back(std::move(out16));
    return layerIndex;
}

int TextureAtlas::registerProceduralTile(const std::string& key, uint8_t r, uint8_t g, uint8_t b, bool itemGemShape) {
    if (key.empty()) return 0;
    auto it = nameToLayer_.find(key);
    if (it != nameToLayer_.end()) return it->second;
    int layerIndex = static_cast<int>(layers_.size());
    nameToLayer_[key] = layerIndex;
    std::vector<uint8_t> tile(TILE_SIZE * TILE_SIZE * 4, 0);
    for (int y = 0; y < TILE_SIZE; ++y) {
        for (int x = 0; x < TILE_SIZE; ++x) {
            size_t idx = static_cast<size_t>((y * TILE_SIZE + x) * 4);
            if (itemGemShape) {
                float dx = (x - 7.5f) / 6.0f;
                float dy = (y - 7.5f) / 6.0f;
                float d = std::abs(dx) + std::abs(dy);
                if (d > 1.05f) continue; // transparent background around diamond/gem silhouette
                bool edge = (d > 0.84f);
                float shine = edge ? 0.52f : (1.15f - (dx + dy) * 0.25f);
                tile[idx + 0] = static_cast<uint8_t>(std::clamp<float>(r * shine, 0.0f, 255.0f));
                tile[idx + 1] = static_cast<uint8_t>(std::clamp<float>(g * shine, 0.0f, 255.0f));
                tile[idx + 2] = static_cast<uint8_t>(std::clamp<float>(b * shine, 0.0f, 255.0f));
                tile[idx + 3] = 255;
            } else {
                bool border = (x == 0 || y == 0 || x == 15 || y == 15);
                int grain = ((x * 37 + y * 91) % 29) - 14;
                float shade = border ? 0.78f : (1.0f + grain * 0.01f);
                tile[idx + 0] = static_cast<uint8_t>(std::clamp<float>(r * shade, 0.0f, 255.0f));
                tile[idx + 1] = static_cast<uint8_t>(std::clamp<float>(g * shade, 0.0f, 255.0f));
                tile[idx + 2] = static_cast<uint8_t>(std::clamp<float>(b * shade, 0.0f, 255.0f));
                tile[idx + 3] = 255;
            }
        }
    }
    avgColors_.push_back(computeAverageColor(tile));
    layers_.push_back(std::move(tile));
    return layerIndex;
}

int TextureAtlas::registerCenteredRegionTile(const std::string& key, const std::string& resourceName,
                                             int sx, int sy, int sw, int sh, int dstW, int dstH) {
    if (key.empty() || sw <= 0 || sh <= 0 || dstW <= 0 || dstH <= 0) return 0;
    auto it = nameToLayer_.find(key);
    if (it != nameToLayer_.end()) return it->second;

    std::string norm = normalizeResourceName(resourceName);
    ImageData img;
    if (!PngLoader::load(assetsDir_ / "textures" / (norm + ".png"), img) || !img.valid()) return 0;

    int layerIndex = static_cast<int>(layers_.size());
    nameToLayer_[key] = layerIndex;
    std::vector<uint8_t> tile(TILE_SIZE * TILE_SIZE * 4, 0);
    int ox = (TILE_SIZE - dstW) / 2;
    int oy = (TILE_SIZE - dstH) / 2;
    for (int y = 0; y < dstH; ++y) {
        int dy = oy + y;
        if (dy < 0 || dy >= TILE_SIZE) continue;
        int py = std::clamp(sy + (y * sh) / dstH, 0, img.height - 1);
        for (int x = 0; x < dstW; ++x) {
            int dx = ox + x;
            if (dx < 0 || dx >= TILE_SIZE) continue;
            int px = std::clamp(sx + (x * sw) / dstW, 0, img.width - 1);
            size_t si = static_cast<size_t>((py * img.width + px) * 4);
            size_t di = static_cast<size_t>((dy * TILE_SIZE + dx) * 4);
            for (int c = 0; c < 4; ++c) tile[di + c] = img.pixels[si + c];
        }
    }
    avgColors_.push_back(computeAverageColor(tile));
    layers_.push_back(std::move(tile));
    return layerIndex;
}

int TextureAtlas::registerTextureRegion(const std::string& resourceName, int sx, int sy, int sw, int sh) {
    if (resourceName.empty() || sw <= 0 || sh <= 0) return 0;
    std::string norm = normalizeResourceName(resourceName);
    std::string key = norm + "#" + std::to_string(sx) + "," + std::to_string(sy) + "," + std::to_string(sw) + "," + std::to_string(sh);
    auto it = nameToLayer_.find(key);
    if (it != nameToLayer_.end()) return it->second;

    std::filesystem::path pngPath = assetsDir_ / "textures" / (norm + ".png");
    ImageData img;
    if (!PngLoader::load(pngPath, img) || !img.valid()) {
        nameToLayer_[key] = 0;
        return 0;
    }

    std::vector<uint8_t> out16(TILE_SIZE * TILE_SIZE * 4, 0);
    for (int y = 0; y < TILE_SIZE; ++y) {
        int py = std::clamp(sy + (y * sh) / TILE_SIZE, 0, img.height - 1);
        for (int x = 0; x < TILE_SIZE; ++x) {
            int px = std::clamp(sx + (x * sw) / TILE_SIZE, 0, img.width - 1);
            size_t si = static_cast<size_t>((py * img.width + px) * 4);
            size_t di = static_cast<size_t>((y * TILE_SIZE + x) * 4);
            std::copy_n(img.pixels.data() + si, 4, out16.data() + di);
        }
    }

    int layerIndex = static_cast<int>(layers_.size());
    nameToLayer_[key] = layerIndex;
    avgColors_.push_back(computeAverageColor(out16));
    layers_.push_back(std::move(out16));
    return layerIndex;
}

void TextureAtlas::uploadLayerWithMipmaps(int layer, const uint8_t* rgba16) {
    GLuint targetTex = (layer >= splitLayer_) ? arrayTex2_ : arrayTex_;
    int localLayer = (layer >= splitLayer_) ? (layer - splitLayer_) : layer;
    if (targetTex == 0 || localLayer < 0) return;

    glBindTexture(GL_TEXTURE_2D_ARRAY, targetTex);
    glTexSubImage3D(GL_TEXTURE_2D_ARRAY, 0, 0, 0, localLayer, TILE_SIZE, TILE_SIZE, 1, GL_RGBA, GL_UNSIGNED_BYTE, rgba16);

    mipScratchA_.assign(rgba16, rgba16 + TILE_SIZE * TILE_SIZE * 4);
    int dim = TILE_SIZE;
    for (int level = 1; level <= 3; ++level) {
        int nextDim = dim / 2;
        mipScratchB_.assign(static_cast<size_t>(nextDim * nextDim * 4), 0);
        for (int y = 0; y < nextDim; ++y) {
            for (int x = 0; x < nextDim; ++x) {
                uint32_t r = 0, g = 0, b = 0, a = 0, maxA = 0;
                for (int dy = 0; dy < 2; ++dy) {
                    for (int dx = 0; dx < 2; ++dx) {
                        size_t si = static_cast<size_t>(((y * 2 + dy) * dim + (x * 2 + dx)) * 4);
                        uint32_t pa = mipScratchA_[si + 3];
                        r += mipScratchA_[si + 0] * pa;
                        g += mipScratchA_[si + 1] * pa;
                        b += mipScratchA_[si + 2] * pa;
                        a += pa;
                        maxA = std::max(maxA, pa);
                    }
                }
                size_t di = static_cast<size_t>((y * nextDim + x) * 4);
                if (a > 0) {
                    mipScratchB_[di + 0] = static_cast<uint8_t>(r / a);
                    mipScratchB_[di + 1] = static_cast<uint8_t>(g / a);
                    mipScratchB_[di + 2] = static_cast<uint8_t>(b / a);
                    mipScratchB_[di + 3] = (maxA >= 128) ? static_cast<uint8_t>(std::min<uint32_t>(255, (a / 4 + maxA) / 2))
                                                         : static_cast<uint8_t>(a / 4);
                }
            }
        }
        glTexSubImage3D(GL_TEXTURE_2D_ARRAY, level, 0, 0, localLayer, nextDim, nextDim, 1, GL_RGBA, GL_UNSIGNED_BYTE, mipScratchB_.data());
        std::swap(mipScratchA_, mipScratchB_);
        dim = nextDim;
    }
}

void TextureAtlas::buildGPUArray() {
    if (arrayTex_ != 0) {
        glDeleteTextures(1, &arrayTex_);
        arrayTex_ = 0;
    }
    if (arrayTex2_ != 0) {
        glDeleteTextures(1, &arrayTex2_);
        arrayTex2_ = 0;
    }

    GLint maxLayers = 2048;
    glGetIntegerv(GL_MAX_ARRAY_TEXTURE_LAYERS, &maxLayers);
    splitLayer_ = std::max(256, static_cast<int>(maxLayers));

    auto allocArray = [](GLuint& tex, int numLayers) {
        glGenTextures(1, &tex);
        glBindTexture(GL_TEXTURE_2D_ARRAY, tex);
        glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MAX_LEVEL, 3);
        glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MIN_FILTER, GL_NEAREST_MIPMAP_LINEAR);
        glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_S, GL_REPEAT);
        glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_T, GL_REPEAT);
        glTexImage3D(GL_TEXTURE_2D_ARRAY, 0, GL_RGBA8, TILE_SIZE, TILE_SIZE, numLayers, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        glTexImage3D(GL_TEXTURE_2D_ARRAY, 1, GL_RGBA8, 8, 8, numLayers, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        glTexImage3D(GL_TEXTURE_2D_ARRAY, 2, GL_RGBA8, 4, 4, numLayers, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        glTexImage3D(GL_TEXTURE_2D_ARRAY, 3, GL_RGBA8, 2, 2, numLayers, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    };

    int count = static_cast<int>(layers_.size());
    int count1 = std::max(1, std::min(count, splitLayer_));
    int count2 = std::max(1, count - splitLayer_);
    allocArray(arrayTex_, count1);
    allocArray(arrayTex2_, count2);

    int maxSupported = splitLayer_ * 2;
    if (count > maxSupported) {
        Logger::warn("TextureAtlas exceeded 2*GL_MAX_ARRAY_TEXTURE_LAYERS (" +
                     std::to_string(count) + " > " + std::to_string(maxSupported) + ")");
    }
    int uploadCount = std::min(count, maxSupported);
    for (int i = 0; i < uploadCount; ++i) {
        uploadLayerWithMipmaps(i, layers_[i].data());
    }

    built_ = true;
    Logger::info("TextureAtlas built with " + std::to_string(count) + " texture layers (" +
                 std::to_string(animations_.size()) + " animated, split@" + std::to_string(splitLayer_) + ")");
}

void TextureAtlas::tickAnimations() {
    if (!built_) return;
    animScratch_.resize(TILE_SIZE * TILE_SIZE * 4);

    for (auto& anim : animations_) {
        if (anim.frameOrder.empty()) continue;
        anim.subTick++;
        bool changed = false;

        if (anim.subTick >= anim.frametime) {
            anim.subTick = 0;
            anim.currentSeqPos = (anim.currentSeqPos + 1) % static_cast<int>(anim.frameOrder.size());
            changed = true;
        }

        if (anim.interpolate && anim.frametime > 1) {
            int f0 = anim.frameOrder[anim.currentSeqPos];
            int nextPos = (anim.currentSeqPos + 1) % static_cast<int>(anim.frameOrder.size());
            int f1 = anim.frameOrder[nextPos];
            float t = static_cast<float>(anim.subTick) / static_cast<float>(anim.frametime);
            const auto& p0 = anim.frames[f0];
            const auto& p1 = anim.frames[f1];
            for (size_t i = 0; i < animScratch_.size(); ++i) {
                animScratch_[i] = static_cast<uint8_t>(p0[i] * (1.0f - t) + p1[i] * t);
            }
            uploadLayerWithMipmaps(anim.layerIndex, animScratch_.data());
        } else if (changed) {
            int f = anim.frameOrder[anim.currentSeqPos];
            uploadLayerWithMipmaps(anim.layerIndex, anim.frames[f].data());
        }
    }
}

glm::vec3 TextureAtlas::sampleColormap(const ImageData& map, float temp, float humidity) const {
    if (!map.valid()) return glm::vec3(0.45f, 0.72f, 0.30f);
    temp = std::clamp(temp, 0.0f, 1.0f);
    humidity = std::clamp(humidity, 0.0f, 1.0f) * temp;
    int x = std::clamp(static_cast<int>((1.0f - temp) * static_cast<float>(map.width - 1)), 0, map.width - 1);
    int y = std::clamp(static_cast<int>((1.0f - humidity) * static_cast<float>(map.height - 1)), 0, map.height - 1);
    size_t idx = static_cast<size_t>((y * map.width + x) * 4);
    return glm::vec3(map.pixels[idx] / 255.0f, map.pixels[idx + 1] / 255.0f, map.pixels[idx + 2] / 255.0f);
}

glm::vec3 TextureAtlas::sampleGrassColor(float temp, float humidity) const {
    return sampleColormap(grassColormap_, temp, humidity);
}

glm::vec3 TextureAtlas::sampleFoliageColor(float temp, float humidity) const {
    return sampleColormap(foliageColormap_, temp, humidity);
}

glm::vec3 TextureAtlas::getLayerAverageColor(int layer) const {
    if (layer < 0 || layer >= static_cast<int>(avgColors_.size())) return glm::vec3(1.0f);
    return avgColors_[layer];
}

} // namespace mc
