#pragma once

#include "assets/ModelLoader.hpp"
#include "assets/Texture.hpp"
#include "assets/TextureAtlas.hpp"
#include "core/Math.hpp"
#include "entity/Mob.hpp"
#include "entity/Player.hpp"
#include "render/Shader.hpp"
#include "world/Block.hpp"
#include "world/World.hpp"
#include "render/GLPlatform.hpp"
#include <array>
#include <filesystem>
#include <glm/glm.hpp>
#include <unordered_map>
#include <vector>

namespace mc {

class WorldRenderer {
public:
    void init(const std::filesystem::path& mcAssetsDir);
    void bindModelLoader(const ModelLoader* models) { modelLoader_ = models; }
    void destroy();

    void renderWorld(const World& world, const BlockRegistry& blocks, const TextureAtlas& atlas,
                     const BiomeRegistry& biomes, const Player& player, const EntityManager& entities,
                     const glm::mat4& view, const glm::mat4& proj, const Frustum& frustum,
                     const glm::vec3& fogColor, const glm::vec3& daylightColor,
                     int renderDistance, float animTime, const RaycastHit& hit,
                     bool renderPlayerShadow = true, float gamma = 0.5f);

    void renderFirstPersonHand(const Player& player, const BlockRegistry& blocks, const TextureAtlas& atlas,
                               const BiomeRegistry& biomes, BiomeID camBiome,
                               const glm::mat4& proj, const glm::vec3& ambientLight, float animTime);

    void renderPlayerPaperDoll(const Player& player, const BlockRegistry& blocks, const TextureAtlas& atlas,
                               const BiomeRegistry& biomes, int guiX, int guiY, int guiW, int guiH,
                               float mouseX, float mouseY, int fbW, int fbH, int guiScale);

    void renderLocalPlayerThirdPerson(const Player& player, const BlockRegistry& blocks, const TextureAtlas& atlas,
                                      const BiomeRegistry& biomes, const World& world,
                                      const glm::mat4& view, const glm::mat4& proj, const glm::vec3& daylightColor,
                                      float animTime = 0.0f);

    struct RemoteRenderEntity {
        glm::vec3 pos{0.0f};
        float yaw = 0.0f;
        float pitch = 0.0f;
        float walkPhase = 0.0f;
        bool isPlayer = true;
    };
    void renderRemoteEntities(const std::vector<RemoteRenderEntity>& list, const World& world,
                              const glm::mat4& view, const glm::mat4& proj, const glm::vec3& daylightColor);

private:
    Shader chunkShader_;
    Shader lineShader_;
    Shader entityShader_;
    Shader atlasBoxShader_;
    Shader endPortalShader_;

    Texture2D steveTex_;
    Texture2D pigTex_;
    Texture2D cowTex_;
    Texture2D sheepTex_;
    Texture2D sheepWoolTex_;
    Texture2D chickenTex_;
    Texture2D zombieTex_;
    Texture2D creeperTex_;
    Texture2D skeletonTex_;
    Texture2D witherSkeletonTex_;
    Texture2D spiderTex_;
    Texture2D spiderEyesTex_;
    Texture2D slimeTex_;
    Texture2D blazeTex_;
    Texture2D villagerTex_;
    Texture2D ironGolemTex_;
    Texture2D endermanTex_;
    Texture2D endermanEyesTex_;
    Texture2D ghastTex_;
    Texture2D ghastShootTex_;
    Texture2D piglinTex_;
    Texture2D dragonTex_;
    Texture2D dragonEyesTex_;
    Texture2D endCrystalTex_;
    Texture2D endCrystalBeamTex_;
    Texture2D arrowTex_;
    Texture2D xpOrbTex_;
    Texture2D shadowTex_;
    Texture2D shieldTex_;
    Texture2D endSkyTex_;
    Texture2D endPortalTex_;
    std::unordered_map<std::string, Texture2D> armorTex_;
    std::unordered_map<std::string, Texture2D> armorLegTex_;
    mutable std::vector<float> mobVertScratch_;

    GLuint lineVao_ = 0, lineVbo_ = 0;
    GLuint dynVao_ = 0, dynVbo_ = 0;
    GLuint atlasDynVao_ = 0, atlasDynVbo_ = 0;

    struct ExtrudedVertex {
        float x, y, z, u, v, shade;
    };
    mutable std::unordered_map<int, std::vector<ExtrudedVertex>> extrudedItemCache_;

    const std::vector<ExtrudedVertex>& getOrBuildExtrudedItem(const TextureAtlas& atlas, int texLayer) const;
    void drawExtrudedItem(const TextureAtlas& atlas, int texLayer, const glm::mat4& mvp, const glm::vec3& tint) const;
    void drawBakedBlockModel(const BlockDef& bdef, uint8_t meta, const TextureAtlas& atlas, const BiomeRegistry& biomes,
                             BiomeID biome, const glm::mat4& mvp, const glm::vec4& tint, bool centered = true) const;

    void drawSelectionBox(const World& world, const glm::ivec3& pos, const glm::mat4& vp);
    void drawMiningOverlay(const World& world, const glm::ivec3& pos, float progress, const BlockRegistry& blocks,
                           const TextureAtlas& atlas, const glm::mat4& vp);
    void drawEntityShadows(const Player& player, const EntityManager& entities, const World& world,
                           const BlockRegistry& blocks, const glm::mat4& vp, bool renderPlayerShadow = true);
    void drawMobs(const EntityManager& entities, const BlockRegistry& blocks, const TextureAtlas& atlas,
                  const BiomeRegistry& biomes, const World& world, const glm::mat4& vp,
                  const glm::vec3& daylightColor, float animTime);
    void drawDropsAndEntities(const EntityManager& entities, const BlockRegistry& blocks,
                              const TextureAtlas& atlas, const BiomeRegistry& biomes, const World& world,
                              const glm::mat4& view, const glm::mat4& vp, const glm::vec3& daylightColor, float animTime);
    void drawEndPortals(const std::vector<const Chunk*>& visibleChunks, const glm::vec3& camPos,
                        const glm::mat4& vp, float animTime, const glm::vec3& fogColor,
                        float fogStart, float fogEnd);
    void drawParticles(const EntityManager& entities, const BlockRegistry& blocks, const TextureAtlas& atlas,
                       const glm::mat4& view, const glm::mat4& vp, const glm::vec3& daylightColor);

    struct HumanoidPose {
        glm::vec3 pos{0.0f};
        float yawDeg = -90.0f;
        float pitchDeg = 0.0f;
        float headRelYawDeg = 0.0f;
        float walkPhase = 0.0f;
        float walkAmount = 0.0f;
        float swingProgress = 0.0f;
        float blockAnim = 0.0f;
        float bowPull = 0.0f;
        float eatProgress = 0.0f;
        float animTime = 0.0f;
        bool sneaking = false;
        bool swimming = false;
        const ItemStack* heldMain = nullptr;
        const ItemStack* heldOff = nullptr;
        const ItemStack* armor[4] = {nullptr, nullptr, nullptr, nullptr};
    };

    const ModelLoader* modelLoader_ = nullptr;
    mutable int grassDirtLayer_ = -1;

    void drawHeldItem3D(const ItemStack& stack, const BlockRegistry& blocks, const TextureAtlas& atlas,
                        const BiomeRegistry& biomes, BiomeID biome, const glm::mat4& attachMat,
                        const glm::mat4& vp, bool firstPerson, bool rightHand, float bowPull, float blockAnim,
                        const glm::vec4& lightTint);

    void drawShieldMesh(const glm::mat4& mvp, const glm::vec4& tint);
    void drawHumanoidModel(const HumanoidPose& pose, const BlockRegistry* blocks, const TextureAtlas* atlas,
                           const BiomeRegistry* biomes, BiomeID biome, const glm::mat4& vp,
                           const glm::vec4& lightTint);

    void renderBoxMob(const std::vector<float>& verts, const Texture2D& tex, const glm::mat4& mvp, const glm::vec4& tint);
};

} // namespace mc
