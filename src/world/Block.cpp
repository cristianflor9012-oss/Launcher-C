#include "world/Block.hpp"
#include "core/Logger.hpp"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <unordered_set>

namespace mc {

namespace {
BakedModel makeCubeModel(int layer, int tintIndex = -1) {
    BakedModel m;
    m.ambientOcclusion = true;
    m.isFullCube = true;
    m.particleLayer = layer;
    const FaceDir dirs[6] = {FaceDir::Down, FaceDir::Up, FaceDir::North, FaceDir::South, FaceDir::West, FaceDir::East};
    const glm::vec3 norms[6] = {{0,-1,0}, {0,1,0}, {0,0,-1}, {0,0,1}, {-1,0,0}, {1,0,0}};
    const std::array<glm::vec3, 4> corners[6] = {
        {glm::vec3(0,0,1), glm::vec3(0,0,0), glm::vec3(1,0,0), glm::vec3(1,0,1)},
        {glm::vec3(0,1,0), glm::vec3(0,1,1), glm::vec3(1,1,1), glm::vec3(1,1,0)},
        {glm::vec3(1,1,0), glm::vec3(1,0,0), glm::vec3(0,0,0), glm::vec3(0,1,0)},
        {glm::vec3(0,1,1), glm::vec3(0,0,1), glm::vec3(1,0,1), glm::vec3(1,1,1)},
        {glm::vec3(0,1,0), glm::vec3(0,0,0), glm::vec3(0,0,1), glm::vec3(0,1,1)},
        {glm::vec3(1,1,1), glm::vec3(1,0,1), glm::vec3(1,0,0), glm::vec3(1,1,0)},
    };
    const std::array<glm::vec2, 4> uvs = {glm::vec2(0,0), glm::vec2(0,1), glm::vec2(1,1), glm::vec2(1,0)};
    for (int i = 0; i < 6; ++i) {
        BakedQuad q;
        q.pos = corners[i];
        q.uv = uvs;
        q.normal = norms[i];
        q.cullFace = dirs[i];
        q.shadeDir = dirs[i];
        q.textureLayer = layer;
        q.tintIndex = tintIndex;
        m.quads.push_back(q);
    }
    return m;
}

BakedModel makeBoxModel(const glm::vec3& mn, const glm::vec3& mx, int lTop, int lFront, int lSide, int facingIdx) {
    BakedModel m;
    m.ambientOcclusion = true;
    m.isFullCube = false;
    m.particleLayer = lSide;
    const glm::vec3 norms[6] = {{0,-1,0}, {0,1,0}, {0,0,-1}, {0,0,1}, {-1,0,0}, {1,0,0}};
    const std::array<glm::vec3, 4> corners[6] = {
        {glm::vec3(mn.x,mn.y,mx.z), glm::vec3(mn.x,mn.y,mn.z), glm::vec3(mx.x,mn.y,mn.z), glm::vec3(mx.x,mn.y,mx.z)},
        {glm::vec3(mn.x,mx.y,mn.z), glm::vec3(mn.x,mx.y,mx.z), glm::vec3(mx.x,mx.y,mx.z), glm::vec3(mx.x,mx.y,mn.z)},
        {glm::vec3(mx.x,mx.y,mn.z), glm::vec3(mx.x,mn.y,mn.z), glm::vec3(mn.x,mn.y,mn.z), glm::vec3(mn.x,mx.y,mn.z)},
        {glm::vec3(mn.x,mx.y,mx.z), glm::vec3(mn.x,mn.y,mx.z), glm::vec3(mx.x,mn.y,mx.z), glm::vec3(mx.x,mx.y,mx.z)},
        {glm::vec3(mn.x,mx.y,mn.z), glm::vec3(mn.x,mn.y,mn.z), glm::vec3(mn.x,mn.y,mx.z), glm::vec3(mn.x,mx.y,mx.z)},
        {glm::vec3(mx.x,mx.y,mx.z), glm::vec3(mx.x,mn.y,mx.z), glm::vec3(mx.x,mn.y,mn.z), glm::vec3(mx.x,mx.y,mn.z)},
    };
    const std::array<glm::vec2, 4> uvs = {glm::vec2(0,0), glm::vec2(0,1), glm::vec2(1,1), glm::vec2(1,0)};
    int frontFace = (facingIdx == 0) ? 2 : (facingIdx == 1) ? 3 : (facingIdx == 2) ? 4 : 5;
    for (int i = 0; i < 6; ++i) {
        BakedQuad q;
        q.pos = corners[i];
        q.uv = uvs;
        q.normal = norms[i];
        q.shadeDir = static_cast<FaceDir>(i);
        q.textureLayer = (i == 0 || i == 1) ? lTop : (i == frontFace ? lFront : lSide);
        m.quads.push_back(q);
    }
    return m;
}

BakedModel makeChestModel(TextureAtlas& atlas, const std::string& texSheet, int facingIdx) {
    // Mojang 1.15+ 64x64 entity/chest/*.png UV layout:
    //   Lid: top (28,0,14,14), bottom (14,0,14,14), front (42,14,14,5), back (14,14,14,5), sides (0,14,14,5)
    //   Base: top (28,19,14,14), bottom (14,19,14,14), front (42,33,14,10), back (14,33,14,10), sides (0,33,14,10)
    //   Latch (2x4x1): front (1,1,2,4), side (0,1,1,4), top (1,0,2,1)
    int lLidTop    = atlas.registerTextureRegion(texSheet, 28,  0, 14, 14);
    int lLidBot    = atlas.registerTextureRegion(texSheet, 14,  0, 14, 14);
    int lLidFront  = atlas.registerTextureRegion(texSheet, 42, 14, 14,  5);
    int lLidSide   = atlas.registerTextureRegion(texSheet,  0, 14, 14,  5);
    int lLidBack   = atlas.registerTextureRegion(texSheet, 14, 14, 14,  5);

    int lBaseTop   = atlas.registerTextureRegion(texSheet, 28, 19, 14, 14);
    int lBaseBot   = atlas.registerTextureRegion(texSheet, 14, 19, 14, 14);
    int lBaseFront = atlas.registerTextureRegion(texSheet, 42, 33, 14, 10);
    int lBaseSide  = atlas.registerTextureRegion(texSheet,  0, 33, 14, 10);
    int lBaseBack  = atlas.registerTextureRegion(texSheet, 14, 33, 14, 10);

    int lLatchFront = atlas.registerTextureRegion(texSheet, 1, 1, 2, 4);
    int lLatchSide  = atlas.registerTextureRegion(texSheet, 0, 1, 1, 4);
    int lLatchTop   = atlas.registerTextureRegion(texSheet, 1, 0, 2, 1);

    BakedModel m;
    m.ambientOcclusion = true;
    m.isFullCube = false;
    m.particleLayer = lBaseSide;

    const glm::vec3 norms[6] = {{0,-1,0}, {0,1,0}, {0,0,-1}, {0,0,1}, {-1,0,0}, {1,0,0}};
    const std::array<glm::vec2, 4> uvs = {glm::vec2(0,0), glm::vec2(0,1), glm::vec2(1,1), glm::vec2(1,0)};
    int frontFace = (facingIdx == 0) ? 2 : (facingIdx == 1) ? 3 : (facingIdx == 2) ? 4 : 5;
    int backFace  = (facingIdx == 0) ? 3 : (facingIdx == 1) ? 2 : (facingIdx == 2) ? 5 : 4;

    auto addBox = [&](const glm::vec3& mn, const glm::vec3& mx, int tBot, int tTop, int tFront, int tBack, int tSide) {
        const std::array<glm::vec3, 4> corners[6] = {
            {glm::vec3(mn.x,mn.y,mx.z), glm::vec3(mn.x,mn.y,mn.z), glm::vec3(mx.x,mn.y,mn.z), glm::vec3(mx.x,mn.y,mx.z)},
            {glm::vec3(mn.x,mx.y,mn.z), glm::vec3(mn.x,mx.y,mx.z), glm::vec3(mx.x,mx.y,mx.z), glm::vec3(mx.x,mx.y,mn.z)},
            {glm::vec3(mx.x,mx.y,mn.z), glm::vec3(mx.x,mn.y,mn.z), glm::vec3(mn.x,mn.y,mn.z), glm::vec3(mn.x,mx.y,mn.z)},
            {glm::vec3(mn.x,mx.y,mx.z), glm::vec3(mn.x,mn.y,mx.z), glm::vec3(mx.x,mn.y,mx.z), glm::vec3(mx.x,mx.y,mx.z)},
            {glm::vec3(mn.x,mx.y,mn.z), glm::vec3(mn.x,mn.y,mn.z), glm::vec3(mn.x,mn.y,mx.z), glm::vec3(mn.x,mx.y,mx.z)},
            {glm::vec3(mx.x,mx.y,mx.z), glm::vec3(mx.x,mn.y,mx.z), glm::vec3(mx.x,mn.y,mn.z), glm::vec3(mx.x,mx.y,mn.z)},
        };
        for (int i = 0; i < 6; ++i) {
            BakedQuad q;
            q.pos = corners[i];
            q.uv = uvs;
            q.normal = norms[i];
            q.shadeDir = static_cast<FaceDir>(i);
            q.textureLayer = (i == 0) ? tBot : (i == 1) ? tTop : (i == frontFace) ? tFront : (i == backFace) ? tBack : tSide;
            m.quads.push_back(q);
        }
    };

    // Base: y = 0..9/16 (0.0..0.5625), Lid: y = 9/16..14/16 (0.5625..0.875) -> no coplanar Z-fighting
    addBox({0.0625f, 0.0f,    0.0625f}, {0.9375f, 0.5625f, 0.9375f}, lBaseBot, lBaseTop, lBaseFront, lBaseBack, lBaseSide);
    addBox({0.0625f, 0.5625f, 0.0625f}, {0.9375f, 0.875f,  0.9375f}, lLidBot,  lLidTop,  lLidFront,  lLidBack,  lLidSide);

    // Protruding front latch (2x4x1 px)
    glm::vec3 lMin, lMax;
    if (facingIdx == 0) {
        lMin = {0.4375f, 0.4375f, 0.0f};
        lMax = {0.5625f, 0.6875f, 0.0625f};
    } else if (facingIdx == 1) {
        lMin = {0.4375f, 0.4375f, 0.9375f};
        lMax = {0.5625f, 0.6875f, 1.0f};
    } else if (facingIdx == 2) {
        lMin = {0.0f,    0.4375f, 0.4375f};
        lMax = {0.0625f, 0.6875f, 0.5625f};
    } else {
        lMin = {0.9375f, 0.4375f, 0.4375f};
        lMax = {1.0f,    0.6875f, 0.5625f};
    }
    addBox(lMin, lMax, lLatchTop, lLatchTop, lLatchFront, lLatchFront, lLatchSide);
    return m;
}

BakedModel makeShulkerModel(TextureAtlas& atlas, const std::string& texSheet) {
    int lLidTop   = atlas.registerTextureRegion(texSheet, 16,  0, 16, 16);
    int lLidBot   = atlas.registerTextureRegion(texSheet, 32,  0, 16, 16);
    int lLidSide  = atlas.registerTextureRegion(texSheet,  0, 16, 16, 12);
    int lBaseTop  = atlas.registerTextureRegion(texSheet, 16, 28, 16, 16);
    int lBaseBot  = atlas.registerTextureRegion(texSheet, 32, 28, 16, 16);
    int lBaseSide = atlas.registerTextureRegion(texSheet,  0, 44, 16,  8);

    BakedModel m;
    m.ambientOcclusion = true;
    m.isFullCube = true;
    m.particleLayer = lLidSide ? lLidSide : lLidTop;

    const FaceDir dirs[6] = {FaceDir::Down, FaceDir::Up, FaceDir::North, FaceDir::South, FaceDir::West, FaceDir::East};
    const glm::vec3 norms[6] = {{0,-1,0}, {0,1,0}, {0,0,-1}, {0,0,1}, {-1,0,0}, {1,0,0}};
    const std::array<glm::vec2, 4> uvs = {glm::vec2(0,0), glm::vec2(0,1), glm::vec2(1,1), glm::vec2(1,0)};

    auto addBox = [&](const glm::vec3& mn, const glm::vec3& mx, int tBot, int tTop, int tSide, bool cullOuter) {
        const std::array<glm::vec3, 4> corners[6] = {
            {glm::vec3(mn.x,mn.y,mx.z), glm::vec3(mn.x,mn.y,mn.z), glm::vec3(mx.x,mn.y,mn.z), glm::vec3(mx.x,mn.y,mx.z)},
            {glm::vec3(mn.x,mx.y,mn.z), glm::vec3(mn.x,mx.y,mx.z), glm::vec3(mx.x,mx.y,mx.z), glm::vec3(mx.x,mx.y,mn.z)},
            {glm::vec3(mx.x,mx.y,mn.z), glm::vec3(mx.x,mn.y,mn.z), glm::vec3(mn.x,mn.y,mn.z), glm::vec3(mn.x,mx.y,mn.z)},
            {glm::vec3(mn.x,mx.y,mx.z), glm::vec3(mn.x,mn.y,mx.z), glm::vec3(mx.x,mn.y,mx.z), glm::vec3(mx.x,mx.y,mx.z)},
            {glm::vec3(mn.x,mx.y,mn.z), glm::vec3(mn.x,mn.y,mn.z), glm::vec3(mn.x,mn.y,mx.z), glm::vec3(mn.x,mx.y,mx.z)},
            {glm::vec3(mx.x,mx.y,mx.z), glm::vec3(mx.x,mn.y,mx.z), glm::vec3(mx.x,mn.y,mn.z), glm::vec3(mx.x,mx.y,mn.z)},
        };
        for (int i = 0; i < 6; ++i) {
            BakedQuad q;
            q.pos = corners[i];
            q.uv = uvs;
            q.normal = norms[i];
            q.cullFace = cullOuter ? dirs[i] : FaceDir::None;
            q.shadeDir = dirs[i];
            q.textureLayer = (i == 0) ? tBot : ((i == 1) ? tTop : tSide);
            m.quads.push_back(q);
        }
    };

    addBox({0.0f, 0.0f, 0.0f}, {1.0f, 0.5f, 1.0f}, lBaseBot, lBaseTop, lBaseSide, true);
    addBox({0.0f, 0.25f, 0.0f}, {1.0f, 1.0f, 1.0f}, lLidBot, lLidTop, lLidSide, true);
    return m;
}

BakedModel makeSkullModel(TextureAtlas& atlas, const std::string& texSheet) {
    int lTop   = atlas.registerTextureRegion(texSheet,  8, 0, 8, 8);
    int lBot   = atlas.registerTextureRegion(texSheet, 16, 0, 8, 8);
    int lRight = atlas.registerTextureRegion(texSheet,  0, 8, 8, 8);
    int lFront = atlas.registerTextureRegion(texSheet,  8, 8, 8, 8);
    int lLeft  = atlas.registerTextureRegion(texSheet, 16, 8, 8, 8);
    int lBack  = atlas.registerTextureRegion(texSheet, 24, 8, 8, 8);

    BakedModel m;
    m.ambientOcclusion = true;
    m.isFullCube = false;
    m.particleLayer = lFront;
    const glm::vec3 mn(0.25f, 0.0f, 0.25f);
    const glm::vec3 mx(0.75f, 0.5f, 0.75f);
    const glm::vec3 norms[6] = {{0,-1,0}, {0,1,0}, {0,0,-1}, {0,0,1}, {-1,0,0}, {1,0,0}};
    const std::array<glm::vec3, 4> corners[6] = {
        {glm::vec3(mn.x,mn.y,mx.z), glm::vec3(mn.x,mn.y,mn.z), glm::vec3(mx.x,mn.y,mn.z), glm::vec3(mx.x,mn.y,mx.z)},
        {glm::vec3(mn.x,mx.y,mn.z), glm::vec3(mn.x,mx.y,mx.z), glm::vec3(mx.x,mx.y,mx.z), glm::vec3(mx.x,mx.y,mn.z)},
        {glm::vec3(mx.x,mx.y,mn.z), glm::vec3(mx.x,mn.y,mn.z), glm::vec3(mn.x,mn.y,mn.z), glm::vec3(mn.x,mx.y,mn.z)},
        {glm::vec3(mn.x,mx.y,mx.z), glm::vec3(mn.x,mn.y,mx.z), glm::vec3(mx.x,mn.y,mx.z), glm::vec3(mx.x,mx.y,mx.z)},
        {glm::vec3(mn.x,mx.y,mn.z), glm::vec3(mn.x,mn.y,mn.z), glm::vec3(mn.x,mn.y,mx.z), glm::vec3(mn.x,mx.y,mx.z)},
        {glm::vec3(mx.x,mx.y,mx.z), glm::vec3(mx.x,mn.y,mx.z), glm::vec3(mx.x,mn.y,mn.z), glm::vec3(mx.x,mx.y,mn.z)},
    };
    const std::array<glm::vec2, 4> uvs = {glm::vec2(0,0), glm::vec2(0,1), glm::vec2(1,1), glm::vec2(1,0)};
    const int layers[6] = {lBot, lTop, lBack, lFront, lRight, lLeft};
    for (int i = 0; i < 6; ++i) {
        BakedQuad q;
        q.pos = corners[i];
        q.uv = uvs;
        q.normal = norms[i];
        q.shadeDir = static_cast<FaceDir>(i);
        q.textureLayer = layers[i] ? layers[i] : lFront;
        m.quads.push_back(q);
    }
    return m;
}
} // namespace

void BlockRegistry::init(TextureAtlas& atlas, ModelLoader& models) {
    blocks_.assign(Blocks::Count, BlockDef{});
    nameToBlock_.clear();
    items_.clear();
    orderedItems_.clear();
    extraModels_.clear();
    multipartModels_.clear();

    for (int i = 0; i < 10; ++i) {
        destroyStages_[i] = atlas.registerTexture("block/destroy_stage_" + std::to_string(i));
    }
    for (int i = 0; i < 16; ++i) {
        explosionStages_[i] = atlas.registerTexture("particle/explosion_" + std::to_string(i));
    }
    bowPullLayers_[0] = atlas.registerTexture("item/bow_pulling_0");
    bowPullLayers_[1] = atlas.registerTexture("item/bow_pulling_1");
    bowPullLayers_[2] = atlas.registerTexture("item/bow_pulling_2");
    particleFlame_ = atlas.registerTexture("particle/flame");
    particleSmoke_ = atlas.registerTexture("particle/big_smoke_0");
    particleCrit_ = atlas.registerTexture("particle/critical_hit");
    particleBubble_ = atlas.registerTexture("particle/bubble");
    particlePortal_ = atlas.registerTexture("particle/effect_0");
    particleHeart_ = atlas.registerTexture("particle/heart");
    particleHappy_ = atlas.registerTexture("particle/glitter_5");
    particleSplash_ = atlas.registerTexture("particle/splash_1");
    particleNote_ = atlas.registerTexture("particle/note");

    registerAllBlocks(atlas, models);
    registerExtraMojangBlocks(atlas, models);

    // Unified post-pass: attach exact Minecraft shapes, dynamic stair/door/trapdoor/gate/bed/lantern models, and multipart rules
    auto endsWith = [](const std::string& s, const std::string& suf) {
        return s.size() >= suf.size() && s.compare(s.size() - suf.size(), suf.size(), suf) == 0;
    };
    static const char* kDirs[4] = {"north", "south", "west", "east"};
    static const char* kStairShapes[5] = {"straight", "inner_left", "inner_right", "outer_left", "outer_right"};

    for (BlockID id = 1; id < static_cast<BlockID>(blocks_.size()); ++id) {
        BlockDef& b = blocks_[id];
        if (b.name.empty()) continue;
        b.guiDisplay = models.getBlockGuiTransform(b.name);

        if (b.layer == RenderLayer::Fluid || b.name == "fire" || b.name == "soul_fire" ||
            b.name == "nether_portal" || b.name == "end_portal" || b.name == "end_gateway") {
            b.shapeKind = BlockShapeKind::None;
            continue;
        }

        if (endsWith(b.name, "_stairs")) {
            b.shapeKind = BlockShapeKind::Stairs;
            b.placement = PlacementType::Facing4;
            std::vector<BakedModel> pool;
            pool.reserve(40);
            for (int half = 0; half < 2; ++half) {
                const char* hStr = (half == 0) ? "bottom" : "top";
                for (int d = 0; d < 4; ++d) {
                    for (int sh = 0; sh < 5; ++sh) {
                        std::string vk = std::string("facing=") + kDirs[d] + ",half=" + hStr + ",shape=" + kStairShapes[sh];
                        BakedModel m = models.loadBlockStateVariant(b.name, vk);
                        if (m.quads.empty()) m = b.variantModels[0];
                        pool.push_back(std::move(m));
                    }
                }
            }
            b.extraPoolIdx = static_cast<int>(extraModels_.size());
            b.extraCount = static_cast<int>(pool.size());
            extraModels_.push_back(std::move(pool));
        } else if (endsWith(b.name, "_slab")) {
            b.shapeKind = BlockShapeKind::Slab;
            b.placement = PlacementType::Slab;
        } else if (endsWith(b.name, "_door")) {
            b.shapeKind = BlockShapeKind::Door;
            b.placement = PlacementType::Door;
            std::vector<BakedModel> pool;
            pool.reserve(16);
            for (int open = 0; open < 2; ++open) {
                const char* oStr = (open == 0) ? "false" : "true";
                for (int half = 0; half < 2; ++half) {
                    const char* hStr = (half == 0) ? "lower" : "upper";
                    for (int d = 0; d < 4; ++d) {
                        std::string vk = std::string("facing=") + kDirs[d] + ",half=" + hStr + ",hinge=left,open=" + oStr;
                        BakedModel m = models.loadBlockStateVariant(b.name, vk);
                        if (m.quads.empty()) m = b.variantModels[half * 4 + d];
                        pool.push_back(std::move(m));
                    }
                }
            }
            b.extraPoolIdx = static_cast<int>(extraModels_.size());
            b.extraCount = static_cast<int>(pool.size());
            extraModels_.push_back(std::move(pool));
        } else if (endsWith(b.name, "_trapdoor")) {
            b.shapeKind = BlockShapeKind::Trapdoor;
            b.placement = PlacementType::Trapdoor;
            std::vector<BakedModel> pool;
            pool.reserve(16);
            for (int open = 0; open < 2; ++open) {
                const char* oStr = (open == 0) ? "false" : "true";
                for (int half = 0; half < 2; ++half) {
                    const char* hStr = (half == 0) ? "bottom" : "top";
                    for (int d = 0; d < 4; ++d) {
                        std::string vk = std::string("facing=") + kDirs[d] + ",half=" + hStr + ",open=" + oStr;
                        BakedModel m = models.loadBlockStateVariant(b.name, vk);
                        if (m.quads.empty()) m = b.variantModels[0];
                        pool.push_back(std::move(m));
                    }
                }
            }
            b.extraPoolIdx = static_cast<int>(extraModels_.size());
            b.extraCount = static_cast<int>(pool.size());
            extraModels_.push_back(std::move(pool));
        } else if (endsWith(b.name, "_fence_gate")) {
            b.shapeKind = BlockShapeKind::FenceGate;
            b.placement = PlacementType::FenceGate;
            std::vector<BakedModel> pool;
            pool.reserve(8);
            for (int open = 0; open < 2; ++open) {
                const char* oStr = (open == 0) ? "false" : "true";
                for (int d = 0; d < 4; ++d) {
                    std::string vk = std::string("facing=") + kDirs[d] + ",in_wall=false,open=" + oStr;
                    BakedModel m = models.loadBlockStateVariant(b.name, vk);
                    if (m.quads.empty()) m = b.variantModels[0];
                    pool.push_back(std::move(m));
                }
            }
            b.extraPoolIdx = static_cast<int>(extraModels_.size());
            b.extraCount = static_cast<int>(pool.size());
            extraModels_.push_back(std::move(pool));
        } else if (endsWith(b.name, "_fence")) {
            b.shapeKind = BlockShapeKind::Fence;
            MultipartBlockModels mp;
            if (models.loadMultipartParts(b.name, mp)) {
                b.multipartIdx = static_cast<int>(multipartModels_.size());
                multipartModels_.push_back(std::move(mp));
            }
        } else if (endsWith(b.name, "_wall")) {
            b.shapeKind = BlockShapeKind::Wall;
            MultipartBlockModels mp;
            if (models.loadMultipartParts(b.name, mp)) {
                b.multipartIdx = static_cast<int>(multipartModels_.size());
                multipartModels_.push_back(std::move(mp));
            }
        } else if (b.name == "iron_bars" || b.name == "copper_bars" || endsWith(b.name, "_pane") ||
                   b.name.find("copper_bars") != std::string::npos) {
            b.shapeKind = BlockShapeKind::Pane;
            MultipartBlockModels mp;
            if (models.loadMultipartParts(b.name, mp)) {
                b.multipartIdx = static_cast<int>(multipartModels_.size());
                multipartModels_.push_back(std::move(mp));
            }
        } else if (endsWith(b.name, "_bed")) {
            b.shapeKind = BlockShapeKind::Bed;
            b.placement = PlacementType::Bed;
            b.solid = true;
            b.variantCount = 8;
            for (int d = 0; d < 4; ++d) {
                b.variantModels[d] = models.loadBlockStateVariant(b.name, std::string("facing=") + kDirs[d] + ",part=foot");
                b.variantModels[4 + d] = models.loadBlockStateVariant(b.name, std::string("facing=") + kDirs[d] + ",part=head");
            }
        } else if (b.name == "lantern" || b.name == "soul_lantern" || endsWith(b.name, "_lantern")) {
            b.shapeKind = BlockShapeKind::Lantern;
            b.placement = PlacementType::Lantern;
            b.variantCount = 2;
            b.variantModels[0] = models.loadBlockStateVariant(b.name, "hanging=false");
            b.variantModels[1] = models.loadBlockStateVariant(b.name, "hanging=true");
            if (b.variantModels[1].quads.empty()) b.variantModels[1] = b.variantModels[0];
        } else if (b.name == "torch" || b.name == "soul_torch" || b.name == "redstone_torch" || b.name == "copper_torch") {
            b.shapeKind = BlockShapeKind::Torch;
        } else if (endsWith(b.name, "_wall_torch")) {
            b.shapeKind = BlockShapeKind::WallTorch;
            b.placement = PlacementType::Facing4;
        } else if (b.name == "chest" || b.name == "trapped_chest" || b.name == "ender_chest" || endsWith(b.name, "copper_chest")) {
            b.shapeKind = BlockShapeKind::Chest;
        } else if (endsWith(b.name, "_carpet") || b.name == "moss_carpet" || b.name == "pale_moss_carpet") {
            b.shapeKind = BlockShapeKind::Carpet;
            b.solid = true;
        } else if (b.name == "lily_pad") {
            b.shapeKind = BlockShapeKind::LilyPad;
            b.solid = true;
        } else if (b.name == "snow") {
            b.shapeKind = BlockShapeKind::SnowLayer;
        } else if (b.name == "dirt_path" || b.name == "farmland") {
            b.shapeKind = BlockShapeKind::DirtPath;
        } else if (b.name == "soul_sand") {
            b.shapeKind = BlockShapeKind::SoulSand;
        } else if (b.name == "cactus") {
            b.shapeKind = BlockShapeKind::Cactus;
        } else if (b.name == "end_portal_frame") {
            b.shapeKind = BlockShapeKind::EndPortalFrame;
        } else if (b.name == "enchanting_table") {
            b.shapeKind = BlockShapeKind::EnchantingTable;
        } else if (b.name == "anvil" || b.name == "chipped_anvil" || b.name == "damaged_anvil") {
            b.shapeKind = BlockShapeKind::Anvil;
        } else if (endsWith(b.name, "cauldron")) {
            b.shapeKind = BlockShapeKind::Cauldron;
        } else if (b.name == "ladder") {
            b.shapeKind = BlockShapeKind::Ladder;
        } else if (b.name == "decorated_pot") {
            b.shapeKind = BlockShapeKind::DecoratedPot;
        } else if (endsWith(b.name, "_head") || endsWith(b.name, "_skull") || endsWith(b.name, "_wall_head") || endsWith(b.name, "_wall_skull")) {
            b.shapeKind = BlockShapeKind::Skull;
        } else if (b.name == "rail" || endsWith(b.name, "_rail") || endsWith(b.name, "_pressure_plate") ||
                   b.name == "repeater" || b.name == "comparator" || b.name == "redstone_wire") {
            b.shapeKind = BlockShapeKind::FlatThin;
        } else if (!b.solid) {
            b.shapeKind = BlockShapeKind::CrossPlant;
        } else {
            b.shapeKind = BlockShapeKind::FullCube;
        }

        b.waterloggable =
            (b.shapeKind == BlockShapeKind::Stairs || b.shapeKind == BlockShapeKind::Slab ||
             b.shapeKind == BlockShapeKind::Fence || b.shapeKind == BlockShapeKind::Wall ||
             b.shapeKind == BlockShapeKind::Door || b.shapeKind == BlockShapeKind::Trapdoor ||
             b.shapeKind == BlockShapeKind::FenceGate || b.shapeKind == BlockShapeKind::Pane ||
             b.shapeKind == BlockShapeKind::Lantern || b.shapeKind == BlockShapeKind::Ladder ||
             b.shapeKind == BlockShapeKind::Chest || b.shapeKind == BlockShapeKind::DecoratedPot ||
             b.shapeKind == BlockShapeKind::Skull ||
             b.name == "campfire" || b.name == "soul_campfire" || b.name == "conduit" ||
             b.name == "sea_pickle" || b.name == "scaffolding" || b.name == "amethyst_cluster" ||
             b.name == "end_rod" || b.name == "lightning_rod" || b.name == "heavy_core" ||
             b.name == "iron_chain" || endsWith(b.name, "_chain") ||
             b.name == "seagrass" || b.name == "tall_seagrass" || b.name == "kelp" ||
             b.name == "kelp_plant" || b.name == "pointed_dripstone" || b.name == "glow_lichen");
    }

    registerAllItems(atlas, models);

    Logger::info("BlockRegistry initialized: " + std::to_string(blocks_.size()) + " blocks, " +
                 std::to_string(orderedItems_.size()) + " items");
}

void BlockRegistry::registerAllBlocks(TextureAtlas& atlas, ModelLoader& models) {
    auto reg = [&](BlockID id, const std::string& name, const std::string& sound,
                   RenderLayer layer, float hardness, ToolType tool,
                   bool solid, bool opaque, TintType tint = TintType::None,
                   PlacementType place = PlacementType::Normal,
                   const std::string& varKey = "") -> BlockDef& {
        BlockDef& b = blocks_[id];
        b.id = id;
        b.name = name;
        b.langKey = "block.minecraft." + name;
        b.soundGroup = sound;
        b.layer = layer;
        b.hardness = hardness;
        b.resistance = hardness * 3.0f;
        b.preferredTool = tool;
        b.solid = solid;
        b.opaque = opaque;
        b.tint = tint;
        b.placement = place;
        b.lightFilter = opaque ? 15 : 0;
        b.dropItem = name;
        b.dropCount = 1;
        nameToBlock_[name] = id;

        if (id != Blocks::Air) {
            if (place == PlacementType::Axis) {
                b.variantCount = 3;
                b.variantModels[0] = models.loadBlockStateVariant(name, "axis=y");
                b.variantModels[1] = models.loadBlockStateVariant(name, "axis=x");
                b.variantModels[2] = models.loadBlockStateVariant(name, "axis=z");
            } else if (place == PlacementType::Slab) {
                b.variantCount = 3;
                b.variantModels[0] = models.loadBlockStateVariant(name, "type=bottom");
                b.variantModels[1] = models.loadBlockStateVariant(name, "type=top");
                b.variantModels[2] = models.loadBlockStateVariant(name, "type=double");
            } else if (place == PlacementType::Door) {
                b.variantCount = 8;
                const char* dirs[4] = {"north", "south", "west", "east"};
                for (int d = 0; d < 4; ++d) {
                    b.variantModels[d] = models.loadBlockStateVariant(name, std::string("facing=") + dirs[d] + ",half=lower,open=false");
                    b.variantModels[4 + d] = models.loadBlockStateVariant(name, std::string("facing=") + dirs[d] + ",half=upper,open=false");
                }
            } else if (place == PlacementType::Facing4) {
                if (name.find("stairs") != std::string::npos) {
                    b.variantCount = 8;
                    const char* dirs[4] = {"north", "south", "west", "east"};
                    for (int d = 0; d < 4; ++d) {
                        b.variantModels[d] = models.loadBlockStateVariant(name, std::string("facing=") + dirs[d] + ",half=bottom,shape=straight");
                        b.variantModels[4 + d] = models.loadBlockStateVariant(name, std::string("facing=") + dirs[d] + ",half=top,shape=straight");
                    }
                } else {
                    b.variantCount = 4;
                    b.variantModels[0] = models.loadBlockStateVariant(name, "facing=north");
                    b.variantModels[1] = models.loadBlockStateVariant(name, "facing=south");
                    b.variantModels[2] = models.loadBlockStateVariant(name, "facing=west");
                    b.variantModels[3] = models.loadBlockStateVariant(name, "facing=east");
                }
            } else {
                b.variantCount = 1;
                b.variantModels[0] = models.loadBlockStateVariant(name, varKey);
            }
            b.iconTexLayer = b.variantModels[0].particleLayer;
        }
        return b;
    };

    // Air
    {
        BlockDef& air = blocks_[Blocks::Air];
        air.id = Blocks::Air;
        air.name = "air";
        air.langKey = "block.minecraft.air";
        air.layer = RenderLayer::None;
        air.solid = false;
        air.opaque = false;
        air.replaceable = true;
        air.lightFilter = 0;
        nameToBlock_["air"] = Blocks::Air;
    }

    // Terrain
    reg(Blocks::Stone, "stone", "stone", RenderLayer::Opaque, 1.5f, ToolType::Pickaxe, true, true).dropItem = "cobblestone";
    reg(Blocks::GrassBlock, "grass_block", "grass", RenderLayer::Cutout, 0.6f, ToolType::Shovel, true, true, TintType::Grass, PlacementType::Normal, "snowy=false").dropItem = "dirt";
    reg(Blocks::Dirt, "dirt", "gravel", RenderLayer::Opaque, 0.5f, ToolType::Shovel, true, true);
    reg(Blocks::CoarseDirt, "coarse_dirt", "gravel", RenderLayer::Opaque, 0.5f, ToolType::Shovel, true, true);
    reg(Blocks::Podzol, "podzol", "grass", RenderLayer::Opaque, 0.5f, ToolType::Shovel, true, true).dropItem = "dirt";
    reg(Blocks::Cobblestone, "cobblestone", "stone", RenderLayer::Opaque, 2.0f, ToolType::Pickaxe, true, true);
    reg(Blocks::MossyCobblestone, "mossy_cobblestone", "stone", RenderLayer::Opaque, 2.0f, ToolType::Pickaxe, true, true);
    {
        auto& b = reg(Blocks::Bedrock, "bedrock", "stone", RenderLayer::Opaque, -1.0f, ToolType::None, true, true);
        b.resistance = 3600000.0f;
        b.dropItem = "";
    }
    reg(Blocks::Sand, "sand", "sand", RenderLayer::Opaque, 0.5f, ToolType::Shovel, true, true).gravityAffected = true;
    reg(Blocks::RedSand, "red_sand", "sand", RenderLayer::Opaque, 0.5f, ToolType::Shovel, true, true).gravityAffected = true;
    reg(Blocks::Gravel, "gravel", "gravel", RenderLayer::Opaque, 0.6f, ToolType::Shovel, true, true).gravityAffected = true;
    reg(Blocks::Clay, "clay", "gravel", RenderLayer::Opaque, 0.6f, ToolType::Shovel, true, true);
    reg(Blocks::SnowBlock, "snow_block", "snow", RenderLayer::Opaque, 0.2f, ToolType::Shovel, true, true);
    {
        auto& b = reg(Blocks::SnowLayer, "snow", "snow", RenderLayer::Opaque, 0.1f, ToolType::Shovel, false, false, TintType::None, PlacementType::Normal, "layers=1");
        b.replaceable = true;
        b.lightFilter = 0;
    }
    {
        auto& b = reg(Blocks::Ice, "ice", "ice", RenderLayer::Translucent, 0.5f, ToolType::Pickaxe, true, false);
        b.cullSameType = true;
        b.lightFilter = 2;
    }
    reg(Blocks::PackedIce, "packed_ice", "packed_ice", RenderLayer::Opaque, 0.5f, ToolType::Pickaxe, true, true);
    reg(Blocks::Sandstone, "sandstone", "stone", RenderLayer::Opaque, 0.8f, ToolType::Pickaxe, true, true);
    reg(Blocks::Deepslate, "deepslate", "deepslate", RenderLayer::Opaque, 3.0f, ToolType::Pickaxe, true, true, TintType::None, PlacementType::Axis).dropItem = "cobbled_deepslate";
    reg(Blocks::CobbledDeepslate, "cobbled_deepslate", "deepslate", RenderLayer::Opaque, 3.5f, ToolType::Pickaxe, true, true);
    reg(Blocks::Granite, "granite", "stone", RenderLayer::Opaque, 1.5f, ToolType::Pickaxe, true, true);
    reg(Blocks::Diorite, "diorite", "stone", RenderLayer::Opaque, 1.5f, ToolType::Pickaxe, true, true);
    reg(Blocks::Andesite, "andesite", "stone", RenderLayer::Opaque, 1.5f, ToolType::Pickaxe, true, true);

    // Ores
    reg(Blocks::CoalOre, "coal_ore", "stone", RenderLayer::Opaque, 3.0f, ToolType::Pickaxe, true, true).dropItem = "coal";
    reg(Blocks::IronOre, "iron_ore", "stone", RenderLayer::Opaque, 3.0f, ToolType::Pickaxe, true, true).dropItem = "raw_iron";
    reg(Blocks::CopperOre, "copper_ore", "stone", RenderLayer::Opaque, 3.0f, ToolType::Pickaxe, true, true).dropItem = "raw_copper";
    reg(Blocks::GoldOre, "gold_ore", "stone", RenderLayer::Opaque, 3.0f, ToolType::Pickaxe, true, true).dropItem = "raw_gold";
    {
        auto& b = reg(Blocks::RedstoneOre, "redstone_ore", "stone", RenderLayer::Opaque, 3.0f, ToolType::Pickaxe, true, true);
        b.dropItem = "redstone";
        b.dropCount = 4;
    }
    {
        auto& b = reg(Blocks::LapisOre, "lapis_ore", "stone", RenderLayer::Opaque, 3.0f, ToolType::Pickaxe, true, true);
        b.dropItem = "lapis_lazuli";
        b.dropCount = 4;
    }
    reg(Blocks::DiamondOre, "diamond_ore", "stone", RenderLayer::Opaque, 3.0f, ToolType::Pickaxe, true, true).dropItem = "diamond";
    reg(Blocks::EmeraldOre, "emerald_ore", "stone", RenderLayer::Opaque, 3.0f, ToolType::Pickaxe, true, true).dropItem = "emerald";
    reg(Blocks::DeepslateDiamondOre, "deepslate_diamond_ore", "deepslate", RenderLayer::Opaque, 4.5f, ToolType::Pickaxe, true, true).dropItem = "diamond";
    reg(Blocks::DeepslateIronOre, "deepslate_iron_ore", "deepslate", RenderLayer::Opaque, 4.5f, ToolType::Pickaxe, true, true).dropItem = "raw_iron";

    // Mineral blocks
    reg(Blocks::CoalBlock, "coal_block", "stone", RenderLayer::Opaque, 5.0f, ToolType::Pickaxe, true, true);
    reg(Blocks::IronBlock, "iron_block", "metal", RenderLayer::Opaque, 5.0f, ToolType::Pickaxe, true, true);
    reg(Blocks::GoldBlock, "gold_block", "metal", RenderLayer::Opaque, 3.0f, ToolType::Pickaxe, true, true);
    reg(Blocks::DiamondBlock, "diamond_block", "metal", RenderLayer::Opaque, 5.0f, ToolType::Pickaxe, true, true);
    reg(Blocks::EmeraldBlock, "emerald_block", "metal", RenderLayer::Opaque, 5.0f, ToolType::Pickaxe, true, true);
    {
        auto& b = reg(Blocks::Obsidian, "obsidian", "stone", RenderLayer::Opaque, 25.0f, ToolType::Pickaxe, true, true);
        b.resistance = 1200.0f;
    }
    {
        auto& b = reg(Blocks::CryingObsidian, "crying_obsidian", "stone", RenderLayer::Opaque, 25.0f, ToolType::Pickaxe, true, true);
        b.resistance = 1200.0f;
        b.lightEmit = 10;
    }

    // Woods & Leaves
    reg(Blocks::OakLog, "oak_log", "wood", RenderLayer::Opaque, 2.0f, ToolType::Axe, true, true, TintType::None, PlacementType::Axis);
    reg(Blocks::OakPlanks, "oak_planks", "wood", RenderLayer::Opaque, 2.0f, ToolType::Axe, true, true);
    {
        auto& b = reg(Blocks::OakLeaves, "oak_leaves", "azalea_leaves", RenderLayer::Cutout, 0.2f, ToolType::Shears, true, false, TintType::Foliage);
        b.lightFilter = 1;
        b.dropItem = "oak_sapling";
    }
    reg(Blocks::OakSlab, "oak_slab", "wood", RenderLayer::Opaque, 2.0f, ToolType::Axe, true, false, TintType::None, PlacementType::Slab).lightFilter = 1;
    reg(Blocks::OakStairs, "oak_stairs", "wood", RenderLayer::Opaque, 2.0f, ToolType::Axe, true, false, TintType::None, PlacementType::Facing4).lightFilter = 1;

    reg(Blocks::SpruceLog, "spruce_log", "wood", RenderLayer::Opaque, 2.0f, ToolType::Axe, true, true, TintType::None, PlacementType::Axis);
    reg(Blocks::SprucePlanks, "spruce_planks", "wood", RenderLayer::Opaque, 2.0f, ToolType::Axe, true, true);
    {
        auto& b = reg(Blocks::SpruceLeaves, "spruce_leaves", "azalea_leaves", RenderLayer::Cutout, 0.2f, ToolType::Shears, true, false, TintType::Spruce);
        b.lightFilter = 1;
        b.dropItem = "";
    }
    reg(Blocks::BirchLog, "birch_log", "wood", RenderLayer::Opaque, 2.0f, ToolType::Axe, true, true, TintType::None, PlacementType::Axis);
    reg(Blocks::BirchPlanks, "birch_planks", "wood", RenderLayer::Opaque, 2.0f, ToolType::Axe, true, true);
    {
        auto& b = reg(Blocks::BirchLeaves, "birch_leaves", "azalea_leaves", RenderLayer::Cutout, 0.2f, ToolType::Shears, true, false, TintType::Birch);
        b.lightFilter = 1;
        b.dropItem = "";
    }
    reg(Blocks::CherryLog, "cherry_log", "cherry_wood", RenderLayer::Opaque, 2.0f, ToolType::Axe, true, true, TintType::None, PlacementType::Axis);
    reg(Blocks::CherryPlanks, "cherry_planks", "cherry_wood", RenderLayer::Opaque, 2.0f, ToolType::Axe, true, true);
    {
        auto& b = reg(Blocks::CherryLeaves, "cherry_leaves", "cherry_leaves", RenderLayer::Cutout, 0.2f, ToolType::Shears, true, false, TintType::None);
        b.lightFilter = 1;
        b.dropItem = "";
    }
    reg(Blocks::JungleLog, "jungle_log", "wood", RenderLayer::Opaque, 2.0f, ToolType::Axe, true, true, TintType::None, PlacementType::Axis);
    reg(Blocks::JunglePlanks, "jungle_planks", "wood", RenderLayer::Opaque, 2.0f, ToolType::Axe, true, true);
    {
        auto& b = reg(Blocks::JungleLeaves, "jungle_leaves", "azalea_leaves", RenderLayer::Cutout, 0.2f, ToolType::Shears, true, false, TintType::Foliage);
        b.lightFilter = 1;
        b.dropItem = "";
    }
    reg(Blocks::AcaciaLog, "acacia_log", "wood", RenderLayer::Opaque, 2.0f, ToolType::Axe, true, true, TintType::None, PlacementType::Axis);
    reg(Blocks::AcaciaPlanks, "acacia_planks", "wood", RenderLayer::Opaque, 2.0f, ToolType::Axe, true, true);
    {
        auto& b = reg(Blocks::AcaciaLeaves, "acacia_leaves", "azalea_leaves", RenderLayer::Cutout, 0.2f, ToolType::Shears, true, false, TintType::Foliage);
        b.lightFilter = 1;
        b.dropItem = "";
    }

    // Flora & Nature
    auto regPlant = [&](BlockID id, const std::string& name, TintType tint = TintType::None, bool solid = false) -> BlockDef& {
        auto& b = reg(id, name, "grass", RenderLayer::Cutout, 0.05f, ToolType::None, solid, false, tint);
        b.replaceable = !solid;
        b.lightFilter = 0;
        b.useFlatItemIcon = true;
        return b;
    };
    regPlant(Blocks::ShortGrass, "short_grass", TintType::Grass).dropItem = "";
    regPlant(Blocks::Fern, "fern", TintType::Grass).dropItem = "";
    regPlant(Blocks::Dandelion, "dandelion");
    regPlant(Blocks::Poppy, "poppy");
    regPlant(Blocks::BlueOrchid, "blue_orchid");
    regPlant(Blocks::Cornflower, "cornflower");
    regPlant(Blocks::OxeyeDaisy, "oxeye_daisy");
    regPlant(Blocks::OakSapling, "oak_sapling");
    regPlant(Blocks::SugarCane, "sugar_cane", TintType::Grass);
    {
        auto& b = reg(Blocks::Cactus, "cactus", "wool", RenderLayer::Cutout, 0.4f, ToolType::None, true, false);
        b.lightFilter = 0;
    }
    reg(Blocks::Pumpkin, "pumpkin", "wood", RenderLayer::Opaque, 1.0f, ToolType::Axe, true, true);
    reg(Blocks::CarvedPumpkin, "carved_pumpkin", "wood", RenderLayer::Opaque, 1.0f, ToolType::Axe, true, true, TintType::None, PlacementType::Facing4);
    {
        auto& b = reg(Blocks::JackOLantern, "jack_o_lantern", "wood", RenderLayer::Opaque, 1.0f, ToolType::Axe, true, true, TintType::None, PlacementType::Facing4);
        b.lightEmit = 15;
    }
    reg(Blocks::Melon, "melon", "wood", RenderLayer::Opaque, 1.0f, ToolType::Axe, true, true);
    regPlant(Blocks::BrownMushroom, "brown_mushroom");
    regPlant(Blocks::RedMushroom, "red_mushroom");
    reg(Blocks::HayBlock, "hay_block", "grass", RenderLayer::Opaque, 0.5f, ToolType::None, true, true, TintType::None, PlacementType::Axis);
    reg(Blocks::Bamboo, "bamboo", "bamboo", RenderLayer::Cutout, 1.0f, ToolType::Axe, false, false, TintType::None).lightFilter = 0;
    blocks_[Blocks::Bamboo].useFlatItemIcon = true;
    regPlant(Blocks::DeadBush, "dead_bush").dropItem = "stick";

    // Functional & Building
    reg(Blocks::CraftingTable, "crafting_table", "wood", RenderLayer::Opaque, 2.5f, ToolType::Axe, true, true);
    reg(Blocks::Furnace, "furnace", "stone", RenderLayer::Opaque, 3.5f, ToolType::Pickaxe, true, true, TintType::None, PlacementType::Facing4);
    {
        auto& b = reg(Blocks::Bookshelf, "bookshelf", "wood", RenderLayer::Opaque, 1.5f, ToolType::Axe, true, true);
        b.dropItem = "book";
        b.dropCount = 3;
    }
    reg(Blocks::TNT, "tnt", "grass", RenderLayer::Opaque, 0.05f, ToolType::None, true, true);
    {
        auto& b = reg(Blocks::Torch, "torch", "wood", RenderLayer::Cutout, 0.05f, ToolType::None, false, false);
        b.lightEmit = 14;
        b.lightFilter = 0;
        b.useFlatItemIcon = true;
    }
    {
        auto& b = reg(Blocks::Lantern, "lantern", "lantern", RenderLayer::Cutout, 3.5f, ToolType::Pickaxe, true, false);
        b.lightEmit = 15;
        b.lightFilter = 0;
        b.useFlatItemIcon = true;
    }
    reg(Blocks::Glowstone, "glowstone", "glass", RenderLayer::Opaque, 0.3f, ToolType::None, true, true).lightEmit = 15;
    reg(Blocks::SeaLantern, "sea_lantern", "glass", RenderLayer::Opaque, 0.3f, ToolType::None, true, true).lightEmit = 15;
    {
        auto& b = reg(Blocks::Glass, "glass", "glass", RenderLayer::Cutout, 0.3f, ToolType::None, true, false);
        b.cullSameType = true;
        b.lightFilter = 0;
        b.dropItem = "";
    }
    reg(Blocks::Bricks, "bricks", "stone", RenderLayer::Opaque, 2.0f, ToolType::Pickaxe, true, true);
    reg(Blocks::StoneBricks, "stone_bricks", "stone", RenderLayer::Opaque, 1.5f, ToolType::Pickaxe, true, true);
    reg(Blocks::MossyStoneBricks, "mossy_stone_bricks", "stone", RenderLayer::Opaque, 1.5f, ToolType::Pickaxe, true, true);
    reg(Blocks::Netherrack, "netherrack", "netherrack", RenderLayer::Opaque, 0.4f, ToolType::Pickaxe, true, true);
    reg(Blocks::NetherBricks, "nether_bricks", "nether_bricks", RenderLayer::Opaque, 2.0f, ToolType::Pickaxe, true, true);
    reg(Blocks::SoulSand, "soul_sand", "soul_sand", RenderLayer::Opaque, 0.5f, ToolType::Shovel, true, true);
    reg(Blocks::MagmaBlock, "magma_block", "stone", RenderLayer::Opaque, 0.5f, ToolType::Pickaxe, true, true).lightEmit = 4;
    reg(Blocks::Basalt, "basalt", "basalt", RenderLayer::Opaque, 1.25f, ToolType::Pickaxe, true, true, TintType::None, PlacementType::Axis);
    reg(Blocks::Jukebox, "jukebox", "wood", RenderLayer::Opaque, 2.0f, ToolType::Axe, true, true);
    reg(Blocks::NoteBlock, "note_block", "wood", RenderLayer::Opaque, 0.8f, ToolType::Axe, true, true);
    reg(Blocks::Sponge, "sponge", "sponge", RenderLayer::Opaque, 0.6f, ToolType::None, true, true);
    reg(Blocks::WhiteWool, "white_wool", "wool", RenderLayer::Opaque, 0.8f, ToolType::Shears, true, true);
    reg(Blocks::RedWool, "red_wool", "wool", RenderLayer::Opaque, 0.8f, ToolType::Shears, true, true);
    reg(Blocks::BlueWool, "blue_wool", "wool", RenderLayer::Opaque, 0.8f, ToolType::Shears, true, true);
    reg(Blocks::YellowWool, "yellow_wool", "wool", RenderLayer::Opaque, 0.8f, ToolType::Shears, true, true);
    reg(Blocks::Prismarine, "prismarine", "stone", RenderLayer::Opaque, 1.5f, ToolType::Pickaxe, true, true);
    reg(Blocks::Terracotta, "terracotta", "stone", RenderLayer::Opaque, 1.25f, ToolType::Pickaxe, true, true);
    reg(Blocks::StoneSlab, "stone_slab", "stone", RenderLayer::Opaque, 2.0f, ToolType::Pickaxe, true, false, TintType::None, PlacementType::Slab).lightFilter = 1;
    reg(Blocks::StoneStairs, "stone_stairs", "stone", RenderLayer::Opaque, 1.5f, ToolType::Pickaxe, true, false, TintType::None, PlacementType::Facing4).lightFilter = 1;
    reg(Blocks::CobblestoneStairs, "cobblestone_stairs", "stone", RenderLayer::Opaque, 2.0f, ToolType::Pickaxe, true, false, TintType::None, PlacementType::Facing4).lightFilter = 1;
    reg(Blocks::CobblestoneSlab, "cobblestone_slab", "stone", RenderLayer::Opaque, 2.0f, ToolType::Pickaxe, true, false, TintType::None, PlacementType::Slab).lightFilter = 1;

    // Fluids
    {
        int wLayer = atlas.registerTexture("block/water_still");
        int wFlow = atlas.registerTexture("block/water_flow");
        BlockDef& w = blocks_[Blocks::Water];
        w.id = Blocks::Water;
        w.name = "water";
        w.langKey = "block.minecraft.water";
        w.soundGroup = "water";
        w.layer = RenderLayer::Fluid;
        w.hardness = 100.0f;
        w.solid = false;
        w.opaque = false;
        w.replaceable = true;
        w.cullSameType = true;
        w.lightFilter = 2;
        w.tint = TintType::Water;
        w.variantCount = 1;
        w.variantModels[0] = makeCubeModel(wLayer, 0);
        w.iconTexLayer = wLayer;
        w.fluidFlowLayer = wFlow;
        nameToBlock_["water"] = Blocks::Water;
    }
    {
        int lLayer = atlas.registerTexture("block/lava_still");
        int lFlow = atlas.registerTexture("block/lava_flow");
        BlockDef& l = blocks_[Blocks::Lava];
        l.id = Blocks::Lava;
        l.name = "lava";
        l.langKey = "block.minecraft.lava";
        l.soundGroup = "lava";
        l.layer = RenderLayer::Fluid;
        l.hardness = 100.0f;
        l.solid = false;
        l.opaque = false;
        l.replaceable = true;
        l.cullSameType = true;
        l.lightEmit = 15;
        l.lightFilter = 0;
        l.variantCount = 1;
        l.variantModels[0] = makeCubeModel(lLayer, -1);
        l.iconTexLayer = lLayer;
        l.fluidFlowLayer = lFlow;
        nameToBlock_["lava"] = Blocks::Lava;
    }

    // Fire (1-block tall: 4 outer perimeter walls + top-visible inner X cross)
    {
        int fLayer0 = atlas.registerTexture("block/fire_0");
        int fLayer1 = atlas.registerTexture("block/fire_1");
        if (fLayer1 == 0) fLayer1 = fLayer0;
        BlockDef& f = blocks_[Blocks::Fire];
        f.id = Blocks::Fire;
        f.name = "fire";
        f.langKey = "block.minecraft.fire";
        f.soundGroup = "wool";
        f.layer = RenderLayer::Cutout;
        f.hardness = 0.0f;
        f.solid = false;
        f.opaque = false;
        f.replaceable = true;
        f.lightEmit = 15;
        f.lightFilter = 0;
        f.useFlatItemIcon = true;
        f.dropItem = "";
        f.iconTexLayer = fLayer0;

        BakedModel fm;
        fm.ambientOcclusion = false;
        fm.particleLayer = fLayer0;
        const std::array<glm::vec2, 4> uvs = {glm::vec2(0,0), glm::vec2(0,1), glm::vec2(1,1), glm::vec2(1,0)};
        auto addDoubleQuad = [&](glm::vec3 a, glm::vec3 b, glm::vec3 c, glm::vec3 d, int texL) {
            BakedQuad q1;
            q1.pos = {a, b, c, d};
            q1.uv = uvs;
            q1.normal = glm::normalize(glm::cross(b - a, c - a));
            q1.textureLayer = texL;
            fm.quads.push_back(q1);
            BakedQuad q2 = q1;
            q2.pos = {d, c, b, a};
            q2.normal = -q1.normal;
            fm.quads.push_back(q2);
        };
        // 4 outer side walls (1 block tall, y = 0..1)
        addDoubleQuad({0.02f, 1.0f, 0.02f}, {0.02f, 0.0f, 0.02f}, {0.98f, 0.0f, 0.02f}, {0.98f, 1.0f, 0.02f}, fLayer0);
        addDoubleQuad({0.98f, 1.0f, 0.98f}, {0.98f, 0.0f, 0.98f}, {0.02f, 0.0f, 0.98f}, {0.02f, 1.0f, 0.98f}, fLayer1);
        addDoubleQuad({0.02f, 1.0f, 0.98f}, {0.02f, 0.0f, 0.98f}, {0.02f, 0.0f, 0.02f}, {0.02f, 1.0f, 0.02f}, fLayer1);
        addDoubleQuad({0.98f, 1.0f, 0.02f}, {0.98f, 0.0f, 0.02f}, {0.98f, 0.0f, 0.98f}, {0.98f, 1.0f, 0.98f}, fLayer0);

        // Inner X cross slightly pitched so it clearly reads as an X from overhead while staying inside 1 block height
        addDoubleQuad({0.06f, 1.0f, 0.14f}, {0.06f, 0.0f, 0.04f}, {0.94f, 0.0f, 0.86f}, {0.94f, 1.0f, 0.96f}, fLayer0);
        addDoubleQuad({0.94f, 1.0f, 0.14f}, {0.94f, 0.0f, 0.04f}, {0.06f, 0.0f, 0.86f}, {0.06f, 1.0f, 0.96f}, fLayer1);

        f.variantModels[0] = std::move(fm);
        f.variantCount = 1;
        nameToBlock_["fire"] = Blocks::Fire;
    }

    // Nether Portal (meta 0 = axis X / NS pane, meta 1 = axis Z / EW pane)
    {
        BlockDef& np = blocks_[Blocks::NetherPortal];
        np.id = Blocks::NetherPortal;
        np.name = "nether_portal";
        np.langKey = "block.minecraft.nether_portal";
        np.soundGroup = "glass";
        np.layer = RenderLayer::Translucent;
        np.hardness = -1.0f;
        np.solid = false;
        np.opaque = false;
        np.cullSameType = true;
        np.lightEmit = 11;
        np.lightFilter = 0;
        np.dropItem = "";
        np.variantCount = 2;
        np.variantModels[0] = models.loadBlockStateVariant("nether_portal", "axis=x");
        np.variantModels[1] = models.loadBlockStateVariant("nether_portal", "axis=z");
        np.iconTexLayer = np.variantModels[0].particleLayer;
        nameToBlock_["nether_portal"] = Blocks::NetherPortal;
    }

    // End Portal Frame (meta 0 = empty, meta 1 = filled with Eye of Ender)
    {
        BlockDef& epf = blocks_[Blocks::EndPortalFrame];
        epf.id = Blocks::EndPortalFrame;
        epf.name = "end_portal_frame";
        epf.langKey = "block.minecraft.end_portal_frame";
        epf.soundGroup = "stone";
        epf.layer = RenderLayer::Opaque;
        epf.hardness = -1.0f;
        epf.resistance = 3600000.0f;
        epf.solid = true;
        epf.opaque = false;
        epf.lightEmit = 1;
        epf.lightFilter = 0;
        epf.dropItem = "";
        epf.variantCount = 2;
        epf.variantModels[0] = models.loadBlockStateVariant("end_portal_frame", "eye=false,facing=south");
        epf.variantModels[1] = models.loadBlockStateVariant("end_portal_frame", "eye=true,facing=south");
        epf.iconTexLayer = epf.variantModels[0].particleLayer;
        nameToBlock_["end_portal_frame"] = Blocks::EndPortalFrame;
    }

    // End Portal (starfield plane y = 0.05..0.75)
    {
        int epLayer = atlas.registerTexture("entity/end_portal/end_portal");
        BlockDef& ep = blocks_[Blocks::EndPortal];
        ep.id = Blocks::EndPortal;
        ep.name = "end_portal";
        ep.langKey = "block.minecraft.end_portal";
        ep.soundGroup = "glass";
        ep.layer = RenderLayer::Opaque;
        ep.hardness = -1.0f;
        ep.solid = false;
        ep.opaque = false;
        ep.lightEmit = 15;
        ep.lightFilter = 0;
        ep.dropItem = "";
        ep.iconTexLayer = epLayer;

        BakedModel epm;
        epm.ambientOcclusion = false;
        epm.particleLayer = epLayer;
        const std::array<glm::vec2, 4> uvs = {glm::vec2(0,0), glm::vec2(0,1), glm::vec2(1,1), glm::vec2(1,0)};
        BakedQuad topQ;
        topQ.pos = {glm::vec3(0,0.75f,0), glm::vec3(0,0.75f,1), glm::vec3(1,0.75f,1), glm::vec3(1,0.75f,0)};
        topQ.uv = uvs;
        topQ.normal = {0,1,0};
        topQ.shadeDir = FaceDir::Up;
        topQ.textureLayer = epLayer;
        epm.quads.push_back(topQ);
        BakedQuad botQ = topQ;
        botQ.pos = {glm::vec3(0,0.25f,1), glm::vec3(0,0.25f,0), glm::vec3(1,0.25f,0), glm::vec3(1,0.25f,1)};
        botQ.normal = {0,-1,0};
        botQ.shadeDir = FaceDir::Down;
        epm.quads.push_back(botQ);
        ep.variantModels[0] = std::move(epm);
        ep.variantCount = 1;
        nameToBlock_["end_portal"] = Blocks::EndPortal;
    }

    // End & Nether building/world blocks
    reg(Blocks::EndStone, "end_stone", "stone", RenderLayer::Opaque, 3.0f, ToolType::Pickaxe, true, true);
    reg(Blocks::EndStoneBricks, "end_stone_bricks", "stone", RenderLayer::Opaque, 3.0f, ToolType::Pickaxe, true, true);
    reg(Blocks::PurpurBlock, "purpur_block", "stone", RenderLayer::Opaque, 1.5f, ToolType::Pickaxe, true, true);
    {
        int cpLayer = atlas.registerTexture("block/chorus_plant");
        BlockDef& cp = blocks_[Blocks::ChorusPlant];
        cp.id = Blocks::ChorusPlant;
        cp.name = "chorus_plant";
        cp.langKey = "block.minecraft.chorus_plant";
        cp.soundGroup = "wood";
        cp.layer = RenderLayer::Opaque;
        cp.hardness = 0.4f;
        cp.preferredTool = ToolType::Axe;
        cp.solid = true;
        cp.opaque = false;
        cp.lightFilter = 0;
        cp.dropItem = "chorus_flower";
        cp.iconTexLayer = cpLayer;
        cp.variantModels[0] = makeCubeModel(cpLayer);
        // Scale down slightly to 4..12 stalk
        for (auto& q : cp.variantModels[0].quads) {
            for (auto& p : q.pos) p = glm::vec3(0.25f) + p * 0.5f;
            q.cullFace = FaceDir::None;
        }
        cp.variantModels[0].isFullCube = false;
        cp.variantCount = 1;
        nameToBlock_["chorus_plant"] = Blocks::ChorusPlant;
    }
    reg(Blocks::ChorusFlower, "chorus_flower", "wood", RenderLayer::Cutout, 0.4f, ToolType::Axe, true, false).lightFilter = 0;
    {
        auto& b = reg(Blocks::EndRod, "end_rod", "wood", RenderLayer::Cutout, 0.1f, ToolType::None, false, false, TintType::None, PlacementType::Normal, "facing=up");
        b.lightEmit = 14;
        b.lightFilter = 0;
    }

    reg(Blocks::CrimsonNylium, "crimson_nylium", "nylium", RenderLayer::Opaque, 0.4f, ToolType::Pickaxe, true, true).dropItem = "netherrack";
    reg(Blocks::WarpedNylium, "warped_nylium", "nylium", RenderLayer::Opaque, 0.4f, ToolType::Pickaxe, true, true).dropItem = "netherrack";
    reg(Blocks::CrimsonStem, "crimson_stem", "stem", RenderLayer::Opaque, 2.0f, ToolType::Axe, true, true, TintType::None, PlacementType::Axis);
    reg(Blocks::WarpedStem, "warped_stem", "stem", RenderLayer::Opaque, 2.0f, ToolType::Axe, true, true, TintType::None, PlacementType::Axis);
    reg(Blocks::NetherWartBlock, "nether_wart_block", "wart_block", RenderLayer::Opaque, 1.0f, ToolType::None, true, true);
    reg(Blocks::WarpedWartBlock, "warped_wart_block", "wart_block", RenderLayer::Opaque, 1.0f, ToolType::None, true, true);
    reg(Blocks::Shroomlight, "shroomlight", "shroomlight", RenderLayer::Opaque, 1.0f, ToolType::None, true, true).lightEmit = 15;
    reg(Blocks::Blackstone, "blackstone", "stone", RenderLayer::Opaque, 1.5f, ToolType::Pickaxe, true, true);
    reg(Blocks::SoulSoil, "soul_soil", "soul_soil", RenderLayer::Opaque, 0.5f, ToolType::Shovel, true, true);
    reg(Blocks::NetherQuartzOre, "nether_quartz_ore", "nether_ore", RenderLayer::Opaque, 3.0f, ToolType::Pickaxe, true, true).dropItem = "quartz";
    {
        auto& b = reg(Blocks::NetherGoldOre, "nether_gold_ore", "nether_gold_ore", RenderLayer::Opaque, 3.0f, ToolType::Pickaxe, true, true);
        b.dropItem = "gold_ingot";
    }
    {
        auto& b = reg(Blocks::AncientDebris, "ancient_debris", "ancient_debris", RenderLayer::Opaque, 15.0f, ToolType::Pickaxe, true, true);
        b.resistance = 1200.0f;
        b.dropItem = "netherite_scrap";
    }
    regPlant(Blocks::CrimsonFungus, "crimson_fungus");
    regPlant(Blocks::WarpedFungus, "warped_fungus");

    // Hardcoded Mojang structure architecture blocks (135..181)
    nameToBlock_["cave_air"] = Blocks::Air;
    nameToBlock_["void_air"] = Blocks::Air;
    nameToBlock_["flowing_water"] = Blocks::Water;
    nameToBlock_["flowing_lava"] = Blocks::Lava;

    reg(Blocks::CutSandstone, "cut_sandstone", "stone", RenderLayer::Opaque, 0.8f, ToolType::Pickaxe, true, true);
    reg(Blocks::ChiseledSandstone, "chiseled_sandstone", "stone", RenderLayer::Opaque, 0.8f, ToolType::Pickaxe, true, true);
    reg(Blocks::SmoothSandstone, "smooth_sandstone", "stone", RenderLayer::Opaque, 2.0f, ToolType::Pickaxe, true, true);
    reg(Blocks::SandstoneStairs, "sandstone_stairs", "stone", RenderLayer::Opaque, 0.8f, ToolType::Pickaxe, true, false, TintType::None, PlacementType::Facing4).lightFilter = 1;
    reg(Blocks::SandstoneSlab, "sandstone_slab", "stone", RenderLayer::Opaque, 2.0f, ToolType::Pickaxe, true, false, TintType::None, PlacementType::Slab).lightFilter = 1;
    reg(Blocks::OrangeTerracotta, "orange_terracotta", "stone", RenderLayer::Opaque, 1.25f, ToolType::Pickaxe, true, true);
    reg(Blocks::BlueTerracotta, "blue_terracotta", "stone", RenderLayer::Opaque, 1.25f, ToolType::Pickaxe, true, true);

    auto regChestBlock = [&](BlockID id, const std::string& name, const std::string& texSheet, int light) {
        int lIcon = atlas.registerTextureRegion(texSheet, 14, 33, 14, 10);
        BlockDef& b = blocks_[id];
        b.id = id;
        b.name = name;
        b.langKey = "block.minecraft." + name;
        b.soundGroup = "wood";
        b.layer = RenderLayer::Opaque;
        b.hardness = 2.5f;
        b.resistance = 7.5f;
        b.preferredTool = ToolType::Axe;
        b.solid = true;
        b.opaque = false;
        b.lightEmit = static_cast<uint8_t>(light);
        b.lightFilter = 0;
        b.placement = PlacementType::Facing4;
        b.dropItem = name;
        b.variantCount = 4;
        for (int d = 0; d < 4; ++d) {
            b.variantModels[d] = makeChestModel(atlas, texSheet, d);
        }
        b.iconTexLayer = lIcon;
        nameToBlock_[name] = id;
    };
    regChestBlock(Blocks::Chest, "chest", "entity/chest/normal", 0);
    regChestBlock(Blocks::TrappedChest, "trapped_chest", "entity/chest/trapped", 0);
    regChestBlock(Blocks::EnderChest, "ender_chest", "entity/chest/ender", 7);

    reg(Blocks::Spawner, "spawner", "metal", RenderLayer::Cutout, 5.0f, ToolType::Pickaxe, true, false).lightFilter = 0;
    {
        auto& b = reg(Blocks::Rail, "rail", "metal", RenderLayer::Cutout, 0.7f, ToolType::Pickaxe, false, false);
        b.lightFilter = 0;
        b.useFlatItemIcon = true;
    }
    {
        auto& b = reg(Blocks::Cobweb, "cobweb", "wool", RenderLayer::Cutout, 4.0f, ToolType::Sword, false, false);
        b.lightFilter = 0;
        b.dropItem = "string";
    }
    reg(Blocks::IronBars, "iron_bars", "metal", RenderLayer::Cutout, 5.0f, ToolType::Pickaxe, true, false).lightFilter = 0;
    reg(Blocks::CrackedStoneBricks, "cracked_stone_bricks", "stone", RenderLayer::Opaque, 1.5f, ToolType::Pickaxe, true, true);
    reg(Blocks::ChiseledStoneBricks, "chiseled_stone_bricks", "stone", RenderLayer::Opaque, 1.5f, ToolType::Pickaxe, true, true);
    reg(Blocks::StoneBrickStairs, "stone_brick_stairs", "stone", RenderLayer::Opaque, 1.5f, ToolType::Pickaxe, true, false, TintType::None, PlacementType::Facing4).lightFilter = 1;
    reg(Blocks::StoneBrickSlab, "stone_brick_slab", "stone", RenderLayer::Opaque, 2.0f, ToolType::Pickaxe, true, false, TintType::None, PlacementType::Slab).lightFilter = 1;
    reg(Blocks::IronDoor, "iron_door", "metal", RenderLayer::Cutout, 5.0f, ToolType::Pickaxe, true, false, TintType::None, PlacementType::Door).lightFilter = 0;
    reg(Blocks::OakDoor, "oak_door", "wood", RenderLayer::Cutout, 3.0f, ToolType::Axe, true, false, TintType::None, PlacementType::Door).lightFilter = 0;
    {
        auto& b = reg(Blocks::Ladder, "ladder", "ladder", RenderLayer::Cutout, 0.4f, ToolType::Axe, false, false, TintType::None, PlacementType::Facing4);
        b.lightFilter = 0;
        b.useFlatItemIcon = true;
    }
    {
        auto& b = reg(Blocks::WallTorch, "wall_torch", "wood", RenderLayer::Cutout, 0.05f, ToolType::None, false, false, TintType::None, PlacementType::Facing4);
        b.lightEmit = 14;
        b.lightFilter = 0;
        b.dropItem = "torch";
    }
    reg(Blocks::OakFence, "oak_fence", "wood", RenderLayer::Cutout, 2.0f, ToolType::Axe, true, false).lightFilter = 0;
    reg(Blocks::DarkOakFence, "dark_oak_fence", "wood", RenderLayer::Cutout, 2.0f, ToolType::Axe, true, false).lightFilter = 0;
    reg(Blocks::DarkOakPlanks, "dark_oak_planks", "wood", RenderLayer::Opaque, 2.0f, ToolType::Axe, true, true);
    reg(Blocks::DarkOakLog, "dark_oak_log", "wood", RenderLayer::Opaque, 2.0f, ToolType::Axe, true, true, TintType::None, PlacementType::Axis);
    reg(Blocks::SpruceStairs, "spruce_stairs", "wood", RenderLayer::Opaque, 2.0f, ToolType::Axe, true, false, TintType::None, PlacementType::Facing4).lightFilter = 1;
    reg(Blocks::Cauldron, "cauldron", "metal", RenderLayer::Cutout, 2.0f, ToolType::Pickaxe, true, false).lightFilter = 0;
    {
        auto& b = reg(Blocks::PottedRedMushroom, "potted_red_mushroom", "stone", RenderLayer::Cutout, 0.1f, ToolType::None, false, false);
        b.lightFilter = 0;
        b.dropItem = "red_mushroom";
    }
    {
        auto& b = reg(Blocks::Vine, "vine", "vine", RenderLayer::Cutout, 0.2f, ToolType::Shears, false, false, TintType::Foliage);
        b.replaceable = true;
        b.lightFilter = 0;
    }
    reg(Blocks::StickyPiston, "sticky_piston", "stone", RenderLayer::Opaque, 1.5f, ToolType::Pickaxe, true, false, TintType::None, PlacementType::Facing4).lightFilter = 0;
    {
        auto& b = reg(Blocks::Lever, "lever", "stone", RenderLayer::Cutout, 0.5f, ToolType::None, false, false);
        b.lightFilter = 0;
    }
    reg(Blocks::Dispenser, "dispenser", "stone", RenderLayer::Opaque, 3.5f, ToolType::Pickaxe, true, true, TintType::None, PlacementType::Facing4);
    {
        auto& b = reg(Blocks::RedstoneWire, "redstone_wire", "stone", RenderLayer::Cutout, 0.05f, ToolType::None, false, false);
        b.lightFilter = 0;
        b.dropItem = "redstone";
    }
    reg(Blocks::Repeater, "repeater", "stone", RenderLayer::Cutout, 0.1f, ToolType::None, false, false, TintType::None, PlacementType::Facing4).lightFilter = 0;
    reg(Blocks::TripwireHook, "tripwire_hook", "wood", RenderLayer::Cutout, 0.1f, ToolType::None, false, false, TintType::None, PlacementType::Facing4).lightFilter = 0;
    reg(Blocks::Tripwire, "tripwire", "wool", RenderLayer::Cutout, 0.05f, ToolType::None, false, false).lightFilter = 0;
    reg(Blocks::PrismarineBricks, "prismarine_bricks", "stone", RenderLayer::Opaque, 1.5f, ToolType::Pickaxe, true, true);
    reg(Blocks::DarkPrismarine, "dark_prismarine", "stone", RenderLayer::Opaque, 1.5f, ToolType::Pickaxe, true, true);
    reg(Blocks::WetSponge, "wet_sponge", "sponge", RenderLayer::Opaque, 0.6f, ToolType::None, true, true);
    reg(Blocks::NetherBrickFence, "nether_brick_fence", "nether_bricks", RenderLayer::Cutout, 2.0f, ToolType::Pickaxe, true, false).lightFilter = 0;
    reg(Blocks::NetherBrickStairs, "nether_brick_stairs", "nether_bricks", RenderLayer::Opaque, 2.0f, ToolType::Pickaxe, true, false, TintType::None, PlacementType::Facing4).lightFilter = 1;
    {
        auto& b = reg(Blocks::NetherWart, "nether_wart", "wart_block", RenderLayer::Cutout, 0.1f, ToolType::None, false, false, TintType::None, PlacementType::Normal, "age=3");
        b.lightFilter = 0;
    }
    reg(Blocks::SmoothStoneSlab, "smooth_stone_slab", "stone", RenderLayer::Opaque, 2.0f, ToolType::Pickaxe, true, false, TintType::None, PlacementType::Slab).lightFilter = 1;
    reg(Blocks::SuspiciousSand, "suspicious_sand", "sand", RenderLayer::Opaque, 0.25f, ToolType::Shovel, true, true).gravityAffected = true;
    reg(Blocks::CobblestoneWall, "cobblestone_wall", "stone", RenderLayer::Cutout, 2.0f, ToolType::Pickaxe, true, false).lightFilter = 0;
    reg(Blocks::InfestedStoneBricks, "infested_stone_bricks", "stone", RenderLayer::Opaque, 0.75f, ToolType::Pickaxe, true, true).dropItem = "stone_bricks";
}

void BlockRegistry::registerExtraMojangBlocks(TextureAtlas& atlas, ModelLoader& models) {
    static const char* kExtraBlocks[] = {
        "acacia_door", "acacia_fence", "acacia_fence_gate", "acacia_pressure_plate", "acacia_sapling",
        "acacia_slab", "acacia_stairs", "acacia_wood", "attached_melon_stem", "attached_pumpkin_stem",
        "barrel", "bell", "birch_fence", "birch_slab", "birch_stairs",
        "black_bed", "black_carpet", "black_glazed_terracotta", "black_stained_glass", "black_wall_banner", "black_wool",
        "blackstone_slab", "blackstone_stairs", "blackstone_wall", "blast_furnace",
        "blue_bed", "blue_carpet", "blue_ice", "bone_block", "brewing_stand",
        "brick_slab", "brick_stairs", "brick_wall",
        "brown_bed", "brown_carpet", "brown_stained_glass", "brown_terracotta", "brown_wall_banner", "brown_wool",
        "campfire", "candle", "cartography_table", "chiseled_deepslate", "chiseled_polished_blackstone",
        "chiseled_tuff", "chiseled_tuff_bricks", "cobbled_deepslate_slab", "cobbled_deepslate_stairs", "cobbled_deepslate_wall",
        "comparator", "composter", "copper_block", "cracked_deepslate_bricks", "cracked_deepslate_tiles",
        "cracked_polished_blackstone_bricks",
        "cyan_bed", "cyan_carpet", "cyan_glazed_terracotta", "cyan_terracotta", "cyan_wool",
        "damaged_anvil", "dark_oak_door", "dark_oak_fence_gate", "dark_oak_leaves",
        "dark_oak_sapling", "dark_oak_slab", "dark_oak_stairs", "decorated_pot",
        "deepslate_brick_slab", "deepslate_brick_stairs", "deepslate_brick_wall", "deepslate_bricks",
        "deepslate_tile_slab", "deepslate_tile_stairs", "deepslate_tile_wall", "deepslate_tiles",
        "diorite_slab", "diorite_stairs", "diorite_wall", "dirt_path", "dragon_wall_head",
        "farmland", "fletching_table", "flower_pot", "gilded_blackstone", "glass_pane",
        "granite_stairs", "granite_wall",
        "gray_bed", "gray_carpet", "gray_terracotta", "gray_wall_banner", "gray_wool",
        "green_bed", "green_carpet", "green_wool", "grindstone", "hopper",
        "infested_chiseled_stone_bricks", "infested_cobblestone", "infested_mossy_stone_bricks",
        "iron_chain", "iron_trapdoor",
        "jungle_button", "jungle_door", "jungle_fence", "jungle_fence_gate", "jungle_trapdoor",
        "lapis_block", "large_fern", "lectern",
        "light_blue_bed", "light_blue_carpet", "light_blue_glazed_terracotta", "light_blue_terracotta", "light_blue_wool",
        "light_gray_bed", "light_gray_carpet", "light_gray_glazed_terracotta", "light_gray_stained_glass",
        "light_gray_terracotta", "light_gray_wall_banner", "light_gray_wool",
        "lily_pad", "lime_bed", "lime_carpet", "lime_glazed_terracotta", "lime_terracotta", "lime_wool", "loom",
        "magenta_bed", "magenta_carpet", "magenta_stained_glass", "magenta_wall_banner",
        "mangrove_leaves", "mangrove_log", "mangrove_roots", "mangrove_wood",
        "melon_stem", "moss_block", "moss_carpet",
        "mossy_cobblestone_slab", "mossy_cobblestone_stairs", "mossy_cobblestone_wall",
        "mud", "mud_brick_slab", "mud_brick_stairs", "mud_brick_wall", "mud_bricks", "muddy_mangrove_roots",
        "oak_button", "oak_fence_gate", "oak_pressure_plate", "oak_trapdoor", "oak_wall_sign",
        "orange_bed", "orange_carpet", "orange_glazed_terracotta", "orange_stained_glass_pane", "orange_wool",
        "oxidized_copper_trapdoor", "oxidized_cut_copper", "packed_mud", "pink_bed", "pink_carpet",
        "piston_head", "pointed_dripstone", "polished_andesite", "polished_basalt",
        "polished_blackstone_brick_stairs", "polished_blackstone_bricks",
        "polished_deepslate", "polished_deepslate_slab", "polished_deepslate_stairs", "polished_deepslate_wall",
        "polished_diorite", "polished_granite", "polished_tuff", "polished_tuff_slab",
        "potted_allium", "potted_azure_bluet", "potted_birch_sapling", "potted_blue_orchid",
        "potted_cactus", "potted_dandelion", "potted_dead_bush", "potted_oxeye_daisy",
        "potted_poppy", "potted_red_tulip", "potted_spruce_sapling", "potted_white_tulip",
        "powder_snow", "pumpkin_stem", "purple_bed", "purple_carpet", "purple_glazed_terracotta",
        "purpur_pillar", "purpur_slab", "purpur_stairs", "quartz_block",
        "red_bed", "red_candle", "red_carpet", "red_concrete", "red_glazed_terracotta", "red_terracotta",
        "redstone_block", "redstone_lamp", "redstone_torch", "redstone_wall_torch", "reinforced_deepslate",
        "sandstone_wall", "sculk_sensor", "sea_pickle", "skeleton_skull", "smithing_table", "smoker",
        "smooth_basalt", "smooth_quartz", "smooth_quartz_slab", "smooth_sandstone_slab", "smooth_sandstone_stairs",
        "smooth_stone", "soul_fire", "soul_lantern",
        "spruce_door", "spruce_fence", "spruce_fence_gate", "spruce_pressure_plate",
        "spruce_slab", "spruce_trapdoor", "spruce_wall_sign", "spruce_wood",
        "stone_brick_wall", "stone_button", "stone_pressure_plate", "stonecutter",
        "stripped_acacia_log", "stripped_oak_log", "stripped_oak_wood", "stripped_spruce_log", "stripped_spruce_wood",
        "tall_grass", "target", "trial_spawner", "tuff_bricks", "vault", "water_cauldron",
        "waxed_chiseled_copper", "waxed_copper_block", "waxed_copper_bulb", "waxed_copper_door",
        "waxed_copper_grate", "waxed_cut_copper", "waxed_cut_copper_slab", "waxed_cut_copper_stairs",
        "waxed_oxidized_chiseled_copper", "waxed_oxidized_copper", "waxed_oxidized_copper_door",
        "waxed_oxidized_copper_grate", "waxed_oxidized_copper_trapdoor", "waxed_oxidized_cut_copper",
        "waxed_oxidized_cut_copper_slab", "waxed_oxidized_cut_copper_stairs",
        "wheat", "white_bed", "white_candle", "white_carpet", "white_concrete",
        "white_glazed_terracotta", "white_stained_glass", "white_stained_glass_pane", "white_terracotta", "white_wall_banner",
        "yellow_bed", "yellow_carpet", "yellow_glazed_terracotta", "yellow_stained_glass_pane", "yellow_terracotta"
    };

    auto endsWith = [](const std::string& s, const std::string& suf) {
        return s.size() >= suf.size() && s.compare(s.size() - suf.size(), suf.size(), suf) == 0;
    };

    nameToBlock_["air"] = Blocks::Air;
    nameToBlock_["cave_air"] = Blocks::Air;
    nameToBlock_["void_air"] = Blocks::Air;

    std::vector<std::string> extraNames;
    extraNames.reserve(1400);
    std::unordered_set<std::string> seenExtra;
    seenExtra.reserve(1400);
    for (const char* rawName : kExtraBlocks) {
        std::string nm(rawName);
        if (seenExtra.insert(nm).second) extraNames.push_back(std::move(nm));
    }

    std::filesystem::path bsDir = models.assetsDir() / "blockstates";
    if (std::filesystem::is_directory(bsDir)) {
        std::vector<std::string> discovered;
        discovered.reserve(1400);
        for (const auto& entry : std::filesystem::directory_iterator(bsDir)) {
            if (!entry.is_regular_file() || entry.path().extension() != ".json") continue;
            std::string nm = entry.path().stem().string();
            if (nm == "air" || nm == "cave_air" || nm == "void_air") continue;
            discovered.push_back(std::move(nm));
        }
        std::sort(discovered.begin(), discovered.end());
        for (auto& nm : discovered) {
            if (seenExtra.insert(nm).second) extraNames.push_back(std::move(nm));
        }
    }

    int potLayer    = atlas.registerTextureRegion("entity/decorated_pot/decorated_pot_side", 0, 0, 16, 16);
    int dragLayer   = atlas.registerTextureRegion("entity/enderdragon/dragon", 112, 0, 16, 16);
    int conduitLayer = atlas.registerTextureRegion("entity/conduit/base", 0, 0, 16, 16);

    for (const std::string& name : extraNames) {
        if (nameToBlock_.count(name)) continue;

        BlockID newId = static_cast<BlockID>(blocks_.size());
        blocks_.push_back(BlockDef{});
        BlockDef& b = blocks_.back();
        b.id = newId;
        b.name = name;
        b.langKey = "block.minecraft." + name;
        b.soundGroup = (name.find("planks") != std::string::npos || name.find("wood") != std::string::npos ||
                        name.find("log") != std::string::npos || name.find("door") != std::string::npos ||
                        name.find("fence") != std::string::npos || name.find("bed") != std::string::npos ||
                        name.find("sign") != std::string::npos || name.find("banner") != std::string::npos ||
                        name.find("chest") != std::string::npos || name.find("bamboo") != std::string::npos) ? "wood" : "stone";
        if (name.find("copper") != std::string::npos || name.find("iron") != std::string::npos ||
            name.find("gold") != std::string::npos || name.find("chain") != std::string::npos ||
            name.find("lantern") != std::string::npos || name.find("anvil") != std::string::npos ||
            name.find("rail") != std::string::npos) {
            b.soundGroup = "metal";
        } else if (name.find("wool") != std::string::npos || endsWith(name, "_carpet")) {
            b.soundGroup = "wool";
        } else if (endsWith(name, "_leaves") || endsWith(name, "_sapling") || endsWith(name, "_flower") ||
                   name.find("moss") != std::string::npos || name.find("grass") != std::string::npos ||
                   name.find("fern") != std::string::npos || name.find("azalea") != std::string::npos) {
            b.soundGroup = "grass";
        } else if (name.find("glass") != std::string::npos) {
            b.soundGroup = "glass";
        }
        b.preferredTool = (b.soundGroup == "wood") ? ToolType::Axe
                        : (b.soundGroup == "grass" || name.find("sand") != std::string::npos || name.find("mud") != std::string::npos ||
                           name.find("dirt") != std::string::npos || name.find("snow") != std::string::npos)
                              ? ToolType::Shovel
                              : ToolType::Pickaxe;
        b.hardness = 1.5f;
        b.resistance = 4.5f;
        b.dropItem = name;
        if (auto p = name.find("_wall_banner"); p != std::string::npos) {
            b.dropItem = name.substr(0, p) + "_banner";
        } else if (auto p = name.find("_wall_sign"); p != std::string::npos) {
            b.dropItem = name.substr(0, p) + "_sign";
        } else if (auto p = name.find("_wall_hanging_sign"); p != std::string::npos) {
            b.dropItem = name.substr(0, p) + "_hanging_sign";
        } else if (auto p = name.find("_wall_head"); p != std::string::npos) {
            b.dropItem = name.substr(0, p) + "_head";
        } else if (auto p = name.find("_wall_skull"); p != std::string::npos) {
            b.dropItem = name.substr(0, p) + "_skull";
        } else if (auto p = name.find("_wall_torch"); p != std::string::npos) {
            b.dropItem = name.substr(0, p) + "_torch";
        } else if (auto p = name.find("_wall_fan"); p != std::string::npos) {
            b.dropItem = name.substr(0, p) + "_fan";
        }

        bool isStairs = endsWith(name, "_stairs");
        bool isSlab   = endsWith(name, "_slab");
        bool isDoor   = endsWith(name, "_door");
        bool isAxis   = endsWith(name, "_log") || endsWith(name, "_wood") || endsWith(name, "_pillar") ||
                        endsWith(name, "_hyphae") || endsWith(name, "crimson_stem") || endsWith(name, "warped_stem") ||
                        name == "bone_block" || name == "polished_basalt" || name == "basalt" ||
                        name == "hay_block" || name == "ochre_froglight" || name == "verdant_froglight" ||
                        name == "pearlescent_froglight" || name == "muddy_mangrove_roots";
        bool isBanner = endsWith(name, "_banner") || endsWith(name, "_wall_banner");
        bool isSkull  = endsWith(name, "_head") || endsWith(name, "_wall_head") ||
                        endsWith(name, "_skull") || endsWith(name, "_wall_skull");
        bool isCopperChest = endsWith(name, "copper_chest");
        bool isCopperStatue = endsWith(name, "copper_golem_statue");
        bool isShulker = endsWith(name, "shulker_box");
        bool isStainedGlass = (name.find("stained_glass") != std::string::npos && !endsWith(name, "_pane")) ||
                              name == "tinted_glass" || name == "frosted_ice" ||
                              name == "slime_block" || name == "honey_block";
        bool isBed    = endsWith(name, "_bed");

        bool nonSolidPlant =
            endsWith(name, "_carpet") || endsWith(name, "_button") || endsWith(name, "_pressure_plate") ||
            endsWith(name, "_sapling") || name == "melon_stem" || name == "pumpkin_stem" ||
            endsWith(name, "_rail") || endsWith(name, "_candle") || endsWith(name, "_coral") ||
            endsWith(name, "_coral_fan") || endsWith(name, "_coral_wall_fan") ||
            endsWith(name, "_tulip") || endsWith(name, "_bush") || endsWith(name, "_roots") ||
            endsWith(name, "_sprouts") || endsWith(name, "_fungus") || endsWith(name, "_torch") ||
            endsWith(name, "_wall_torch") || endsWith(name, "_sign") || endsWith(name, "_wall_sign") ||
            endsWith(name, "_hanging_sign") || endsWith(name, "_wall_hanging_sign") ||
            endsWith(name, "_vines") || endsWith(name, "_vines_plant") ||
            isBanner || name == "tall_grass" || name == "short_grass" || name == "fern" ||
            name == "large_fern" || name == "wheat" || name == "carrots" || name == "potatoes" ||
            name == "beetroots" || name == "cocoa" || name == "lily_pad" || name == "moss_carpet" ||
            name == "pale_moss_carpet" || name == "soul_fire" || name == "comparator" ||
            name == "pointed_dripstone" || name == "sea_pickle" || name == "flower_pot" ||
            name == "rail" || name == "sugar_cane" || name == "bamboo_sapling" || name == "seagrass" ||
            name == "tall_seagrass" || name == "kelp" || name == "kelp_plant" || name == "glow_lichen" ||
            name == "sculk_vein" || name == "pink_petals" || name == "wildflowers" || name == "leaf_litter" ||
            name == "big_dripleaf_stem" || name == "small_dripleaf" || name == "spore_blossom" ||
            name == "twisting_vines" || name == "twisting_vines_plant" || name == "weeping_vines" ||
            name == "weeping_vines_plant" || name == "azalea" || name == "flowering_azalea" ||
            name == "cornflower" || name == "lily_of_the_valley" || name == "wither_rose" ||
            name == "oxeye_daisy" || name == "azure_bluet" || name == "allium" || name == "blue_orchid" ||
            name == "peony" || name == "rose_bush" || name == "lilac" || name == "sunflower" ||
            name == "pitcher_plant" || name == "torchflower" || name == "torchflower_crop" ||
            name == "pitcher_crop" || name == "open_eyeblossom" || name == "closed_eyeblossom" ||
            name == "bush" || name == "cactus_flower" || name == "short_dry_grass" || name == "tall_dry_grass" ||
            name == "frogspawn" || name == "light" || name == "structure_void" || name == "bubble_column" ||
            name == "end_gateway" || name == "scaffolding" ||
            name.rfind("potted_", 0) == 0 || name.rfind("attached_", 0) == 0;

        b.solid = !nonSolidPlant;
        b.replaceable = (name == "tall_grass" || name == "short_grass" || name == "fern" || name == "large_fern" ||
                         name == "soul_fire" || name == "short_dry_grass" || name == "tall_dry_grass" ||
                         name == "bubble_column" || name == "light" || name == "structure_void");

        bool cutoutOrPartial = isStairs || isSlab || isDoor || isBed || isBanner || isSkull || isCopperChest ||
                               isCopperStatue || !b.solid ||
                               endsWith(name, "_fence") || endsWith(name, "_fence_gate") || endsWith(name, "_wall") ||
                               endsWith(name, "_trapdoor") || endsWith(name, "_leaves") || endsWith(name, "_pane") ||
                               endsWith(name, "_cauldron") || endsWith(name, "_anvil") || endsWith(name, "_grate") ||
                               endsWith(name, "_chain") || endsWith(name, "_lantern") || endsWith(name, "_campfire") ||
                               endsWith(name, "_bud") || endsWith(name, "_egg") || endsWith(name, "_candle_cake") ||
                               name == "bell" || name == "campfire" || name == "brewing_stand" || name == "grindstone" ||
                               name == "lectern" || name == "stonecutter" || name == "hopper" ||
                               name == "iron_chain" || name == "piston_head" || name == "moving_piston" ||
                               name == "decorated_pot" || name == "conduit" || name == "composter" ||
                               name == "sculk_sensor" || name == "calibrated_sculk_sensor" || name == "sculk_shrieker" ||
                               name == "dirt_path" || name == "farmland" || name == "powder_snow" ||
                               name == "daylight_detector" || name == "enchanting_table" || name == "end_rod" ||
                               name == "lightning_rod" || name == "dragon_egg" || name == "cake" ||
                               name == "bamboo" || name == "chorus_flower" || name == "chorus_plant" ||
                               name == "mangrove_roots" || name == "heavy_core" || name == "amethyst_cluster" ||
                               name == "trial_spawner" || name == "vault" || name == "barrier" ||
                               name == "big_dripleaf" || name == "sniffer_egg" || name == "iron_bars" ||
                               name == "copper_bars" || name.find("copper_bars") != std::string::npos ||
                               name == "beacon" || name == "respawn_anchor" || name == "cactus";

        b.opaque = !cutoutOrPartial && !isStainedGlass;
        b.layer = isStainedGlass ? RenderLayer::Translucent : (cutoutOrPartial ? RenderLayer::Cutout : RenderLayer::Opaque);
        b.cullSameType = isStainedGlass;
        b.lightFilter = b.opaque ? 15 : ((isStairs || isSlab) ? 1 : 0);

        if (name == "sea_lantern" || name == "shroomlight" || name == "ochre_froglight" ||
            name == "verdant_froglight" || name == "pearlescent_froglight" || name == "beacon" ||
            name == "conduit" || name == "end_gateway" || name == "campfire" || name == "respawn_anchor" ||
            name == "lantern" || endsWith(name, "copper_lantern") || name == "jack_o_lantern" ||
            name == "light" || name == "sea_pickle" || name.find("copper_bulb") != std::string::npos) {
            b.lightEmit = 15;
        } else if (name == "end_rod" || name == "copper_torch" || name == "copper_wall_torch" ||
                   name == "cave_vines" || name == "cave_vines_plant") {
            b.lightEmit = 14;
        } else if (name == "soul_lantern" || name == "soul_campfire" || name == "soul_torch" ||
                   name == "soul_wall_torch" || name == "soul_fire" || name == "crying_obsidian") {
            b.lightEmit = 10;
        } else if (name == "redstone_torch" || name == "redstone_wall_torch" || name == "candle" ||
                   endsWith(name, "_candle") || name == "glow_lichen" || name == "enchanting_table" ||
                   name == "sculk_catalyst" || name == "vault") {
            b.lightEmit = 7;
        } else if (name == "amethyst_cluster" || name == "trial_spawner") {
            b.lightEmit = 5;
        } else if (name == "magma_block") {
            b.lightEmit = 3;
        } else if (name == "brown_mushroom") {
            b.lightEmit = 1;
        }

        if (name == "spruce_leaves") b.tint = TintType::Spruce;
        else if (name == "birch_leaves") b.tint = TintType::Birch;
        else if (endsWith(name, "_leaves") && name != "cherry_leaves" && name != "pale_oak_leaves" &&
                 name != "azalea_leaves" && name != "flowering_azalea_leaves") {
            b.tint = TintType::Foliage;
        } else if (name == "tall_grass" || name == "short_grass" || name == "fern" ||
                   name == "large_fern" || name == "sugar_cane" || name == "bush") {
            b.tint = TintType::Grass;
        } else if (name == "lily_pad" || name == "vine") {
            b.tint = TintType::Foliage;
        }

        b.useFlatItemIcon = isDoor || endsWith(name, "_sign") || endsWith(name, "_hanging_sign") ||
                            isBanner || name == "campfire" || name == "soul_campfire" ||
                            endsWith(name, "lantern") || endsWith(name, "chain") ||
                            name == "brewing_stand" || name == "cauldron" || name == "hopper" ||
                            name == "flower_pot" || name == "cake" || endsWith(name, "_candle") ||
                            name == "bamboo" || name == "sugar_cane" || name == "kelp" ||
                            name == "comparator" || name == "bell" || name == "pointed_dripstone" ||
                            name == "turtle_egg" || name == "sniffer_egg" || endsWith(name, "_torch") ||
                            endsWith(name, "_sapling") || endsWith(name, "_coral") ||
                            endsWith(name, "_coral_fan") || name == "lily_pad" ||
                            name == "seagrass" || name == "barrier" || name == "light" || name == "structure_void";

        if (isAxis) {
            b.placement = PlacementType::Axis;
            b.variantCount = 3;
            b.variantModels[0] = models.loadBlockStateVariant(name, "axis=y");
            b.variantModels[1] = models.loadBlockStateVariant(name, "axis=x");
            b.variantModels[2] = models.loadBlockStateVariant(name, "axis=z");
        } else if (isSlab) {
            b.placement = PlacementType::Slab;
            b.variantCount = 3;
            b.variantModels[0] = models.loadBlockStateVariant(name, "type=bottom");
            b.variantModels[1] = models.loadBlockStateVariant(name, "type=top");
            b.variantModels[2] = models.loadBlockStateVariant(name, "type=double");
        } else if (isDoor) {
            b.placement = PlacementType::Door;
            b.variantCount = 8;
            const char* dirs[4] = {"north", "south", "west", "east"};
            for (int d = 0; d < 4; ++d) {
                b.variantModels[d] = models.loadBlockStateVariant(name, std::string("facing=") + dirs[d] + ",half=lower,open=false");
                b.variantModels[4 + d] = models.loadBlockStateVariant(name, std::string("facing=") + dirs[d] + ",half=upper,open=false");
            }
        } else if (isStairs) {
            b.placement = PlacementType::Facing4;
            b.variantCount = 8;
            const char* dirs[4] = {"north", "south", "west", "east"};
            for (int d = 0; d < 4; ++d) {
                b.variantModels[d] = models.loadBlockStateVariant(name, std::string("facing=") + dirs[d] + ",half=bottom,shape=straight");
                b.variantModels[4 + d] = models.loadBlockStateVariant(name, std::string("facing=") + dirs[d] + ",half=top,shape=straight");
            }
        } else if (isBed || endsWith(name, "_wall_sign") || endsWith(name, "_glazed_terracotta") ||
                   name == "barrel" || name == "blast_furnace" || name == "smoker" || name == "loom" ||
                   name == "lectern" || name == "stonecutter" || endsWith(name, "_wall_torch")) {
            b.placement = PlacementType::Facing4;
            b.variantCount = 4;
            std::string suffix = isBed ? ",part=foot" : "";
            const char* dirs[4] = {"north", "south", "west", "east"};
            for (int d = 0; d < 4; ++d) {
                b.variantModels[d] = models.loadBlockStateVariant(name, std::string("facing=") + dirs[d] + suffix);
            }
        } else if (isBanner) {
            size_t cutPos = endsWith(name, "_wall_banner") ? (name.size() - std::string("_wall_banner").size())
                                                           : (name.size() - std::string("_banner").size());
            std::string color = name.substr(0, cutPos);
            int wTex = atlas.registerTexture("block/" + color + "_wool");
            if (wTex == 0) wTex = atlas.registerTexture("block/white_wool");
            int woodTex = atlas.registerTexture("block/oak_planks");
            BakedModel bm = makeBoxModel({0.4375f, 0.0f, 0.4375f}, {0.5625f, 1.0f, 0.5625f}, woodTex, woodTex, woodTex, 1);
            BakedModel bar = makeBoxModel({0.0625f, 0.90f, 0.4375f}, {0.9375f, 0.98f, 0.5625f}, woodTex, woodTex, woodTex, 1);
            BakedModel cloth = makeBoxModel({0.125f, 0.0625f, 0.46f}, {0.875f, 0.90f, 0.54f}, wTex, wTex, wTex, 1);
            for (auto& q : bar.quads) bm.quads.push_back(q);
            for (auto& q : cloth.quads) bm.quads.push_back(q);
            bm.particleLayer = wTex;
            bm.isFullCube = false;
            b.variantCount = 1;
            b.variantModels[0] = std::move(bm);
        } else if (isCopperChest) {
            std::string sheet = "entity/chest/copper";
            if (name.find("exposed") != std::string::npos) sheet = "entity/chest/copper_exposed";
            else if (name.find("weathered") != std::string::npos) sheet = "entity/chest/copper_weathered";
            else if (name.find("oxidized") != std::string::npos) sheet = "entity/chest/copper_oxidized";
            b.placement = PlacementType::Facing4;
            b.variantCount = 4;
            for (int d = 0; d < 4; ++d) {
                b.variantModels[d] = makeChestModel(atlas, sheet, d);
            }
        } else if (isShulker) {
            std::string sheet = "entity/shulker/shulker";
            if (name != "shulker_box") {
                size_t pos = name.rfind("_shulker_box");
                if (pos != std::string::npos) {
                    sheet = "entity/shulker/shulker_" + name.substr(0, pos);
                }
            }
            b.variantCount = 1;
            b.variantModels[0] = makeShulkerModel(atlas, sheet);
        } else if (isCopperStatue) {
            std::string tex = "block/copper_block";
            if (name.find("exposed") != std::string::npos) tex = "block/exposed_copper";
            else if (name.find("weathered") != std::string::npos) tex = "block/weathered_copper";
            else if (name.find("oxidized") != std::string::npos) tex = "block/oxidized_copper";
            int l = atlas.registerTexture(tex);
            b.variantCount = 1;
            b.variantModels[0] = makeBoxModel({0.25f, 0.0f, 0.25f}, {0.75f, 0.875f, 0.75f}, l, l, l, 1);
        } else if (name == "decorated_pot") {
            b.variantCount = 1;
            b.variantModels[0] = makeBoxModel({0.125f, 0.0f, 0.125f}, {0.875f, 1.0f, 0.875f}, potLayer, potLayer, potLayer, 1);
        } else if (name == "conduit") {
            b.variantCount = 1;
            b.variantModels[0] = makeBoxModel({0.3125f, 0.3125f, 0.3125f}, {0.6875f, 0.6875f, 0.6875f}, conduitLayer, conduitLayer, conduitLayer, 1);
        } else if (name == "end_gateway") {
            int epLayer = atlas.registerTexture("entity/end_portal/end_portal");
            b.variantCount = 1;
            b.variantModels[0] = makeCubeModel(epLayer);
        } else if (isSkull) {
            std::string texSheet = "entity/skeleton/skeleton";
            if (name.rfind("wither_skeleton", 0) == 0) texSheet = "entity/skeleton/wither_skeleton";
            else if (name.rfind("zombie", 0) == 0) texSheet = "entity/zombie/zombie";
            else if (name.rfind("creeper", 0) == 0) texSheet = "entity/creeper/creeper";
            else if (name.rfind("piglin", 0) == 0) texSheet = "entity/piglin/piglin";
            else if (name.rfind("player", 0) == 0) texSheet = "entity/player/wide/steve";
            else if (name.rfind("dragon", 0) == 0) texSheet = "entity/enderdragon/dragon";
            b.variantCount = 1;
            if (name.rfind("dragon", 0) == 0) {
                b.variantModels[0] = makeBoxModel({0.25f, 0.0f, 0.25f}, {0.75f, 0.5f, 0.75f}, dragLayer, dragLayer, dragLayer, 1);
            } else {
                b.variantModels[0] = makeSkullModel(atlas, texSheet);
            }
        } else if (name == "moving_piston") {
            int pTex = atlas.registerTexture("block/piston_side");
            b.variantCount = 1;
            b.variantModels[0] = makeCubeModel(pTex);
        } else if (name == "barrier" || name == "light" || name == "structure_void") {
            int iTex = atlas.registerTexture("item/" + name);
            if (iTex == 0) iTex = atlas.registerTexture("item/barrier");
            b.variantCount = 1;
            b.variantModels[0] = makeBoxModel({0.25f, 0.25f, 0.25f}, {0.75f, 0.75f, 0.75f}, iTex, iTex, iTex, 1);
        } else if (name == "tall_grass" || name == "large_fern" || name == "sunflower" ||
                   name == "lilac" || name == "rose_bush" || name == "peony" ||
                   name == "tall_seagrass" || name == "pitcher_plant") {
            b.variantCount = 2;
            b.variantModels[0] = models.loadBlockStateVariant(name, "half=lower");
            b.variantModels[1] = models.loadBlockStateVariant(name, "half=upper");
        } else if (name == "pointed_dripstone") {
            b.variantCount = 8;
            b.variantModels[0] = models.loadBlockStateVariant(name, "thickness=tip,vertical_direction=down");
            b.variantModels[1] = models.loadBlockStateVariant(name, "thickness=frustum,vertical_direction=down");
            b.variantModels[2] = models.loadBlockStateVariant(name, "thickness=middle,vertical_direction=down");
            b.variantModels[3] = models.loadBlockStateVariant(name, "thickness=base,vertical_direction=down");
            b.variantModels[4] = models.loadBlockStateVariant(name, "thickness=tip,vertical_direction=up");
            b.variantModels[5] = models.loadBlockStateVariant(name, "thickness=frustum,vertical_direction=up");
            b.variantModels[6] = models.loadBlockStateVariant(name, "thickness=middle,vertical_direction=up");
            b.variantModels[7] = models.loadBlockStateVariant(name, "thickness=base,vertical_direction=up");
        } else if (name == "red_mushroom_block" || name == "brown_mushroom_block" || name == "mushroom_stem") {
            int mTex = atlas.registerTexture("block/" + name);
            b.variantCount = 1;
            b.variantModels[0] = makeCubeModel(mTex);
        } else {
            b.variantCount = 1;
            std::string varHint;
            if (name == "wheat" || name == "carrots" || name == "potatoes") varHint = "age=7";
            else if (name == "beetroots" || name == "nether_wart" || name == "sweet_berry_bush") varHint = "age=3";
            else if (name == "cave_vines" || name == "cave_vines_plant") varHint = "berries=true";
            else if (name == "farmland") varHint = "moisture=7";
            else if (name == "water_cauldron") varHint = "level=3";
            b.variantModels[0] = models.loadBlockStateVariant(name, varHint);
        }

        // Guard against any missing texture or empty model in exotic blockstate JSONs
        if (b.variantModels[0].quads.empty() || b.variantModels[0].quads[0].textureLayer == 0) {
            int fb = models.extractModelTextureLayer("block/" + name);
            if (fb == 0) fb = atlas.registerTexture("block/" + name);
            if (fb == 0) fb = atlas.registerTexture("item/" + name);
            if (fb == 0) fb = b.variantModels[0].particleLayer;
            if (fb == 0) fb = blocks_[Blocks::Stone].iconTexLayer;
            b.variantModels[0] = makeCubeModel(fb);
            b.variantCount = 1;
        }
        for (int v = 0; v < b.variantCount; ++v) {
            if (b.variantModels[v].quads.empty()) b.variantModels[v] = b.variantModels[0];
            for (auto& q : b.variantModels[v].quads) {
                if (q.textureLayer == 0) {
                    q.textureLayer = (b.variantModels[0].particleLayer != 0) ? b.variantModels[0].particleLayer : blocks_[Blocks::Stone].iconTexLayer;
                }
            }
        }
        b.iconTexLayer = b.variantModels[0].particleLayer ? b.variantModels[0].particleLayer : b.variantModels[0].quads[0].textureLayer;
        nameToBlock_[name] = newId;
    }
}

void BlockRegistry::addItem(ItemDef def, TextureAtlas& atlas, const std::string& customTex) {
    if (!customTex.empty()) {
        def.texLayer = atlas.registerTexture(customTex);
    } else if (def.placesBlock != Blocks::Air) {
        const auto& b = blocks_[def.placesBlock];
        int itemTex = atlas.registerTexture("item/" + def.id);
        if (itemTex != 0 && b.useFlatItemIcon) {
            def.texLayer = itemTex;
        } else {
            def.texLayer = b.iconTexLayer;
        }
    } else {
        def.texLayer = atlas.registerTexture("item/" + def.id);
    }
    orderedItems_.push_back(def.id);
    items_[def.id] = std::move(def);
}

BlockID BlockRegistry::registerCustomBlock(BlockDef def, int texLayer, bool registerBlockItem, TextureAtlas* atlas) {
    if (def.name.empty()) return Blocks::Air;
    auto ex = nameToBlock_.find(def.name);
    if (ex != nameToBlock_.end()) return ex->second;

    BlockID newId = static_cast<BlockID>(blocks_.size());
    def.id = newId;
    if (def.langKey.empty()) def.langKey = def.name;
    if (def.dropItem.empty()) def.dropItem = def.name;
    def.iconTexLayer = texLayer;
    def.variantCount = 1;
    def.variantModels[0] = makeCubeModel(texLayer, -1);
    def.variantModels[0].isFullCube = def.opaque;
    std::string blockName = def.name;
    std::string langKey = def.langKey;
    blocks_.push_back(std::move(def));
    nameToBlock_[blockName] = newId;

    if (registerBlockItem && items_.find(blockName) == items_.end()) {
        ItemDef item;
        item.id = blockName;
        item.langKey = langKey;
        item.placesBlock = newId;
        item.maxStack = 64;
        item.category = "Building";
        item.texLayer = texLayer;
        (void)atlas;
        orderedItems_.push_back(item.id);
        items_[item.id] = std::move(item);
    }
    return newId;
}

void BlockRegistry::registerCustomItem(ItemDef def, int texLayer) {
    if (def.id.empty()) return;
    if (items_.find(def.id) != items_.end()) return;
    if (def.langKey.empty()) def.langKey = def.id;
    def.texLayer = texLayer;
    orderedItems_.push_back(def.id);
    items_[def.id] = std::move(def);
}

void BlockRegistry::registerAllItems(TextureAtlas& atlas, ModelLoader& models) {
    // 1. Register key placeable blocks as items (keeping Creative clean of internal stems/potted placeholders)
    for (BlockID id = 1; id < static_cast<BlockID>(blocks_.size()); ++id) {
        const auto& b = blocks_[id];
        if (b.name.empty() || id == Blocks::Fire || id == Blocks::NetherPortal || id == Blocks::EndPortal ||
            id == Blocks::WallTorch || id == Blocks::Tripwire || id == Blocks::PottedRedMushroom ||
            b.name.rfind("potted_", 0) == 0 || b.name.rfind("attached_", 0) == 0 ||
            b.name == "soul_fire" || b.name == "redstone_wall_torch" || b.name == "piston_head" ||
            b.name == "melon_stem" || b.name == "pumpkin_stem" || b.name == "water_cauldron" ||
            b.name.find("_wall_sign") != std::string::npos || b.name.find("_wall_banner") != std::string::npos ||
            b.name == "tall_grass" || b.name == "large_fern" || b.name == "wheat") {
            continue;
        }
        ItemDef item;
        item.id = b.name;
        item.langKey = b.langKey;
        item.placesBlock = id;
        item.maxStack = 64;
        item.category = (b.tint != TintType::None || id == Blocks::CherryLeaves || id == Blocks::Sand ||
                         id == Blocks::Dandelion || id == Blocks::Poppy || id == Blocks::Cactus ||
                         id == Blocks::Water || id == Blocks::Lava || id == Blocks::CrimsonNylium ||
                         id == Blocks::WarpedNylium || id == Blocks::EndStone || id == Blocks::ChorusFlower)
                            ? "Nature"
                            : "Building";
        addItem(std::move(item), atlas);
    }

    // 2. Tools & Weapons
    auto regTool = [&](const std::string& id, ToolType tt, int tier, float speed, float dmg) {
        ItemDef item;
        item.id = id;
        item.langKey = "item.minecraft." + id;
        item.maxStack = 1;
        item.toolType = tt;
        item.toolTier = tier;
        item.miningSpeed = speed;
        item.attackDamage = dmg;
        item.category = "Tools";
        addItem(std::move(item), atlas);
    };
    regTool("wooden_pickaxe", ToolType::Pickaxe, 1, 2.2f, 2.0f);
    regTool("wooden_axe", ToolType::Axe, 1, 2.2f, 3.0f);
    regTool("wooden_shovel", ToolType::Shovel, 1, 2.2f, 1.5f);
    regTool("wooden_sword", ToolType::Sword, 1, 1.5f, 4.0f);

    regTool("stone_pickaxe", ToolType::Pickaxe, 2, 4.0f, 3.0f);
    regTool("stone_axe", ToolType::Axe, 2, 4.0f, 4.5f);
    regTool("stone_shovel", ToolType::Shovel, 2, 4.0f, 2.5f);
    regTool("stone_sword", ToolType::Sword, 2, 1.5f, 5.0f);

    regTool("iron_pickaxe", ToolType::Pickaxe, 3, 6.0f, 4.0f);
    regTool("iron_axe", ToolType::Axe, 3, 6.0f, 5.5f);
    regTool("iron_shovel", ToolType::Shovel, 3, 6.0f, 3.5f);
    regTool("iron_sword", ToolType::Sword, 3, 1.5f, 6.0f);

    regTool("diamond_pickaxe", ToolType::Pickaxe, 4, 8.5f, 5.0f);
    regTool("diamond_axe", ToolType::Axe, 4, 8.5f, 6.5f);
    regTool("diamond_shovel", ToolType::Shovel, 4, 8.5f, 4.5f);
    regTool("diamond_sword", ToolType::Sword, 4, 1.5f, 7.5f);

    regTool("shears", ToolType::Shears, 2, 5.0f, 1.0f);
    regTool("flint_and_steel", ToolType::None, 0, 1.0f, 1.0f);
    {
        auto regBucket = [&](const std::string& id, int maxStk) {
            ItemDef item;
            item.id = id;
            item.langKey = "item.minecraft." + id;
            item.maxStack = maxStk;
            item.category = "Tools";
            addItem(std::move(item), atlas);
        };
        regBucket("bucket", 16);
        regBucket("water_bucket", 1);
        regBucket("lava_bucket", 1);
        regBucket("map", 64);
        regBucket("filled_map", 64);
    }
    {
        ItemDef shield;
        shield.id = "shield";
        shield.langKey = "item.minecraft.shield";
        shield.maxStack = 1;
        shield.category = "Tools";
        int shieldIcon = atlas.registerCenteredRegionTile("item/shield_icon", "entity/shield/shield_base_nopattern",
                                                        1, 1, 12, 22, 9, 15);
        if (shieldIcon != 0) {
            registerCustomItem(std::move(shield), shieldIcon);
        } else {
            addItem(std::move(shield), atlas, "gui/sprites/container/slot/shield");
        }
    }

    // 2.5 Armor sets (Leather, Chainmail, Copper, Iron, Golden, Diamond, Netherite)
    auto regArmor = [&](const std::string& id, ArmorSlot slot, int def, const std::string& mat) {
        ItemDef item;
        item.id = id;
        item.langKey = "item.minecraft." + id;
        item.maxStack = 1;
        item.armorSlot = slot;
        item.armorDefense = def;
        item.armorMaterial = mat;
        item.category = "Tools";
        addItem(std::move(item), atlas);
    };
    regArmor("leather_helmet",     ArmorSlot::Helmet,     1, "leather");
    regArmor("leather_chestplate", ArmorSlot::Chestplate, 3, "leather");
    regArmor("leather_leggings",   ArmorSlot::Leggings,   2, "leather");
    regArmor("leather_boots",      ArmorSlot::Boots,      1, "leather");

    regArmor("chainmail_helmet",     ArmorSlot::Helmet,     2, "chainmail");
    regArmor("chainmail_chestplate", ArmorSlot::Chestplate, 5, "chainmail");
    regArmor("chainmail_leggings",   ArmorSlot::Leggings,   4, "chainmail");
    regArmor("chainmail_boots",      ArmorSlot::Boots,      1, "chainmail");

    regArmor("copper_helmet",     ArmorSlot::Helmet,     2, "copper");
    regArmor("copper_chestplate", ArmorSlot::Chestplate, 4, "copper");
    regArmor("copper_leggings",   ArmorSlot::Leggings,   3, "copper");
    regArmor("copper_boots",      ArmorSlot::Boots,      1, "copper");

    regArmor("iron_helmet",     ArmorSlot::Helmet,     2, "iron");
    regArmor("iron_chestplate", ArmorSlot::Chestplate, 6, "iron");
    regArmor("iron_leggings",   ArmorSlot::Leggings,   5, "iron");
    regArmor("iron_boots",      ArmorSlot::Boots,      2, "iron");

    regArmor("golden_helmet",     ArmorSlot::Helmet,     2, "gold");
    regArmor("golden_chestplate", ArmorSlot::Chestplate, 5, "gold");
    regArmor("golden_leggings",   ArmorSlot::Leggings,   3, "gold");
    regArmor("golden_boots",      ArmorSlot::Boots,      1, "gold");

    regArmor("diamond_helmet",     ArmorSlot::Helmet,     3, "diamond");
    regArmor("diamond_chestplate", ArmorSlot::Chestplate, 8, "diamond");
    regArmor("diamond_leggings",   ArmorSlot::Leggings,   6, "diamond");
    regArmor("diamond_boots",      ArmorSlot::Boots,      3, "diamond");

    regArmor("netherite_helmet",     ArmorSlot::Helmet,     3, "netherite");
    regArmor("netherite_chestplate", ArmorSlot::Chestplate, 8, "netherite");
    regArmor("netherite_leggings",   ArmorSlot::Leggings,   6, "netherite");
    regArmor("netherite_boots",      ArmorSlot::Boots,      3, "netherite");

    // 3. Resources, Ender items & Materials
    auto regMat = [&](const std::string& id, const std::string& cat = "Resources", int food = 0, int maxStk = 64) {
        ItemDef item;
        item.id = id;
        item.langKey = "item.minecraft." + id;
        item.foodRestore = food;
        item.maxStack = maxStk;
        item.category = cat;
        addItem(std::move(item), atlas);
    };
    regMat("ender_eye", "Tools");
    regMat("ender_pearl", "Tools", 0, 16);
    regMat("stick");
    regMat("coal");
    regMat("charcoal");
    regMat("raw_iron");
    regMat("raw_copper");
    regMat("raw_gold");
    regMat("iron_ingot");
    regMat("copper_ingot");
    regMat("gold_ingot");
    regMat("diamond");
    regMat("emerald");
    regMat("quartz");
    regMat("netherite_scrap");
    regMat("blaze_rod");
    regMat("blaze_powder");
    regMat("ghast_tear");
    regMat("redstone");
    regMat("lapis_lazuli");
    regMat("gunpowder");
    regMat("bone");
    regMat("string");
    regMat("feather");
    regMat("leather");
    regMat("paper");
    regMat("book");
    regMat("brick");
    regMat("flint");

    // 4. Food
    regMat("apple", "Food", 4);
    regMat("bread", "Food", 5);
    regMat("porkchop", "Food", 3);
    regMat("cooked_porkchop", "Food", 8);
    regMat("beef", "Food", 3);
    regMat("cooked_beef", "Food", 8);
    regMat("chicken", "Food", 2);
    regMat("cooked_chicken", "Food", 6);
    regMat("melon_slice", "Food", 2);
    regMat("golden_apple", "Food", 10);

    // 5. Music Discs (all iconic discs!)
    const char* discs[] = {
        "13", "cat", "blocks", "chirp", "far", "mall", "mellohi", "stal",
        "strad", "ward", "11", "wait", "otherside", "5", "pigstep", "relic",
        "creator", "creator_music_box", "precipice", "tears", "lava_chicken"
    };
    for (const char* d : discs) {
        ItemDef item;
        item.id = std::string("music_disc_") + d;
        item.langKey = "item.minecraft." + item.id;
        item.maxStack = 1;
        item.musicDiscSound = std::string("records/") + d;
        item.category = "Discs";
        addItem(std::move(item), atlas);
    }

    // 6. Auto-register ALL remaining Mojang items from resources/assets/minecraft/items/*.json
    auto endsWith = [](const std::string& s, const std::string& suf) {
        return s.size() >= suf.size() && s.compare(s.size() - suf.size(), suf.size(), suf) == 0;
    };
    auto startsWith = [](const std::string& s, const std::string& pre) {
        return s.size() >= pre.size() && s.compare(0, pre.size(), pre) == 0;
    };

    std::filesystem::path itemsDir = models.assetsDir() / "items";
    if (std::filesystem::is_directory(itemsDir)) {
        std::vector<std::string> allItemIds;
        allItemIds.reserve(1750);
        for (const auto& entry : std::filesystem::directory_iterator(itemsDir)) {
            if (!entry.is_regular_file() || entry.path().extension() != ".json") continue;
            std::string iid = entry.path().stem().string();
            if (iid == "air") continue;
            allItemIds.push_back(std::move(iid));
        }
        std::sort(allItemIds.begin(), allItemIds.end());

        for (const std::string& iid : allItemIds) {
            auto existingIt = items_.find(iid);
            if (existingIt != items_.end()) {
                if (existingIt->second.texLayer == 0) {
                    existingIt->second.texLayer = models.extractItemJsonTextureLayer(iid);
                }
                continue;
            }

            ItemDef item;
            item.id = iid;
            BlockID mappedBlock = Blocks::Air;
            auto bIt = nameToBlock_.find(iid);
            if (bIt != nameToBlock_.end() && bIt->second != Blocks::Air) {
                mappedBlock = bIt->second;
            }
            item.placesBlock = mappedBlock;
            item.langKey = (mappedBlock != Blocks::Air) ? blocks_[mappedBlock].langKey : ("item.minecraft." + iid);

            int layer = models.extractItemJsonTextureLayer(iid);
            if (mappedBlock != Blocks::Air) {
                const auto& b = blocks_[mappedBlock];
                if (!b.useFlatItemIcon && b.iconTexLayer != 0) {
                    item.texLayer = b.iconTexLayer;
                } else {
                    item.texLayer = (layer != 0) ? layer : b.iconTexLayer;
                }
            } else {
                item.texLayer = layer;
            }
            if (item.texLayer == 0) item.texLayer = blocks_[Blocks::Stone].iconTexLayer;

            // Assign authentic tool, armor, food, music disc, stack size, and creative category
            int tier = 1;
            float speed = 2.0f;
            float baseDmg = 2.0f;
            if (startsWith(iid, "stone_")) { tier = 2; speed = 4.0f; baseDmg = 3.0f; }
            else if (startsWith(iid, "copper_")) { tier = 2; speed = 5.0f; baseDmg = 3.5f; }
            else if (startsWith(iid, "iron_")) { tier = 3; speed = 6.0f; baseDmg = 4.0f; }
            else if (startsWith(iid, "golden_")) { tier = 2; speed = 12.0f; baseDmg = 2.5f; }
            else if (startsWith(iid, "diamond_")) { tier = 4; speed = 8.5f; baseDmg = 5.0f; }
            else if (startsWith(iid, "netherite_")) { tier = 5; speed = 9.5f; baseDmg = 6.0f; }

            bool isToolOrWeapon = false;
            if (endsWith(iid, "_pickaxe")) {
                item.toolType = ToolType::Pickaxe; item.toolTier = tier; item.miningSpeed = speed;
                item.attackDamage = baseDmg; item.maxStack = 1; isToolOrWeapon = true;
            } else if (endsWith(iid, "_axe")) {
                item.toolType = ToolType::Axe; item.toolTier = tier; item.miningSpeed = speed;
                item.attackDamage = baseDmg + 1.5f; item.maxStack = 1; isToolOrWeapon = true;
            } else if (endsWith(iid, "_shovel")) {
                item.toolType = ToolType::Shovel; item.toolTier = tier; item.miningSpeed = speed;
                item.attackDamage = baseDmg - 0.5f; item.maxStack = 1; isToolOrWeapon = true;
            } else if (endsWith(iid, "_hoe")) {
                item.toolType = ToolType::None; item.toolTier = tier; item.miningSpeed = speed;
                item.attackDamage = 1.0f; item.maxStack = 1; isToolOrWeapon = true;
            } else if (endsWith(iid, "_sword")) {
                item.toolType = ToolType::Sword; item.toolTier = tier; item.miningSpeed = 1.5f;
                item.attackDamage = baseDmg + 2.0f; item.maxStack = 1; isToolOrWeapon = true;
            } else if (endsWith(iid, "_spear") || iid == "mace" || iid == "trident" ||
                       iid == "bow" || iid == "crossbow") {
                item.toolType = ToolType::Sword; item.toolTier = std::max(tier, 3);
                item.attackDamage = (iid == "mace" || iid == "trident") ? 8.0f : (baseDmg + 2.0f);
                item.maxStack = 1; isToolOrWeapon = true;
            } else if (iid == "fishing_rod" || iid == "brush" || iid == "spyglass" ||
                       iid == "carrot_on_a_stick" || iid == "warped_fungus_on_a_stick") {
                item.maxStack = 1; isToolOrWeapon = true;
            }

            if (endsWith(iid, "_helmet") || iid == "turtle_helmet") {
                item.armorSlot = ArmorSlot::Helmet; item.maxStack = 1; isToolOrWeapon = true;
                item.armorMaterial = startsWith(iid, "netherite_") ? "netherite" : (iid == "turtle_helmet" ? "turtle" : "iron");
                item.armorDefense = (item.armorMaterial == "netherite") ? 3 : 2;
            } else if (endsWith(iid, "_chestplate") || iid == "elytra") {
                item.armorSlot = ArmorSlot::Chestplate; item.maxStack = 1; isToolOrWeapon = true;
                item.armorMaterial = startsWith(iid, "netherite_") ? "netherite" : "iron";
                item.armorDefense = (iid == "elytra") ? 0 : (item.armorMaterial == "netherite" ? 8 : 5);
            } else if (endsWith(iid, "_leggings")) {
                item.armorSlot = ArmorSlot::Leggings; item.maxStack = 1; isToolOrWeapon = true;
                item.armorMaterial = startsWith(iid, "netherite_") ? "netherite" : "iron";
                item.armorDefense = (item.armorMaterial == "netherite") ? 6 : 4;
            } else if (endsWith(iid, "_boots")) {
                item.armorSlot = ArmorSlot::Boots; item.maxStack = 1; isToolOrWeapon = true;
                item.armorMaterial = startsWith(iid, "netherite_") ? "netherite" : "iron";
                item.armorDefense = (item.armorMaterial == "netherite") ? 3 : 1;
            }

            if (startsWith(iid, "music_disc_")) {
                item.maxStack = 1;
                item.musicDiscSound = "records/" + iid.substr(11);
                item.category = "Discs";
            } else if (isToolOrWeapon) {
                item.category = "Tools";
            } else if (endsWith(iid, "_bucket") || endsWith(iid, "_harness") || endsWith(iid, "_boat") ||
                       endsWith(iid, "_chest_boat") || endsWith(iid, "_raft") || endsWith(iid, "_chest_raft") ||
                       endsWith(iid, "_minecart") || endsWith(iid, "_horse_armor") || endsWith(iid, "_nautilus_armor") ||
                       endsWith(iid, "_wolf_armor") || endsWith(iid, "_bundle") || iid == "bundle" ||
                       iid == "saddle" || iid == "totem_of_undying" || iid == "enchanted_book" ||
                       iid == "writable_book" || iid == "written_book" || iid == "goat_horn" ||
                       endsWith(iid, "_banner_pattern") || iid == "milk_bucket" || iid == "potion" ||
                       iid == "splash_potion" || iid == "lingering_potion" || endsWith(iid, "_bed") ||
                       endsWith(iid, "shulker_box") || iid == "cake") {
                item.maxStack = 1;
                item.category = (mappedBlock != Blocks::Air) ? "Building" : "Tools";
            } else if (iid == "egg" || iid == "brown_egg" || iid == "blue_egg" || iid == "snowball" ||
                       iid == "ender_pearl" || iid == "honey_bottle" || iid == "wind_charge" ||
                       endsWith(iid, "_sign") || endsWith(iid, "_hanging_sign") || endsWith(iid, "_banner") ||
                       iid == "armor_stand") {
                item.maxStack = 16;
            }

            // Food properties
            if (iid == "enchanted_golden_apple" || iid == "golden_carrot" || iid == "cooked_mutton" ||
                iid == "cooked_salmon" || iid == "mushroom_stew" || iid == "rabbit_stew" ||
                iid == "beetroot_soup" || iid == "suspicious_stew" || iid == "pumpkin_pie" ||
                iid == "baked_potato" || iid == "cooked_cod" || iid == "cooked_rabbit") {
                item.foodRestore = 6;
                item.category = "Food";
                if (endsWith(iid, "_stew") || endsWith(iid, "_soup")) item.maxStack = 1;
            } else if (iid == "carrot" || iid == "potato" || iid == "beetroot" || iid == "dried_kelp" ||
                       iid == "sweet_berries" || iid == "glow_berries" || iid == "chorus_fruit" ||
                       iid == "cookie" || iid == "honey_bottle" || iid == "cod" || iid == "salmon" ||
                       iid == "tropical_fish" || iid == "pufferfish" || iid == "mutton" || iid == "rabbit" ||
                       iid == "rotten_flesh" || iid == "spider_eye" || iid == "poisonous_potato") {
                item.foodRestore = 3;
                item.category = "Food";
            }

            if (item.category == "Resources" || item.category.empty()) {
                if (item.category.empty()) item.category = "Resources";
                if (mappedBlock != Blocks::Air) {
                    const auto& b = blocks_[mappedBlock];
                    if (b.tint != TintType::None || endsWith(iid, "_leaves") || endsWith(iid, "_sapling") ||
                        endsWith(iid, "_coral") || endsWith(iid, "_coral_fan") || endsWith(iid, "_flower") ||
                        endsWith(iid, "_tulip") || endsWith(iid, "_mushroom") || endsWith(iid, "_fungus") ||
                        endsWith(iid, "_vines") || endsWith(iid, "_egg") || iid.find("sculk") != std::string::npos ||
                        iid.find("nylium") != std::string::npos || iid.find("moss") != std::string::npos ||
                        iid.find("kelp") != std::string::npos || iid.find("grass") != std::string::npos ||
                        iid.find("fern") != std::string::npos || iid.find("bamboo") != std::string::npos ||
                        iid.find("amethyst") != std::string::npos || iid.find("dripstone") != std::string::npos) {
                        item.category = "Nature";
                    } else {
                        item.category = "Building";
                    }
                } else if (endsWith(iid, "_spawn_egg") || endsWith(iid, "_smithing_template") ||
                           endsWith(iid, "_pottery_sherd") || endsWith(iid, "_arrow") ||
                           iid == "arrow" || iid == "spectral_arrow" || iid == "tipped_arrow" ||
                           iid == "firework_rocket" || iid == "fire_charge" || iid == "compass" ||
                           iid == "recovery_compass" || iid == "clock" || iid == "lead" || iid == "name_tag") {
                    item.category = "Tools";
                }
            }

            orderedItems_.push_back(item.id);
            items_[item.id] = std::move(item);
        }
    }
}

const BakedModel& BlockRegistry::getDynamicModel(BlockID id, uint8_t meta, uint8_t stairShape) const {
    const BlockDef& b = get(id);
    meta &= META_STATE_MASK;
    if (b.extraPoolIdx >= 0 && b.extraPoolIdx < static_cast<int>(extraModels_.size())) {
        const auto& pool = extraModels_[static_cast<size_t>(b.extraPoolIdx)];
        if (b.shapeKind == BlockShapeKind::Stairs && pool.size() >= 40) {
            int half = (meta & 0x04) ? 1 : 0;
            int dir = meta & 0x03;
            int sh = std::min<int>(stairShape, 4);
            return pool[static_cast<size_t>((half * 4 + dir) * 5 + sh)];
        }
        if (b.shapeKind == BlockShapeKind::Door && pool.size() >= 16) {
            int open = (meta & 0x08) ? 1 : 0;
            int half = (meta & 0x04) ? 1 : 0;
            int dir = meta & 0x03;
            return pool[static_cast<size_t>((open * 2 + half) * 4 + dir)];
        }
        if (b.shapeKind == BlockShapeKind::Trapdoor && pool.size() >= 16) {
            int open = (meta & 0x08) ? 1 : 0;
            int half = (meta & 0x04) ? 1 : 0;
            int dir = meta & 0x03;
            return pool[static_cast<size_t>((open * 2 + half) * 4 + dir)];
        }
        if (b.shapeKind == BlockShapeKind::FenceGate && pool.size() >= 8) {
            int open = (meta & 0x08) ? 1 : 0;
            int dir = meta & 0x03;
            return pool[static_cast<size_t>(open * 4 + dir)];
        }
    }
    return b.getModel(meta);
}

bool BlockRegistry::canConnect(BlockID neighborId, BlockShapeKind selfKind) const {
    if (neighborId == Blocks::Air) return false;
    const BlockDef& nd = get(neighborId);
    if (nd.opaque && nd.solid && nd.shapeKind == BlockShapeKind::FullCube) return true;
    if (selfKind == BlockShapeKind::Fence) {
        return nd.shapeKind == BlockShapeKind::Fence || nd.shapeKind == BlockShapeKind::FenceGate;
    }
    if (selfKind == BlockShapeKind::Wall) {
        return nd.shapeKind == BlockShapeKind::Wall || nd.shapeKind == BlockShapeKind::FenceGate;
    }
    if (selfKind == BlockShapeKind::Pane) {
        return nd.shapeKind == BlockShapeKind::Pane;
    }
    return false;
}

float BlockRegistry::getSlipperiness(BlockID id) const {
    if (id == Blocks::Ice || id == Blocks::PackedIce) return 0.98f;
    const std::string& nm = get(id).name;
    if (nm == "blue_ice") return 0.989f;
    if (nm == "slime_block") return 0.80f;
    return 0.60f;
}

bool BlockRegistry::isClimbable(BlockID id) const {
    if (id == Blocks::Ladder || id == Blocks::Vine) return true;
    const std::string& nm = get(id).name;
    return nm == "weeping_vines" || nm == "weeping_vines_plant" ||
           nm == "twisting_vines" || nm == "twisting_vines_plant" || nm == "scaffolding";
}

void BlockRegistry::appendCollisionBoxes(BlockID id, uint8_t meta, const glm::ivec3& bpos, uint8_t connectMask, std::vector<AABB>& out) const {
    const BlockDef& b = get(id);
    if (!b.solid || b.shapeKind == BlockShapeKind::None) return;
    meta &= META_STATE_MASK;

    const glm::vec3 o(static_cast<float>(bpos.x), static_cast<float>(bpos.y), static_cast<float>(bpos.z));
    auto add = [&](float x0, float y0, float z0, float x1, float y1, float z1) {
        out.emplace_back(o + glm::vec3(x0, y0, z0), o + glm::vec3(x1, y1, z1));
    };

    switch (b.shapeKind) {
        case BlockShapeKind::FullCube:
            add(0.0f, 0.0f, 0.0f, 1.0f, 1.0f, 1.0f);
            break;
        case BlockShapeKind::Slab:
            if (meta == 0) add(0.0f, 0.0f, 0.0f, 1.0f, 0.5f, 1.0f);
            else if (meta == 1) add(0.0f, 0.5f, 0.0f, 1.0f, 1.0f, 1.0f);
            else add(0.0f, 0.0f, 0.0f, 1.0f, 1.0f, 1.0f);
            break;
        case BlockShapeKind::Stairs: {
            bool top = (meta & 0x04) != 0;
            uint8_t dir = meta & 0x03;
            if (!top) add(0.0f, 0.0f, 0.0f, 1.0f, 0.5f, 1.0f);
            else add(0.0f, 0.5f, 0.0f, 1.0f, 1.0f, 1.0f);
            float sy0 = top ? 0.0f : 0.5f;
            float sy1 = top ? 0.5f : 1.0f;
            if (dir == 0) add(0.0f, sy0, 0.0f, 1.0f, sy1, 0.5f);      // North
            else if (dir == 1) add(0.0f, sy0, 0.5f, 1.0f, sy1, 1.0f); // South
            else if (dir == 2) add(0.0f, sy0, 0.0f, 0.5f, sy1, 1.0f); // West
            else add(0.5f, sy0, 0.0f, 1.0f, sy1, 1.0f);               // East
            break;
        }
        case BlockShapeKind::Fence:
            add(0.375f, 0.0f, 0.375f, 0.625f, 1.5f, 0.625f);
            if (connectMask & 1) add(0.375f, 0.0f, 0.0f, 0.625f, 1.5f, 0.375f);
            if (connectMask & 2) add(0.375f, 0.0f, 0.625f, 0.625f, 1.5f, 1.0f);
            if (connectMask & 4) add(0.0f, 0.0f, 0.375f, 0.375f, 1.5f, 0.625f);
            if (connectMask & 8) add(0.625f, 0.0f, 0.375f, 1.0f, 1.5f, 0.625f);
            break;
        case BlockShapeKind::Wall:
            add(0.25f, 0.0f, 0.25f, 0.75f, 1.5f, 0.75f);
            if (connectMask & 1) add(0.3125f, 0.0f, 0.0f, 0.6875f, 1.5f, 0.3125f);
            if (connectMask & 2) add(0.3125f, 0.0f, 0.6875f, 0.6875f, 1.5f, 1.0f);
            if (connectMask & 4) add(0.0f, 0.0f, 0.3125f, 0.3125f, 1.5f, 0.6875f);
            if (connectMask & 8) add(0.6875f, 0.0f, 0.3125f, 1.0f, 1.5f, 0.6875f);
            break;
        case BlockShapeKind::FenceGate: {
            if ((meta & 0x08) != 0) break; // Open fence gate has no collision
            uint8_t dir = meta & 0x03;
            if (dir == 0 || dir == 1) add(0.0f, 0.0f, 0.375f, 1.0f, 1.5f, 0.625f);
            else add(0.375f, 0.0f, 0.0f, 0.625f, 1.5f, 1.0f);
            break;
        }
        case BlockShapeKind::Pane:
            add(0.4375f, 0.0f, 0.4375f, 0.5625f, 1.0f, 0.5625f);
            if (connectMask & 1) add(0.4375f, 0.0f, 0.0f, 0.5625f, 1.0f, 0.4375f);
            if (connectMask & 2) add(0.4375f, 0.0f, 0.5625f, 0.5625f, 1.0f, 1.0f);
            if (connectMask & 4) add(0.0f, 0.0f, 0.4375f, 0.4375f, 1.0f, 0.5625f);
            if (connectMask & 8) add(0.5625f, 0.0f, 0.4375f, 1.0f, 1.0f, 0.5625f);
            break;
        case BlockShapeKind::Door: {
            bool open = (meta & 0x08) != 0;
            uint8_t dir = meta & 0x03; // 0=N, 1=S, 2=W, 3=E
            // Map to exact door_bottom_left panel thickness (3/16)
            // Closed: E=x[0..3/16], S=z[0..3/16], W=x[13/16..1], N=z[13/16..1]
            // Open (hinge=left): E->S, S->W, W->N, N->E
            int eff = open ? ((dir == 3) ? 1 : (dir == 1) ? 2 : (dir == 2) ? 0 : 3) : dir;
            if (eff == 0) add(0.0f, 0.0f, 0.8125f, 1.0f, 1.0f, 1.0f);
            else if (eff == 1) add(0.0f, 0.0f, 0.0f, 1.0f, 1.0f, 0.1875f);
            else if (eff == 2) add(0.8125f, 0.0f, 0.0f, 1.0f, 1.0f, 1.0f);
            else add(0.0f, 0.0f, 0.0f, 0.1875f, 1.0f, 1.0f);
            break;
        }
        case BlockShapeKind::Trapdoor: {
            bool open = (meta & 0x08) != 0;
            bool top = (meta & 0x04) != 0;
            uint8_t dir = meta & 0x03;
            if (!open) {
                if (top) add(0.0f, 0.8125f, 0.0f, 1.0f, 1.0f, 1.0f);
                else add(0.0f, 0.0f, 0.0f, 1.0f, 0.1875f, 1.0f);
            } else {
                if (dir == 0) add(0.0f, 0.0f, 0.8125f, 1.0f, 1.0f, 1.0f);
                else if (dir == 1) add(0.0f, 0.0f, 0.0f, 1.0f, 1.0f, 0.1875f);
                else if (dir == 2) add(0.8125f, 0.0f, 0.0f, 1.0f, 1.0f, 1.0f);
                else add(0.0f, 0.0f, 0.0f, 0.1875f, 1.0f, 1.0f);
            }
            break;
        }
        case BlockShapeKind::Chest:
            add(0.0625f, 0.0f, 0.0625f, 0.9375f, 0.875f, 0.9375f);
            break;
        case BlockShapeKind::Bed:
            add(0.0f, 0.0f, 0.0f, 1.0f, 0.5625f, 1.0f);
            break;
        case BlockShapeKind::Carpet:
            add(0.0f, 0.0f, 0.0f, 1.0f, 0.0625f, 1.0f);
            break;
        case BlockShapeKind::LilyPad:
            add(0.0625f, 0.0f, 0.0625f, 0.9375f, 0.09375f, 0.9375f);
            break;
        case BlockShapeKind::DirtPath:
            add(0.0f, 0.0f, 0.0f, 1.0f, 0.9375f, 1.0f);
            break;
        case BlockShapeKind::SoulSand:
            add(0.0f, 0.0f, 0.0f, 1.0f, 0.875f, 1.0f);
            break;
        case BlockShapeKind::Cactus:
            add(0.0625f, 0.0f, 0.0625f, 0.9375f, 1.0f, 0.9375f);
            break;
        case BlockShapeKind::EndPortalFrame:
            add(0.0f, 0.0f, 0.0f, 1.0f, 0.8125f, 1.0f);
            break;
        case BlockShapeKind::Lantern:
            if (meta == 1) add(0.3125f, 0.0625f, 0.3125f, 0.6875f, 0.625f, 0.6875f);
            else add(0.3125f, 0.0f, 0.3125f, 0.6875f, 0.5625f, 0.6875f);
            break;
        case BlockShapeKind::EnchantingTable:
            add(0.0f, 0.0f, 0.0f, 1.0f, 0.75f, 1.0f);
            break;
        case BlockShapeKind::Anvil:
            add(0.125f, 0.0f, 0.125f, 0.875f, 1.0f, 0.875f);
            break;
        case BlockShapeKind::DecoratedPot:
            add(0.0625f, 0.0f, 0.0625f, 0.9375f, 1.0f, 0.9375f);
            break;
        case BlockShapeKind::Skull:
            add(0.25f, 0.0f, 0.25f, 0.75f, 0.5f, 0.75f);
            break;
        default:
            add(0.0f, 0.0f, 0.0f, 1.0f, 1.0f, 1.0f);
            break;
    }
}

void BlockRegistry::appendOutlineBoxes(BlockID id, uint8_t meta, const glm::ivec3& bpos, uint8_t connectMask, std::vector<AABB>& out) const {
    const BlockDef& b = get(id);
    if (id == Blocks::Air || b.shapeKind == BlockShapeKind::None) return;
    meta &= META_STATE_MASK;

    const glm::vec3 o(static_cast<float>(bpos.x), static_cast<float>(bpos.y), static_cast<float>(bpos.z));
    auto add = [&](float x0, float y0, float z0, float x1, float y1, float z1) {
        out.emplace_back(o + glm::vec3(x0, y0, z0), o + glm::vec3(x1, y1, z1));
    };

    switch (b.shapeKind) {
        case BlockShapeKind::Fence:
            add(0.375f, 0.0f, 0.375f, 0.625f, 1.0f, 0.625f);
            if (connectMask & 1) add(0.4375f, 0.375f, 0.0f, 0.5625f, 0.9375f, 0.375f);
            if (connectMask & 2) add(0.4375f, 0.375f, 0.625f, 0.5625f, 0.9375f, 1.0f);
            if (connectMask & 4) add(0.0f, 0.375f, 0.4375f, 0.375f, 0.9375f, 0.5625f);
            if (connectMask & 8) add(0.625f, 0.375f, 0.4375f, 1.0f, 0.9375f, 0.5625f);
            break;
        case BlockShapeKind::Wall:
            add(0.25f, 0.0f, 0.25f, 0.75f, 1.0f, 0.75f);
            if (connectMask & 1) add(0.3125f, 0.0f, 0.0f, 0.6875f, 0.875f, 0.3125f);
            if (connectMask & 2) add(0.3125f, 0.0f, 0.6875f, 0.6875f, 0.875f, 1.0f);
            if (connectMask & 4) add(0.0f, 0.0f, 0.3125f, 0.3125f, 0.875f, 0.6875f);
            if (connectMask & 8) add(0.6875f, 0.0f, 0.3125f, 1.0f, 0.875f, 0.6875f);
            break;
        case BlockShapeKind::FenceGate: {
            uint8_t dir = meta & 0x03;
            if (dir == 0 || dir == 1) add(0.0f, 0.3125f, 0.375f, 1.0f, 1.0f, 0.625f);
            else add(0.375f, 0.3125f, 0.0f, 0.625f, 1.0f, 1.0f);
            break;
        }
        case BlockShapeKind::Torch:
            add(0.375f, 0.0f, 0.375f, 0.625f, 0.625f, 0.625f);
            break;
        case BlockShapeKind::WallTorch: {
            uint8_t dir = meta & 0x03;
            if (dir == 0) add(0.34375f, 0.1875f, 0.6875f, 0.65625f, 0.78125f, 1.0f);
            else if (dir == 1) add(0.34375f, 0.1875f, 0.0f, 0.65625f, 0.78125f, 0.3125f);
            else if (dir == 2) add(0.6875f, 0.1875f, 0.34375f, 1.0f, 0.78125f, 0.65625f);
            else add(0.0f, 0.1875f, 0.34375f, 0.3125f, 0.78125f, 0.65625f);
            break;
        }
        case BlockShapeKind::CrossPlant:
            add(0.1875f, 0.0f, 0.1875f, 0.8125f, 0.8125f, 0.8125f);
            break;
        case BlockShapeKind::SnowLayer:
            add(0.0f, 0.0f, 0.0f, 1.0f, 0.125f, 1.0f);
            break;
        case BlockShapeKind::FlatThin:
            add(0.0f, 0.0f, 0.0f, 1.0f, 0.125f, 1.0f);
            break;
        case BlockShapeKind::Ladder: {
            uint8_t dir = meta & 0x03;
            if (dir == 0) add(0.0f, 0.0f, 0.8125f, 1.0f, 1.0f, 1.0f);
            else if (dir == 1) add(0.0f, 0.0f, 0.0f, 1.0f, 1.0f, 0.1875f);
            else if (dir == 2) add(0.8125f, 0.0f, 0.0f, 1.0f, 1.0f, 1.0f);
            else add(0.0f, 0.0f, 0.0f, 0.1875f, 1.0f, 1.0f);
            break;
        }
        default:
            appendCollisionBoxes(id, meta, bpos, connectMask, out);
            break;
    }
}

} // namespace mc
