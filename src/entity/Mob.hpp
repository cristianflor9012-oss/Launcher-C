#pragma once

#include "assets/SoundEngine.hpp"
#include "world/Block.hpp"
#include "world/World.hpp"
#include <glm/glm.hpp>
#include <string>
#include <vector>

namespace mc {

enum class MobType : uint8_t {
    Pig = 0,
    Cow,
    Sheep,
    Chicken,
    Zombie,
    Creeper,
    Skeleton,
    Enderman,
    Ghast,
    Piglin,
    EnderDragon,
    Spider,
    WitherSkeleton,
    Slime,
    Blaze,
    Villager,
    IronGolem
};

struct Mob {
    MobType type = MobType::Pig;
    glm::vec3 pos{0.0f};
    glm::vec3 vel{0.0f};
    float yaw = 0.0f;
    float targetYaw = 0.0f;
    float headYawRel = 0.0f;
    float headPitch = 0.0f;
    float walkPhase = 0.0f;
    float health = 10.0f;
    float maxHealth = 10.0f;
    float hurtFlash = 0.0f;
    float invulnTimer = 0.0f;
    float panicTimer = 0.0f;
    float aiTimer = 0.0f;
    float ambientSoundTimer = 6.0f;
    float fuseTimer = -1.0f; // Creeper fuse (>= 0 when primed)
    float attackCooldown = 0.0f;
    float shootingTimer = 0.0f; // Ghast / Blaze / Skeleton windup
    float attackSwing = 0.0f;
    float loveTimer = 0.0f;
    float breedCooldown = 0.0f;
    float growthAge = 0.0f;
    bool isBaby = false;
    int slimeSize = 2; // 1=small, 2=medium, 4=large
    int burstLeft = 0;
    int strafeDir = 1;
    bool sheared = false;
    glm::vec3 woolColor{1.0f};
    BlockID carriedBlock = Blocks::Air;
    bool aggro = false;
    bool onGround = false;
    bool inWater = false;
    bool dead = false;

    float width() const {
        float base = 0.90f;
        switch (type) {
            case MobType::Chicken: base = 0.40f; break;
            case MobType::Spider: base = 1.40f; break;
            case MobType::IronGolem: base = 1.40f; break;
            case MobType::Ghast: base = 4.00f; break;
            case MobType::EnderDragon: base = 6.00f; break;
            case MobType::WitherSkeleton: base = 0.70f; break;
            case MobType::Slime: base = 0.51f * static_cast<float>(slimeSize); break;
            case MobType::Zombie:
            case MobType::Skeleton:
            case MobType::Creeper:
            case MobType::Enderman:
            case MobType::Piglin:
            case MobType::Blaze:
            case MobType::Villager: base = 0.60f; break;
            default: base = 0.90f; break;
        }
        return isBaby ? base * 0.55f : base;
    }

    float height() const {
        float base = 1.80f;
        switch (type) {
            case MobType::Chicken: base = 0.70f; break;
            case MobType::Pig: base = 0.90f; break;
            case MobType::Spider: base = 0.90f; break;
            case MobType::Sheep: base = 1.30f; break;
            case MobType::Cow: base = 1.40f; break;
            case MobType::Creeper: base = 1.70f; break;
            case MobType::Blaze: base = 1.80f; break;
            case MobType::Zombie:
            case MobType::Piglin:
            case MobType::Villager: base = 1.95f; break;
            case MobType::Skeleton: base = 1.99f; break;
            case MobType::WitherSkeleton: base = 2.40f; break;
            case MobType::IronGolem: base = 2.70f; break;
            case MobType::Enderman: base = 2.90f; break;
            case MobType::Slime: base = 0.51f * static_cast<float>(slimeSize); break;
            case MobType::Ghast: base = 4.00f; break;
            case MobType::EnderDragon: base = 3.20f; break;
            default: base = 1.80f; break;
        }
        return isBaby ? base * 0.55f : base;
    }

    bool isHostile() const {
        return type == MobType::Zombie || type == MobType::Creeper || type == MobType::Skeleton ||
               type == MobType::WitherSkeleton || type == MobType::Spider || type == MobType::Slime ||
               type == MobType::Blaze || type == MobType::Ghast || type == MobType::Piglin ||
               type == MobType::EnderDragon || ((type == MobType::Enderman || type == MobType::IronGolem) && aggro);
    }

    bool isFlying() const {
        return type == MobType::Ghast || type == MobType::EnderDragon || type == MobType::Blaze;
    }
};

struct DroppedItem {
    std::string itemId;
    int count = 1;
    glm::vec3 pos{0.0f};
    glm::vec3 vel{0.0f};
    float age = 0.0f;
    float pickupDelay = 0.35f;
    bool dead = false;
};

struct PrimedTNT {
    glm::vec3 pos{0.0f};
    glm::vec3 vel{0.0f};
    float fuse = 4.0f; // Exact Minecraft 80 ticks (4.0s)
    bool dead = false;
};

enum class ProjectileType : uint8_t {
    Arrow = 0,
    EnderPearl,
    Snowball,
    Egg,
    GhastFireball,
    BlazeFireball
};

struct Projectile {
    ProjectileType type = ProjectileType::Arrow;
    glm::vec3 pos{0.0f};
    glm::vec3 vel{0.0f};
    float yaw = 0.0f;
    float pitch = 0.0f;
    float age = 0.0f;
    float damage = 4.0f;
    bool fromPlayer = true;
    bool crit = false;
    bool inGround = false;
    bool dead = false;
};

struct FallingBlock {
    glm::vec3 pos{0.0f};
    glm::vec3 vel{0.0f};
    BlockID blockId = Blocks::Sand;
    uint8_t meta = 0;
    float age = 0.0f;
    bool dead = false;
};

struct ExpOrb {
    glm::vec3 pos{0.0f};
    glm::vec3 vel{0.0f};
    int xpValue = 1;
    float age = 0.0f;
    bool dead = false;
};

struct EndCrystal {
    glm::vec3 pos{0.0f};
    float phase = 0.0f;
    bool dead = false;
};

struct Particle {
    glm::vec3 pos{0.0f};
    glm::vec3 vel{0.0f};
    glm::vec4 color{1.0f};
    int texLayer = 0;
    glm::vec2 uvMin{0.0f};
    glm::vec2 uvMax{1.0f};
    float size = 0.14f;
    float life = 0.6f;
    float maxLife = 0.6f;
    float gravity = 12.0f;
    bool isExplosion = false;
    bool fullBright = false;
};

class EntityManager {
public:
    std::vector<Mob> mobs;
    std::vector<DroppedItem> drops;
    std::vector<PrimedTNT> tnts;
    std::vector<Projectile> projectiles;
    std::vector<FallingBlock> fallingBlocks;
    std::vector<EndCrystal> endCrystals;
    std::vector<Particle> particles;
    std::vector<ExpOrb> expOrbs;

    void clear() {
        mobs.clear();
        drops.clear();
        tnts.clear();
        projectiles.clear();
        fallingBlocks.clear();
        endCrystals.clear();
        particles.clear();
        expOrbs.clear();
    }

    void spawnMob(MobType t, const glm::vec3& pos, int slimeSz = 2);
    void spawnDrop(const std::string& itemId, int count, const glm::vec3& pos, const glm::vec3& vel = glm::vec3(0.0f), float pickupDelay = 0.35f);
    void spawnXpOrbs(const glm::vec3& pos, int totalXp);
    void spawnTNT(const glm::vec3& blockCenter, SoundEngine* sound);
    void spawnProjectile(ProjectileType t, const glm::vec3& pos, const glm::vec3& vel, bool fromPlayer, float damage = 4.0f, bool crit = false);
    void spawnFallingBlock(const glm::ivec3& blockPos, BlockID id, uint8_t meta);
    void spawnEndCrystalsForEnd(World& world);

    void spawnBlockBreakParticles(const glm::ivec3& blockPos, int texLayer, const glm::vec3& tint,
                                  int count = 16, bool surfaceOnly = false);
    void spawnExplosionParticles(const glm::vec3& center);
    void spawnParticle(const glm::vec3& pos, const glm::vec3& vel, int texLayer, const glm::vec4& color,
                       float size, float life, float gravity, bool fullBright = false);
    void spawnCritBurst(const glm::vec3& pos, int critLayer);

    void update(float dt, World& world, const BlockRegistry& blocks, SoundEngine* sound,
                const glm::vec3& playerPos, const glm::vec3& playerEye, const glm::vec3& playerLook,
                bool playerCreative, bool wearingPumpkin,
                float& outPlayerDamage, glm::vec3& outKnockback, int& outPlayerXp,
                glm::vec3& outPearlTeleport, bool& outHasPearlTeleport);

    // Hitscan check from player camera ray
    int raycastMob(const glm::vec3& origin, const glm::vec3& dir, float maxDist) const;
    bool tryDeflectOrHitSpecial(const glm::vec3& origin, const glm::vec3& dir, float maxDist,
                                World& world, SoundEngine* sound);
    void damageMob(int idx, float dmg, const glm::vec3& knockDir, SoundEngine* sound, float knockMult = 1.0f);

    const Mob* findEnderDragon() const;
    const EndCrystal* findHealingCrystalForDragon(const Mob& dragon) const;
    std::vector<std::string> pendingKilledMobs;
    bool popDragonKilled() {
        bool v = dragonKilledPending_;
        dragonKilledPending_ = false;
        return v;
    }

private:
    float spawnTimer_ = 2.5f;
    float ambientParticleTimer_ = 0.1f;
    float xpSoundCooldown_ = 0.0f;
    bool dragonKilledPending_ = false;
    void moveWithWorldCollision(glm::vec3& pos, glm::vec3& vel, float halfW, float h, float stepUp,
                                bool& onGround, bool& inWater, bool& horizCollided,
                                float dt, const World& world, const BlockRegistry& blocks);
};

} // namespace mc
