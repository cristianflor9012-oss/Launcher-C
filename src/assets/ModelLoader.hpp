#pragma once

#include "assets/TextureAtlas.hpp"
#include <array>
#include <filesystem>
#include <glm/glm.hpp>
#include <nlohmann/json.hpp>
#include <string>
#include <unordered_map>
#include <vector>

namespace mc {

enum class FaceDir : int8_t {
    None = -1,
    Down = 0,  // -Y
    Up = 1,    // +Y
    North = 2, // -Z
    South = 3, // +Z
    West = 4,  // -X
    East = 5   // +X
};

struct BakedQuad {
    std::array<glm::vec3, 4> pos{};
    std::array<glm::vec2, 4> uv{};
    glm::vec3 normal{0.0f, 1.0f, 0.0f};
    FaceDir cullFace = FaceDir::None;
    FaceDir shadeDir = FaceDir::Up;
    int textureLayer = 0;
    int tintIndex = -1; // -1 = untinted, 0 = grass/foliage/water tint
    bool shade = true;
};

struct BakedModel {
    std::vector<BakedQuad> quads;
    int particleLayer = 0;
    bool ambientOcclusion = true;
    bool isFullCube = false;
};

struct MultipartClause {
    // -1 = any, 0 = false/none, 1 = true/low, 2 = tall
    int8_t reqN = -1;
    int8_t reqS = -1;
    int8_t reqW = -1;
    int8_t reqE = -1;
    int8_t reqUp = -1;
    BakedModel model;

    bool matches(int8_t n, int8_t s, int8_t w, int8_t e, int8_t up) const {
        if (reqN >= 0 && reqN != n) return false;
        if (reqS >= 0 && reqS != s) return false;
        if (reqW >= 0 && reqW != w) return false;
        if (reqE >= 0 && reqE != e) return false;
        if (reqUp >= 0 && reqUp != up) return false;
        return true;
    }
};

struct MultipartBlockModels {
    std::vector<MultipartClause> clauses;
    bool isWall = false;
    bool valid() const { return !clauses.empty(); }
};

enum class ItemHeldStyle : uint8_t {
    Generated = 0,
    Handheld,
    Bow,
    Crossbow,
    Shield,
    Block
};

struct DisplayTransform {
    glm::vec3 rotation{0.0f};
    glm::vec3 translation{0.0f};
    glm::vec3 scale{1.0f};
    bool present = false;
};

struct ItemDisplayProfile {
    ItemHeldStyle style = ItemHeldStyle::Generated;
    DisplayTransform fpRight;
    DisplayTransform fpLeft;
    DisplayTransform tpRight;
    DisplayTransform tpLeft;
    DisplayTransform gui;
    DisplayTransform ground;
    DisplayTransform head;
};

class ModelLoader {
public:
    void init(const std::filesystem::path& mcAssetsDir, TextureAtlas* atlas);

    // Load a model directly by model path (e.g. "minecraft:block/grass_block" or "block/oak_slab")
    // with optional blockstate rotations (rotX, rotY in degrees: 0, 90, 180, 270).
    BakedModel loadModel(const std::string& modelName, int rotX = 0, int rotY = 0, bool uvLock = false);

    // Load from blockstates/<blockName>.json selecting a specific variant key (e.g. "", "snowy=false", "type=top").
    // If variantKey isn't found exactly, falls back gracefully to first variant or multipart default.
    BakedModel loadBlockStateVariant(const std::string& blockName, const std::string& variantKey = "");

    // Load multipart parts (post + directional arms) for fences, walls, bars, glass panes
    bool loadMultipartParts(const std::string& blockName, MultipartBlockModels& out);

    // Get block GUI display transform (defaulting to block/block [30,225,0])
    DisplayTransform getBlockGuiTransform(const std::string& blockName) const;

    const std::filesystem::path& assetsDir() const { return assetsDir_; }
    int extractModelTextureLayer(const std::string& modelName);
    int extractItemJsonTextureLayer(const std::string& itemId);
    ItemDisplayProfile getItemDisplayProfile(const std::string& itemId) const;

private:
    struct RawFace {
        bool present = false;
        std::array<float, 4> uv{0, 0, 16, 16};
        bool hasExplicitUV = false;
        std::string texture;
        FaceDir cullFace = FaceDir::None;
        int rotation = 0;
        int tintIndex = -1;
    };

    struct RawElement {
        glm::vec3 from{0.0f};
        glm::vec3 to{16.0f};
        bool hasRotation = false;
        glm::vec3 rotOrigin{8.0f};
        char rotAxis = 'y';
        float rotAngle = 0.0f;
        bool rotRescale = false;
        bool shade = true;
        std::array<RawFace, 6> faces{};
    };

    struct RawModel {
        bool ambientOcclusion = true;
        std::unordered_map<std::string, std::string> textures;
        std::vector<RawElement> elements;
        bool hasElements = false;
    };

    std::filesystem::path assetsDir_;
    TextureAtlas* atlas_ = nullptr;
    mutable std::unordered_map<std::string, nlohmann::json> rawModelJsonCache_;
    mutable std::unordered_map<std::string, nlohmann::json> blockStateJsonCache_;
    mutable std::unordered_map<std::string, ItemDisplayProfile> displayProfileCache_;

    static std::string normalizeModelName(const std::string& name);
    static FaceDir parseFaceDir(const std::string& s);
    static FaceDir rotateFaceDir(FaceDir d, int rotX, int rotY);
    static glm::vec3 rotatePointX(glm::vec3 p, int deg);
    static glm::vec3 rotatePointY(glm::vec3 p, int deg);

    const nlohmann::json* readModelJson(const std::string& modelName) const;
    const nlohmann::json* readBlockStateJson(const std::string& blockName) const;
    RawModel resolveModelChain(const std::string& modelName, int depth = 0) const;
    std::string resolveTextureRef(const std::string& ref, const std::unordered_map<std::string, std::string>& texMap, int depth = 0) const;
};

} // namespace mc
