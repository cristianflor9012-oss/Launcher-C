#pragma once

#include "assets/SoundEngine.hpp"
#include "core/Math.hpp"
#include "entity/Inventory.hpp"
#include "entity/Mob.hpp"
#include "world/Block.hpp"
#include "world/World.hpp"
#include <glm/glm.hpp>

namespace mc {

enum class GameMode : uint8_t {
    Survival = 0,
    Creative = 1
};

enum class PortalTravelType : uint8_t {
    None = 0,
    Nether = 1,
    End = 2
};

struct PlayerInput {
    bool forward = false;
    bool backward = false;
    bool left = false;
    bool right = false;
    bool jump = false;
    bool sneak = false;
    bool sprint = false;
    bool attackDown = false;
    bool useDown = false;
    bool attackPressed = false;
    bool usePressed = false;
};

class Player {
public:
    glm::vec3 pos{0.5f, 80.0f, 0.5f};
    glm::vec3 vel{0.0f};
    float yaw = -90.0f;
    float pitch = 0.0f;

    GameMode mode = GameMode::Survival;
    Inventory inventory;

    float health = 20.0f;
    float maxHealth = 20.0f;
    float hunger = 20.0f;
    float saturation = 5.0f;
    float airBubbles = 20.0f; // 0..20
    int xpLevel = 0;
    float xpProgress = 0.0f;
    int xpTotal = 0;
    int armorPoints = 0;
    bool blocking = false;
    float blockAnim = 0.0f;

    bool onGround = false;
    bool inWater = false;
    bool eyesInWater = false;
    bool eyesInLava = false;
    bool flying = false;
    bool allowFlying = false;
    bool remotePlayReady = false;
    bool sprinting = false;
    bool sneaking = false;
    bool swimming = false;
    bool onLadder = false;
    bool inCobweb = false;
    float fireSeconds = 0.0f;
    float hurtTimer = 0.0f;
    float hurtTiltAngle = 0.0f;
    float swingTimer = 0.0f;
    float bodyYaw = -90.0f;
    float attackRecharge = 1.0f;
    float walkDist = 0.0f;
    float bobPhase = 0.0f;
    float bobAmount = 0.0f;
    float smoothEyeHeight = 1.62f;
    float smoothFovOffset = 0.0f;
    float equipOffset = 0.0f;
    float eatProgress = 0.0f;
    float bowPull = 0.0f;
    float hotbarFadeTimer = 2.2f;
    float blinkHeartsTimer = 0.0f;
    std::string actionBarMsg;
    float actionBarTimer = 0.0f;

    glm::vec3 respawnPos{0.5f, 80.0f, 0.5f};
    bool hasBedRespawn = false;

    // Mining state
    bool isMining = false;
    glm::ivec3 miningBlock{0};
    float miningProgress = 0.0f; // 0..1

    // Callbacks / requested UI actions
    bool requestOpenCrafting = false;
    bool requestOpenFurnace = false;
    bool requestOpenChest = false;
    bool requestOpenStonecutter = false;
    bool requestOpenSmithing = false;
    glm::ivec3 openChestPos{0};
    std::string pendingNotice;
    std::vector<std::string> pendingConsumedItems;
    std::vector<std::pair<std::string, std::string>> pendingPlacedBlocks;
    std::vector<std::pair<std::string, std::string>> pendingTriggers;
    struct RemoteBlockAction {
        bool isBreak = true;
        glm::ivec3 pos{0};
        int face = 1;
    };
    std::vector<RemoteBlockAction> pendingRemoteActions;
    bool pendingUseItemAir = false;

    // Portal / Dimension travel state
    float portalProgress = 0.0f;
    float portalCooldown = 0.0f;
    PortalTravelType pendingTravel = PortalTravelType::None;
    glm::vec3 portalOriginPos{0.0f};

    static constexpr float HALF_WIDTH = 0.30f;
    static constexpr float HEIGHT = 1.80f;
    static constexpr float SNEAK_HEIGHT = 1.50f;
    static constexpr float SWIM_HEIGHT = 0.60f;

    float currentHeight() const { return swimming ? SWIM_HEIGHT : (sneaking ? SNEAK_HEIGHT : HEIGHT); }
    float targetEyeHeight() const { return swimming ? 0.40f : (sneaking ? 1.27f : 1.62f); }

    glm::vec3 eyePosition() const {
        return pos + glm::vec3(0.0f, smoothEyeHeight, 0.0f);
    }

    glm::vec3 forwardDir() const {
        float yr = glm::radians(yaw);
        float pr = glm::radians(pitch);
        return glm::normalize(glm::vec3(
            std::cos(pr) * std::cos(yr),
            std::sin(pr),
            std::cos(pr) * std::sin(yr)
        ));
    }

    glm::vec3 rightDir() const {
        return glm::normalize(glm::cross(forwardDir(), glm::vec3(0.0f, 1.0f, 0.0f)));
    }

    AABB boundingBox() const {
        return AABB(pos - glm::vec3(HALF_WIDTH, 0.0f, HALF_WIDTH),
                    pos + glm::vec3(HALF_WIDTH, currentHeight(), HALF_WIDTH));
    }

    void reset(const glm::vec3& spawnPos, GameMode m);
    void addXp(int amount);
    void resetFallDistance() { fallDistance_ = 0.0f; }
    void setActionBar(const std::string& msg, float duration = 3.0f) {
        actionBarMsg = msg;
        actionBarTimer = duration;
    }
    float attackCooldown() const { return std::clamp(attackRecharge, 0.0f, 1.0f); }
    float attackSpeedForItem(const ItemDef* def) const;
    void applyDamage(float dmg, const glm::vec3& knockback, SoundEngine* sound, bool canBlock = true);
    void handleSpaceTap();

    void update(float dt, const PlayerInput& in, World& world, const BlockRegistry& blocks,
                const BiomeRegistry& biomes, EntityManager& entities, SoundEngine* sound);

private:
    float fallDistance_ = 0.0f;
    float stepSoundAccum_ = 0.0f;
    float mineSoundAccum_ = 0.0f;
    float mineParticleAccum_ = 0.0f;
    float sprintParticleAccum_ = 0.0f;
    float eatSoundAccum_ = 0.0f;
    float breakCooldown_ = 0.0f;
    float placeCooldown_ = 0.0f;
    float regenTimer_ = 0.0f;
    float starveTimer_ = 0.0f;
    float drownTimer_ = 0.0f;
    float lavaTimer_ = 0.0f;
    float fireTimer_ = 0.0f;
    float cactusTimer_ = 0.0f;
    float lastSpaceTapTime_ = -10.0f;
    float elapsed_ = 0.0f;
    int lastHotbarSlot_ = 0;
    std::string lastHeldItemId_;
    bool wasInWater_ = false;
    bool wasInLava_ = false;
    bool horizCollided_ = false;
    bool wasDrawingBow_ = false;

    bool collidesWithWorld(const glm::vec3& testPos, float testHeight, const World& world) const;
    void moveAndCollide(float dt, const World& world);
    void handleBlockBreaking(float dt, const PlayerInput& in, const RaycastHit& hit, World& world,
                             const BlockRegistry& blocks, const BiomeRegistry& biomes,
                             EntityManager& entities, SoundEngine* sound);
    void handleUseAction(float dt, const PlayerInput& in, const RaycastHit& hit, World& world,
                         const BlockRegistry& blocks, EntityManager& entities, SoundEngine* sound);
};

} // namespace mc
