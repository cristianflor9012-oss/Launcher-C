#pragma once

#include "assets/PngLoader.hpp"
#include "render/GLPlatform.hpp"
#include <cstdint>
#include <filesystem>
#include <glm/glm.hpp>
#include <string>
#include <unordered_map>
#include <vector>

namespace mc {

struct AnimatedLayer {
    int layerIndex = 0;
    int frametime = 1;
    bool interpolate = false;
    std::vector<int> frameOrder;             // indices into frames
    std::vector<std::vector<uint8_t>> frames; // each 16*16*4 RGBA8
    int currentSeqPos = 0;
    int subTick = 0;
};

class TextureAtlas {
public:
    static constexpr int TILE_SIZE = 16;

    TextureAtlas() = default;
    ~TextureAtlas() { destroy(); }

    TextureAtlas(const TextureAtlas&) = delete;
    TextureAtlas& operator=(const TextureAtlas&) = delete;

    void init(const std::filesystem::path& mcAssetsDir);
    void destroy();

    // Register a texture by resource name (e.g. "minecraft:block/stone" or "block/stone" or "item/diamond").
    // Returns layer index into GL_TEXTURE_2D_ARRAY.
    int registerTexture(const std::string& resourceName);
    int registerTextureRegion(const std::string& resourceName, int sx, int sy, int sw, int sh);
    int registerExternalPng(const std::string& key, const std::filesystem::path& pngPath);
    int registerProceduralTile(const std::string& key, uint8_t r, uint8_t g, uint8_t b, bool itemGemShape = false);
    int registerCenteredRegionTile(const std::string& key, const std::string& resourceName,
                                   int sx, int sy, int sw, int sh, int dstW, int dstH);

    // Uploads all registered textures to GPU GL_TEXTURE_2D_ARRAY.
    void buildGPUArray();

    // Advances animated textures (water, lava, fire, magma, sea lantern, prismarine, etc.)
    void tickAnimations();

    void bind(int unit = 0) const {
        glActiveTexture(GL_TEXTURE0 + unit);
        glBindTexture(GL_TEXTURE_2D_ARRAY, arrayTex_);
        glActiveTexture(GL_TEXTURE0 + unit + 1);
        glBindTexture(GL_TEXTURE_2D_ARRAY, arrayTex2_);
        glActiveTexture(GL_TEXTURE0 + unit);
    }

    GLuint textureId() const { return arrayTex_; }
    GLuint textureId2() const { return arrayTex2_; }
    int splitLayer() const { return splitLayer_; }
    int layerCount() const { return static_cast<int>(layers_.size()); }

    // Sample grass/foliage colormap (temperature 0..1, rainfall/humidity 0..1)
    glm::vec3 sampleGrassColor(float temp, float humidity) const;
    glm::vec3 sampleFoliageColor(float temp, float humidity) const;

    // Average color of a tile layer (useful for particles / map / fallback)
    glm::vec3 getLayerAverageColor(int layer) const;

    // Retrieve raw 16x16 pixels for GUI item thumbnail generation if needed
    const std::vector<uint8_t>& getLayerPixels(int layer) const { return layers_[layer]; }

private:
    std::filesystem::path assetsDir_;
    GLuint arrayTex_ = 0;
    GLuint arrayTex2_ = 0;
    int splitLayer_ = 2048;
    bool built_ = false;

    std::unordered_map<std::string, int> nameToLayer_;
    std::vector<std::vector<uint8_t>> layers_; // each 16*16*4
    std::vector<glm::vec3> avgColors_;
    std::vector<AnimatedLayer> animations_;
    std::vector<uint8_t> animScratch_;
    std::vector<uint8_t> mipScratchA_;
    std::vector<uint8_t> mipScratchB_;

    ImageData grassColormap_;
    ImageData foliageColormap_;

    static std::string normalizeResourceName(const std::string& name);
    static void downsampleTo16x16(const ImageData& src, int srcYOffset, int frameDim, std::vector<uint8_t>& out16);
    static glm::vec3 computeAverageColor(const std::vector<uint8_t>& rgba16);
    void uploadLayerWithMipmaps(int layer, const uint8_t* rgba16);
    glm::vec3 sampleColormap(const ImageData& map, float temp, float humidity) const;
};

} // namespace mc
