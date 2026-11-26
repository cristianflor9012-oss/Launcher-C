#include "entity/Mob.hpp"

#include <algorithm>
#include <cmath>
#include <random>

namespace mc {

namespace {
std::mt19937& entRng() {
    static thread_local std::mt19937 rng{std::random_device{}()};
    return rng;
}

float randF(float a, float b) {
    std::uniform_real_distribution<float> d(a, b);
    return d(entRng());
}

int randInt(int mod) {
    return static_cast<int>(entRng()() % static_cast<unsigned int>(mod));
}

float wrapAngleDeg(float a) {
    while (a > 180.0f) a -= 360.0f;
    while (a < -180.0f) a += 360.0f;
    return a;
}

float approachAngleDeg(float current, float target, float maxDelta) {
    float diff = wrapAngleDeg(target - current);
    if (std::abs(diff) <= maxDelta) return target;
    return wrapAngleDeg(current + (diff > 0.0f ? maxDelta : -maxDelta));
}

std::string mobSoundPrefix(MobType t) {
    switch (t) {
        case MobType::Pig: return "entity.pig.";
        case MobType::Cow: return "entity.cow.";
        case MobType::Sheep: return "entity.sheep.";
        case MobType::Chicken: return "entity.chicken.";
        case MobType::Zombie: return "entity.zombie.";
        case MobType::Creeper: return "entity.creeper.";
        case MobType::Skeleton: return "entity.skeleton.";
        case MobType::WitherSkeleton: return "entity.wither_skeleton.";
        case MobType::Spider: return "entity.spider.";
        case MobType::Slime: return "entity.slime.";
        case MobType::Blaze: return "entity.blaze.";
        case MobType::Villager: return "entity.villager.";
        case MobType::IronGolem: return "entity.iron_golem.";
        case MobType::Enderman: return "entity.enderman.";
        case MobType::Ghast: return "entity.ghast.";
        case MobType::Piglin: return "entity.piglin.";
        case MobType::EnderDragon: return "entity.ender_dragon.";
    }
    return "entity.pig.";
}
} // namespace

void EntityManager::spawnMob(MobType t, const glm::vec3& pos, int slimeSz) {
    Mob m;
    m.type = t;
    m.pos = pos;
    m.yaw = randF(0.0f, 360.0f);
    m.targetYaw = m.yaw;
    m.strafeDir = (randInt(2) == 0) ? 1 : -1;
    m.ambientSoundTimer = randF(3.0f, 14.0f);
    m.aiTimer = randF(1.0f, 4.0f);
    m.slimeSize = std::clamp(slimeSz, 1, 4);

    if (t == MobType::Sheep) {
        int r = randInt(100);
        if (r == 0) m.woolColor = {0.95f, 0.55f, 0.72f}; // Rare pink sheep!
        else if (r < 6) m.woolColor = {0.14f, 0.14f, 0.16f};
        else if (r < 12) m.woolColor = {0.48f, 0.32f, 0.20f};
        else if (r < 18) m.woolColor = {0.65f, 0.65f, 0.67f};
        else m.woolColor = {1.0f, 1.0f, 1.0f};
    } else if (t == MobType::Enderman && randInt(6) == 0) {
        m.carriedBlock = Blocks::GrassBlock;
    }

    if (t == MobType::EnderDragon) m.maxHealth = 200.0f;
    else if (t == MobType::IronGolem) m.maxHealth = 100.0f;
    else if (t == MobType::Enderman) m.maxHealth = 40.0f;
    else if (t == MobType::Piglin) m.maxHealth = 16.0f;
    else if (t == MobType::Spider) m.maxHealth = 16.0f;
    else if (t == MobType::Ghast) m.maxHealth = 10.0f;
    else if (t == MobType::Sheep) m.maxHealth = 8.0f;
    else if (t == MobType::Chicken) m.maxHealth = 4.0f;
    else if (t == MobType::Slime) m.maxHealth = static_cast<float>(m.slimeSize * m.slimeSize);
    else m.maxHealth = m.isHostile() ? 20.0f : ((t == MobType::Villager) ? 20.0f : 10.0f);

    m.health = m.maxHealth;
    mobs.push_back(m);
}

void EntityManager::spawnDrop(const std::string& itemId, int count, const glm::vec3& pos, const glm::vec3& vel, float pickupDelay) {
    if (itemId.empty() || count <= 0) return;
    DroppedItem d;
    d.itemId = itemId;
    d.count = count;
    d.pos = pos;
    d.vel = (glm::length(vel) > 0.01f) ? vel : glm::vec3(randF(-1.4f, 1.4f), randF(2.4f, 3.8f), randF(-1.4f, 1.4f));
    d.pickupDelay = pickupDelay;
    drops.push_back(std::move(d));
}

void EntityManager::spawnXpOrbs(const glm::vec3& pos, int totalXp) {
    if (totalXp <= 0) return;
    static constexpr int kOrbValues[] = {1237, 617, 307, 149, 73, 37, 17, 7, 3, 1};
    int remaining = totalXp;
    int spawned = 0;
    while (remaining > 0 && spawned < 16) {
        int val = 1;
        for (int v : kOrbValues) {
            if (remaining >= v) { val = v; break; }
        }
        if (spawned == 15) val = remaining;
        remaining -= val;
        ExpOrb orb;
        orb.pos = pos;
        orb.vel = glm::vec3(randF(-2.1f, 2.1f), randF(2.2f, 4.4f), randF(-2.1f, 2.1f));
        orb.xpValue = val;
        expOrbs.push_back(orb);
        ++spawned;
    }
}

void EntityManager::spawnTNT(const glm::vec3& blockCenter, SoundEngine* sound) {
    PrimedTNT t;
    t.pos = blockCenter;
    t.vel = glm::vec3(randF(-0.6f, 0.6f), 3.9f, randF(-0.6f, 0.6f));
    t.fuse = 4.0f;
    tnts.push_back(t);
    if (sound) {
        sound->playEvent("entity.tnt.primed", blockCenter, true, 1.0f, 1.0f);
    }
}

void EntityManager::spawnProjectile(ProjectileType t, const glm::vec3& pos, const glm::vec3& vel,
                                    bool fromPlayer, float damage, bool crit) {
    Projectile p;
    p.type = t;
    p.pos = pos;
    p.vel = vel;
    p.fromPlayer = fromPlayer;
    p.damage = damage;
    p.crit = crit;
    float h = std::hypot(vel.x, vel.z);
    p.yaw = glm::degrees(std::atan2(vel.x, vel.z));
    p.pitch = glm::degrees(std::atan2(vel.y, std::max(0.0001f, h)));
    projectiles.push_back(p);
}

void EntityManager::spawnFallingBlock(const glm::ivec3& blockPos, BlockID id, uint8_t meta) {
    FallingBlock fb;
    fb.pos = glm::vec3(blockPos) + glm::vec3(0.5f, 0.0f, 0.5f);
    fb.vel = glm::vec3(0.0f);
    fb.blockId = id;
    fb.meta = meta;
    fallingBlocks.push_back(fb);
}

void EntityManager::spawnEndCrystalsForEnd(World& world) {
    if (world.dimension() != DimensionID::End || !endCrystals.empty()) return;
    for (int i = 0; i < 10; ++i) {
        double angle = static_cast<double>(i) * (6.28318530718 / 10.0);
        int px = static_cast<int>(std::round(42.0 * std::cos(angle)));
        int pz = static_cast<int>(std::round(42.0 * std::sin(angle)));
        int topH = 76 + ((i * 7) % 5) * 6;
        EndCrystal ec;
        ec.pos = glm::vec3(static_cast<float>(px) + 0.5f, static_cast<float>(topH + 2), static_cast<float>(pz) + 0.5f);
        ec.phase = static_cast<float>(i) * 0.7f;
        endCrystals.push_back(ec);
    }
}

void EntityManager::spawnBlockBreakParticles(const glm::ivec3& blockPos, int texLayer, const glm::vec3& tint,
                                             int count, bool surfaceOnly) {
    for (int i = 0; i < count; ++i) {
        Particle p;
        if (surfaceOnly) {
            int face = randInt(6);
            float a = randF(0.10f, 0.90f), b = randF(0.10f, 0.90f);
            glm::vec3 off(a, b, a);
            if (face == 0) off = {a, 1.04f, b};
            else if (face == 1) off = {a, -0.04f, b};
            else if (face == 2) off = {1.04f, a, b};
            else if (face == 3) off = {-0.04f, a, b};
            else if (face == 4) off = {a, b, 1.04f};
            else off = {a, b, -0.04f};
            p.pos = glm::vec3(blockPos) + off;
            p.vel = (off - glm::vec3(0.5f)) * randF(1.6f, 2.8f) + glm::vec3(0.0f, randF(0.8f, 2.0f), 0.0f);
        } else {
            p.pos = glm::vec3(blockPos) + glm::vec3(randF(0.15f, 0.85f), randF(0.15f, 0.85f), randF(0.15f, 0.85f));
            p.vel = glm::vec3(randF(-2.4f, 2.4f), randF(1.4f, 4.2f), randF(-2.4f, 2.4f));
        }
        p.color = glm::vec4(tint, 1.0f);
        p.texLayer = texLayer;
        float u = randF(0.0f, 0.75f);
        float v = randF(0.0f, 0.75f);
        p.uvMin = {u, v};
        p.uvMax = {u + 0.25f, v + 0.25f};
        p.size = surfaceOnly ? randF(0.08f, 0.13f) : randF(0.10f, 0.17f);
        p.life = p.maxLife = randF(0.35f, 0.75f);
        p.gravity = 16.0f;
        particles.push_back(p);
    }
}

void EntityManager::spawnExplosionParticles(const glm::vec3& center) {
    for (int i = 0; i < 42; ++i) {
        Particle p;
        p.pos = center + glm::vec3(randF(-0.8f, 0.8f), randF(-0.4f, 0.9f), randF(-0.8f, 0.8f));
        p.vel = glm::vec3(randF(-6.5f, 6.5f), randF(1.0f, 7.0f), randF(-6.5f, 6.5f));
        float g = randF(0.65f, 0.98f);
        p.color = glm::vec4(g, g * 0.92f, g * 0.82f, 0.9f);
        p.texLayer = 1;
        p.isExplosion = true;
        p.fullBright = true;
        p.size = randF(0.28f, 0.55f);
        p.life = p.maxLife = randF(0.45f, 1.1f);
        p.gravity = -1.5f;
        particles.push_back(p);
    }
}

void EntityManager::spawnParticle(const glm::vec3& pos, const glm::vec3& vel, int texLayer, const glm::vec4& color,
                                  float size, float life, float gravity, bool fullBright) {
    if (particles.size() > 700) return;
    Particle p;
    p.pos = pos;
    p.vel = vel;
    p.texLayer = texLayer;
    p.color = color;
    p.size = size;
    p.life = p.maxLife = life;
    p.gravity = gravity;
    p.fullBright = fullBright;
    particles.push_back(p);
}

void EntityManager::spawnCritBurst(const glm::vec3& pos, int critLayer) {
    if (critLayer <= 0) return;
    for (int i = 0; i < 14; ++i) {
        spawnParticle(pos + glm::vec3(randF(-0.3f, 0.3f), randF(0.2f, 1.2f), randF(-0.3f, 0.3f)),
                      glm::vec3(randF(-2.8f, 2.8f), randF(1.0f, 4.0f), randF(-2.8f, 2.8f)),
                      critLayer, glm::vec4(1.0f, 0.95f, 0.72f, 1.0f), 0.16f, randF(0.30f, 0.55f), 8.0f, true);
    }
}

void EntityManager::moveWithWorldCollision(glm::vec3& pos, glm::vec3& vel, float halfW, float h, float stepUp,
                                            bool& onGround, bool& inWater, bool& horizCollided,
                                            float dt, const World& world, const BlockRegistry& /*blocks*/) {
    inWater = world.isWaterAt(static_cast<int>(std::floor(pos.x)),
                              static_cast<int>(std::floor(pos.y + 0.3f)),
                              static_cast<int>(std::floor(pos.z)));

    if (inWater) {
        glm::vec2 flow = world.getFluidFlow(
            static_cast<int>(std::floor(pos.x)),
            static_cast<int>(std::floor(pos.y + 0.3f)),
            static_cast<int>(std::floor(pos.z)));
        if (glm::length(flow) > 0.001f) {
            vel.x += flow.x * 7.5f * dt;
            vel.z += flow.y * 7.5f * dt;
        }
        vel.y -= 8.0f * dt;
        vel.y *= std::pow(0.80f, dt * 20.0f);
        vel.x *= std::pow(0.80f, dt * 20.0f);
        vel.z *= std::pow(0.80f, dt * 20.0f);
    } else {
        vel.y -= 32.0f * dt;
        vel.y *= std::pow(0.98f, dt * 20.0f);
        vel.y = std::max(vel.y, -78.4f);
    }

    world.moveBoxWithCollision(pos, vel, halfW, h, stepUp, false, onGround, horizCollided, dt);
}

void EntityManager::update(float dt, World& world, const BlockRegistry& blocks, SoundEngine* sound,
                           const glm::vec3& playerPos, const glm::vec3& playerEye, const glm::vec3& playerLook,
                           bool playerCreative, bool wearingPumpkin,
                           float& outPlayerDamage, glm::vec3& outKnockback, int& outPlayerXp,
                           glm::vec3& outPearlTeleport, bool& outHasPearlTeleport) {
    outPlayerDamage = 0.0f;
    outKnockback = glm::vec3(0.0f);
    outPlayerXp = 0;
    outHasPearlTeleport = false;
    if (xpSoundCooldown_ > 0.0f) xpSoundCooldown_ = std::max(0.0f, xpSoundCooldown_ - dt);

    // 0. Spawn newly detached falling blocks from World
    auto newFall = world.popPendingFallingBlocks();
    for (const auto& fb : newFall) {
        spawnFallingBlock(fb.pos, fb.id, fb.meta);
    }
    if (world.dimension() == DimensionID::End && endCrystals.empty() && findEnderDragon() != nullptr) {
        spawnEndCrystalsForEnd(world);
    }

    // 0.5 Ambient particles (torches, nether portals, fire) around player
    ambientParticleTimer_ -= dt;
    if (ambientParticleTimer_ <= 0.0f) {
        ambientParticleTimer_ = 0.10f;
        int px = static_cast<int>(std::floor(playerPos.x));
        int py = static_cast<int>(std::floor(playerPos.y));
        int pz = static_cast<int>(std::floor(playerPos.z));
        for (int k = 0; k < 18; ++k) {
            int sx = px + randInt(17) - 8;
            int sy = std::clamp(py + randInt(11) - 4, 1, CHUNK_H - 2);
            int sz = pz + randInt(17) - 8;
            BlockID bid = world.getBlock(sx, sy, sz);
            if (bid == Blocks::Torch || bid == Blocks::WallTorch) {
                glm::vec3 tp = glm::vec3(sx, sy, sz) + glm::vec3(0.5f, 0.72f, 0.5f);
                if (bid == Blocks::WallTorch) {
                    uint8_t m = world.getMeta(sx, sy, sz) & 3;
                    if (m == 0) tp.z += 0.25f;
                    else if (m == 1) tp.z -= 0.25f;
                    else if (m == 2) tp.x += 0.25f;
                    else tp.x -= 0.25f;
                }
                if (blocks.particleFlameLayer() > 0) {
                    spawnParticle(tp, glm::vec3(0.0f, 0.35f, 0.0f), blocks.particleFlameLayer(),
                                  glm::vec4(1.0f), 0.14f, 0.35f, 0.0f, true);
                }
                if (blocks.particleSmokeLayer() > 0 && randInt(2) == 0) {
                    spawnParticle(tp + glm::vec3(0, 0.05f, 0), glm::vec3(randF(-0.08f, 0.08f), 0.45f, randF(-0.08f, 0.08f)),
                                  blocks.particleSmokeLayer(), glm::vec4(0.35f, 0.35f, 0.35f, 0.75f), 0.11f, 0.65f, 0.0f, false);
                }
            } else if (bid == Blocks::NetherPortal && blocks.particlePortalLayer() > 0) {
                glm::vec3 pp = glm::vec3(sx, sy, sz) + glm::vec3(randF(0.1f, 0.9f), randF(0.1f, 0.9f), randF(0.1f, 0.9f));
                spawnParticle(pp, glm::vec3(randF(-0.4f, 0.4f), randF(-0.2f, 0.4f), randF(-0.4f, 0.4f)),
                              blocks.particlePortalLayer(), glm::vec4(0.72f, 0.22f, 0.95f, 0.9f), 0.14f, 0.85f, 0.0f, true);
            }
        }
    }

    // 1. Dynamic mob spawning around player (dimension-aware)
    spawnTimer_ -= dt;
    if (spawnTimer_ <= 0.0f && mobs.size() < 32) {
        spawnTimer_ = 3.8f;
        float ang = randF(0.0f, 6.2831853f);
        float dist = randF(14.0f, 34.0f);
        int sx = static_cast<int>(std::floor(playerPos.x + std::cos(ang) * dist));
        int sz = static_cast<int>(std::floor(playerPos.z + std::sin(ang) * dist));

        if (world.dimension() == DimensionID::Nether) {
            int scanBase = std::clamp(static_cast<int>(std::floor(playerPos.y)) + randInt(17) - 8, 34, 114);
            BiomeID b = world.getBiome(sx, sz);
            if (randInt(8) == 0 && world.getBlock(sx, scanBase + 6, sz) == Blocks::Air &&
                world.getBlock(sx, scanBase + 9, sz) == Blocks::Air) {
                spawnMob(MobType::Ghast, glm::vec3(sx + 0.5f, static_cast<float>(scanBase + 6), sz + 0.5f));
            } else {
                for (int off = 0; off <= 10; ++off) {
                    int y = scanBase - off;
                    if (y < 33 || y > 118) continue;
                    BlockID ground = world.getBlock(sx, y, sz);
                    if (blocks.get(ground).solid && ground != Blocks::Lava &&
                        world.getBlock(sx, y + 1, sz) == Blocks::Air &&
                        world.getBlock(sx, y + 2, sz) == Blocks::Air) {
                        MobType mt = MobType::Piglin;
                        if (ground == Blocks::NetherBricks) {
                            int r = randInt(3);
                            mt = (r == 0) ? MobType::Blaze : ((r == 1) ? MobType::WitherSkeleton : MobType::Piglin);
                        } else if (b == BiomeID::WarpedForest || randInt(4) == 0) {
                            mt = MobType::Enderman;
                        }
                        spawnMob(mt, glm::vec3(sx + 0.5f, static_cast<float>(y + 1.05f), sz + 0.5f));
                        break;
                    }
                }
            }
        } else if (world.dimension() == DimensionID::End) {
            int sy = world.getTopSolidY(sx, sz);
            if (sy > 28 && sy < 110) {
                BlockID ground = world.getBlock(sx, sy, sz);
                if (ground == Blocks::EndStone && world.getBlock(sx, sy + 1, sz) == Blocks::Air) {
                    spawnMob(MobType::Enderman, glm::vec3(sx + 0.5f, static_cast<float>(sy + 1.05f), sz + 0.5f));
                }
            }
        } else {
            int sy = world.getTopSolidY(sx, sz);
            if (sy > SEA_LEVEL && sy < CHUNK_H - 10) {
                BlockID ground = world.getBlock(sx, sy, sz);
                BiomeID b = world.getBiome(sx, sz);
                if (blocks.get(ground).solid && world.getBlock(sx, sy + 1, sz) == Blocks::Air) {
                    bool isNight = world.getDaylightFactor() < 0.45f;
                    MobType mt = MobType::Pig;
                    StructureInfo vInfo;
                    bool nearVillage = world.findNearestStructure(StructureType::Village, sx, sz, vInfo) &&
                                       ((vInfo.wx - sx) * (vInfo.wx - sx) + (vInfo.wz - sz) * (vInfo.wz - sz) <= 32 * 32);
                    if (nearVillage && randInt(2) == 0) {
                        mt = (randInt(5) == 0) ? MobType::IronGolem : MobType::Villager;
                    } else if (b == BiomeID::Swamp && isNight && randInt(3) == 0) {
                        mt = MobType::Slime;
                    } else if (isNight && randF(0.0f, 1.0f) < 0.58f) {
                        int r = randInt(4);
                        mt = (r == 0) ? MobType::Zombie : ((r == 1) ? MobType::Creeper : ((r == 2) ? MobType::Skeleton : MobType::Spider));
                    } else {
                        int r = randInt(4);
                        mt = (r == 0) ? MobType::Pig : ((r == 1) ? MobType::Cow : ((r == 2) ? MobType::Sheep : MobType::Chicken));
                    }
                    int ssz = (mt == MobType::Slime) ? (randInt(2) == 0 ? 4 : 2) : 2;
                    spawnMob(mt, glm::vec3(sx + 0.5f, static_cast<float>(sy + 1.05f), sz + 0.5f), ssz);
                }
            }
        }
    }

    // 2. Update mobs
    std::vector<Mob> newlySpawned;
    for (size_t mi = 0; mi < mobs.size(); ++mi) {
        Mob& m = mobs[mi];
        float distP = glm::length(m.pos - playerPos);
        if ((m.type != MobType::EnderDragon && distP > 96.0f) || m.pos.y < -30.0f) {
            m.dead = true;
            continue;
        }

        if (m.hurtFlash > 0.0f) m.hurtFlash = std::max(0.0f, m.hurtFlash - dt);
        if (m.invulnTimer > 0.0f) m.invulnTimer = std::max(0.0f, m.invulnTimer - dt);
        if (m.panicTimer > 0.0f) m.panicTimer = std::max(0.0f, m.panicTimer - dt);
        if (m.type == MobType::IronGolem && m.aggro && (m.panicTimer <= 0.0f || playerCreative)) {
            m.aggro = false;
        }
        if (m.attackCooldown > 0.0f) m.attackCooldown = std::max(0.0f, m.attackCooldown - dt);
        if (m.shootingTimer > 0.0f) m.shootingTimer = std::max(0.0f, m.shootingTimer - dt);
        if (m.attackSwing > 0.0f) m.attackSwing = std::max(0.0f, m.attackSwing - dt * 3.5f);
        if (m.breedCooldown > 0.0f) m.breedCooldown = std::max(0.0f, m.breedCooldown - dt);
        if (m.isBaby) {
            m.growthAge += dt;
            if (m.growthAge >= 120.0f) {
                m.isBaby = false;
                m.growthAge = 0.0f;
            }
        }
        if (m.loveTimer > 0.0f) {
            float prevLove = m.loveTimer;
            m.loveTimer = std::max(0.0f, m.loveTimer - dt);
            if (static_cast<int>(prevLove * 2.5f) != static_cast<int>(m.loveTimer * 2.5f) && blocks.particleHeartLayer() > 0) {
                spawnParticle(m.pos + glm::vec3(randF(-0.35f, 0.35f), m.height() + 0.25f, randF(-0.35f, 0.35f)),
                              glm::vec3(0.0f, 0.55f, 0.0f), blocks.particleHeartLayer(),
                              glm::vec4(1.0f, 0.3f, 0.35f, 1.0f), 0.16f, 0.55f, -0.2f, true);
            }
        }

        // Zombie & Skeleton daylight burn
        if ((m.type == MobType::Zombie || m.type == MobType::Skeleton) &&
            world.dimension() == DimensionID::Overworld && world.getDaylightFactor() > 0.72f) {
            int bx = static_cast<int>(std::floor(m.pos.x));
            int by = static_cast<int>(std::floor(m.pos.y + 1.5f));
            int bz = static_cast<int>(std::floor(m.pos.z));
            if (world.getSkyLight(bx, by, bz) >= 13 && !m.inWater) {
                m.health -= 1.8f * dt;
                m.hurtFlash = 0.15f;
                if (m.health <= 0.0f) {
                    m.dead = true;
                    continue;
                }
            }
        }

        // Fire / Lava damage
        if (m.type != MobType::Ghast && m.type != MobType::Piglin && m.type != MobType::Blaze &&
            m.type != MobType::WitherSkeleton && m.type != MobType::EnderDragon) {
            BlockID atFeet = world.getBlock(static_cast<int>(std::floor(m.pos.x)),
                                            static_cast<int>(std::floor(m.pos.y + 0.2f)),
                                            static_cast<int>(std::floor(m.pos.z)));
            if (atFeet == Blocks::Fire || atFeet == Blocks::Lava) {
                m.health -= (atFeet == Blocks::Lava ? 5.0f : 2.5f) * dt;
                m.hurtFlash = 0.2f;
                if (m.health <= 0.0f) { m.dead = true; continue; }
            }
        }

        // Enderman hurt by water + stare-aggro!
        if (m.type == MobType::Enderman) {
            if (m.inWater) {
                m.health -= 4.0f * dt;
                m.hurtFlash = 0.2f;
                m.pos.x += randF(-4.0f, 4.0f);
                m.pos.z += randF(-4.0f, 4.0f);
                if (sound) sound->playEvent("entity.enderman.teleport", m.pos, true, 0.8f, 1.0f);
                if (m.health <= 0.0f) { m.dead = true; continue; }
            }
            if (!playerCreative && !wearingPumpkin && !m.aggro && distP < 40.0f) {
                glm::vec3 eyeE = m.pos + glm::vec3(0.0f, 2.55f, 0.0f);
                glm::vec3 toE = glm::normalize(eyeE - playerEye);
                if (glm::dot(playerLook, toE) > 0.985f) {
                    m.aggro = true;
                    if (sound) sound->playEvent("entity.enderman.stare", m.pos, true, 1.0f, 1.0f);
                }
            }
        }

        // Ambient sound
        m.ambientSoundTimer -= dt;
        if (m.ambientSoundTimer <= 0.0f) {
            m.ambientSoundTimer = randF(7.0f, 18.0f);
            if (sound && distP < 28.0f && m.type != MobType::Creeper && m.type != MobType::Slime) {
                std::string ev = (m.type == MobType::EnderDragon) ? "entity.ender_dragon.growl" : (mobSoundPrefix(m.type) + "ambient");
                sound->playEvent(ev, m.pos, m.type != MobType::EnderDragon, 0.9f, 1.0f);
            }
        }

        // Smooth Head look tracking toward nearby player
        if (m.type != MobType::EnderDragon && m.type != MobType::Ghast && m.type != MobType::Slime) {
            float wantRelYaw = 0.0f;
            float wantPitch = 0.0f;
            if (distP < 12.0f) {
                glm::vec3 toP = playerEye - (m.pos + glm::vec3(0.0f, m.height() * 0.82f, 0.0f));
                float lookYaw = glm::degrees(std::atan2(toP.x, toP.z));
                wantRelYaw = std::clamp(wrapAngleDeg(lookYaw - m.yaw), -55.0f, 55.0f);
                float hDist = std::max(0.1f, std::hypot(toP.x, toP.z));
                wantPitch = std::clamp(glm::degrees(std::atan2(toP.y, hDist)), -40.0f, 40.0f);
            }
            float hLerp = std::min(1.0f, 9.0f * dt);
            m.headYawRel += (wantRelYaw - m.headYawRel) * hLerp;
            m.headPitch += (wantPitch - m.headPitch) * hLerp;
        }

        // Ender Dragon AI + End Crystal healing
        if (m.type == MobType::EnderDragon) {
            m.aiTimer += dt;
            m.walkPhase += dt * 5.2f;
            if (const EndCrystal* hc = findHealingCrystalForDragon(m)) {
                (void)hc;
                m.health = std::min(m.maxHealth, m.health + 2.5f * dt);
            }
            float cycle = std::fmod(m.aiTimer, 18.0f);
            bool swoop = (cycle > 12.0f);
            glm::vec3 orbitCenter = (world.dimension() == DimensionID::End)
                ? glm::vec3(0.0f, 84.0f, 0.0f)
                : glm::vec3(playerPos.x, playerPos.y + 20.0f, playerPos.z);
            float ang = m.aiTimer * 0.48f;
            glm::vec3 target = swoop
                ? glm::vec3(orbitCenter.x, 67.5f, orbitCenter.z)
                : glm::vec3(orbitCenter.x + std::cos(ang) * 34.0f,
                            orbitCenter.y + std::sin(m.aiTimer * 1.1f) * 5.5f,
                            orbitCenter.z + std::sin(ang) * 34.0f);
            glm::vec3 delta = target - m.pos;
            float len = glm::length(delta);
            if (len > 0.2f) {
                glm::vec3 dir = delta / len;
                float spd = swoop ? 15.0f : 12.5f;
                m.pos += dir * spd * dt;
                m.targetYaw = glm::degrees(std::atan2(dir.x, dir.z));
                m.yaw = approachAngleDeg(m.yaw, m.targetYaw, 140.0f * dt);
                m.headPitch += (glm::clamp(-dir.y * 35.0f, -30.0f, 30.0f) - m.headPitch) * std::min(1.0f, 6.0f * dt);
            }
            if (!playerCreative && distP < 5.5f && m.attackCooldown <= 0.0f) {
                m.attackCooldown = 1.6f;
                outPlayerDamage += 6.0f;
                outKnockback += glm::normalize(playerPos - m.pos + glm::vec3(0, 0.6f, 0)) * 9.0f;
            }
            continue;
        }

        // Ghast AI (shoots visible GhastFireball projectile after windup!)
        if (m.type == MobType::Ghast) {
            m.aiTimer += dt;
            m.walkPhase += dt * 3.0f;
            glm::vec3 hoverTarget(
                playerPos.x + std::cos(m.aiTimer * 0.35f) * 20.0f,
                std::clamp(playerPos.y + 12.0f + std::sin(m.aiTimer * 0.6f) * 4.0f, 44.0f, 108.0f),
                playerPos.z + std::sin(m.aiTimer * 0.35f) * 20.0f);
            glm::vec3 toT = hoverTarget - m.pos;
            if (glm::length(toT) > 0.5f) {
                glm::vec3 desired = glm::normalize(toT) * 4.2f;
                m.vel += (desired - m.vel) * std::min(1.0f, 3.0f * dt);
                m.pos += m.vel * dt;
            }
            glm::vec3 toP = playerEye - (m.pos + glm::vec3(0.0f, 1.8f, 0.0f));
            if (distP < 42.0f && glm::length(toP) > 0.1f) {
                m.targetYaw = glm::degrees(std::atan2(toP.x, toP.z));
                m.yaw = approachAngleDeg(m.yaw, m.targetYaw, 120.0f * dt);
                if (!playerCreative && distP < 36.0f && m.attackCooldown <= 0.0f && m.shootingTimer <= 0.0f) {
                    m.shootingTimer = 0.65f;
                    m.attackCooldown = 3.8f;
                    if (sound) sound->playEvent("entity.ghast.warn", m.pos, true, 1.2f, 1.0f);
                }
                if (m.shootingTimer > 0.0f && m.shootingTimer - dt <= 0.0f) {
                    glm::vec3 origin = m.pos + glm::vec3(0.0f, 1.6f, 0.0f);
                    glm::vec3 fdir = glm::normalize(playerEye - origin);
                    spawnProjectile(ProjectileType::GhastFireball, origin + fdir * 2.3f, fdir * 18.0f, false, 6.0f, false);
                    if (sound) sound->playEvent("entity.ghast.shoot", origin, true, 1.1f, 1.0f);
                }
            }
            continue;
        }

        auto steerXZ = [&](float wantVx, float wantVz, float accel) {
            float k = std::min(1.0f, accel * dt);
            m.vel.x += (wantVx - m.vel.x) * k;
            m.vel.z += (wantVz - m.vel.z) * k;
        };

        // Blaze AI (hovers & shoots 3-fireball bursts + flame particles)
        if (m.type == MobType::Blaze) {
            m.aiTimer += dt;
            m.walkPhase += dt * 4.5f;
            if (blocks.particleSmokeLayer() > 0 && randInt(4) == 0) {
                spawnParticle(m.pos + glm::vec3(randF(-0.3f, 0.3f), randF(0.4f, 1.6f), randF(-0.3f, 0.3f)),
                              glm::vec3(0, 0.6f, 0), blocks.particleSmokeLayer(), glm::vec4(0.25f, 0.25f, 0.25f, 0.8f), 0.14f, 0.6f, 0.0f);
            }
            int groundY = world.getTopSolidY(static_cast<int>(std::floor(m.pos.x)), static_cast<int>(std::floor(m.pos.z)));
            float desiredY = static_cast<float>(groundY) + 3.2f + std::sin(m.aiTimer * 2.0f) * 0.6f;
            m.vel.y += (std::clamp((desiredY - m.pos.y) * 3.0f, -3.0f, 4.0f) - m.vel.y) * std::min(1.0f, 6.0f * dt);
            glm::vec3 toP = playerEye - (m.pos + glm::vec3(0.0f, 1.2f, 0.0f));
            if (!playerCreative && distP < 24.0f) {
                m.targetYaw = glm::degrees(std::atan2(toP.x, toP.z));
                m.yaw = approachAngleDeg(m.yaw, m.targetYaw, 220.0f * dt);
                float hDist = std::hypot(toP.x, toP.z);
                if (hDist > 7.5f) {
                    steerXZ((toP.x / hDist) * 2.7f, (toP.z / hDist) * 2.7f, 6.0f);
                } else {
                    steerXZ(0.0f, 0.0f, 5.0f);
                }
                if (m.attackCooldown <= 0.0f) {
                    if (m.burstLeft <= 0) m.burstLeft = 3;
                    glm::vec3 org = m.pos + glm::vec3(0.0f, 1.3f, 0.0f);
                    glm::vec3 dir = glm::normalize(playerEye - org + glm::vec3(randF(-0.3f, 0.3f), randF(-0.15f, 0.15f), randF(-0.3f, 0.3f)));
                    spawnProjectile(ProjectileType::BlazeFireball, org + dir * 0.6f, dir * 16.0f, false, 4.0f, false);
                    if (sound) sound->playEvent("entity.blaze.shoot", org, true, 0.9f, 1.0f);
                    m.burstLeft--;
                    m.attackCooldown = (m.burstLeft > 0) ? 0.30f : 3.2f;
                }
            } else {
                steerXZ(0.0f, 0.0f, 4.0f);
            }
            bool hCol = false;
            world.moveBoxWithCollision(m.pos, m.vel, m.width() * 0.5f, m.height(), 0.6f, false, m.onGround, hCol, dt);
            continue;
        }

        // Iron Golem AI (attacks player if provoked, guards village against hostile mobs, strolls smoothly!)
        if (m.type == MobType::IronGolem) {
            if (m.aggro && !playerCreative && distP < 28.0f) {
                glm::vec3 toP = playerPos - m.pos;
                toP.y = 0.0f;
                float len = glm::length(toP);
                if (len > 0.1f) {
                    glm::vec3 dir = toP / len;
                    m.targetYaw = glm::degrees(std::atan2(dir.x, dir.z));
                    m.yaw = approachAngleDeg(m.yaw, m.targetYaw, 260.0f * dt);
                    steerXZ(dir.x * 3.35f, dir.z * 3.35f, 8.0f);
                    if (distP < 2.50f && m.attackCooldown <= 0.0f) {
                        m.attackCooldown = 1.0f;
                        m.attackSwing = 1.0f;
                        outPlayerDamage += 11.0f;
                        outKnockback += glm::vec3(dir.x * 5.2f, 9.2f, dir.z * 5.2f);
                        if (sound) sound->playEvent("entity.iron_golem.attack", m.pos, true, 1.0f, 1.0f);
                    }
                }
            } else {
                int targetMobIdx = -1;
                float bestD = 16.0f;
                for (size_t j = 0; j < mobs.size(); ++j) {
                    if (j == mi || mobs[j].dead || mobs[j].type == MobType::IronGolem ||
                        !mobs[j].isHostile() || mobs[j].type == MobType::Creeper) continue;
                    float d = glm::length(mobs[j].pos - m.pos);
                    if (d < bestD) { bestD = d; targetMobIdx = static_cast<int>(j); }
                }
                if (targetMobIdx >= 0) {
                    Mob& tm = mobs[static_cast<size_t>(targetMobIdx)];
                    glm::vec3 toT = tm.pos - m.pos;
                    toT.y = 0.0f;
                    float len = glm::length(toT);
                    if (len > 0.1f) {
                        glm::vec3 dir = toT / len;
                        m.targetYaw = glm::degrees(std::atan2(dir.x, dir.z));
                        m.yaw = approachAngleDeg(m.yaw, m.targetYaw, 240.0f * dt);
                        steerXZ(dir.x * 2.8f, dir.z * 2.8f, 7.0f);
                    }
                    if (bestD < 2.4f && m.attackCooldown <= 0.0f) {
                        m.attackCooldown = 1.0f;
                        m.attackSwing = 1.0f;
                        damageMob(targetMobIdx, 11.0f, toT, sound);
                        mobs[static_cast<size_t>(targetMobIdx)].vel.y = 8.5f;
                        if (sound) sound->playEvent("entity.iron_golem.attack", m.pos, true, 1.0f, 1.0f);
                    }
                } else {
                    m.aiTimer -= dt;
                    if (m.aiTimer <= 0.0f) {
                        m.aiTimer = randF(2.5f, 5.5f);
                        if (randF(0.0f, 1.0f) < 0.6f) {
                            m.targetYaw = wrapAngleDeg(m.yaw + randF(-90.0f, 90.0f));
                            float r = glm::radians(m.targetYaw);
                            steerXZ(std::sin(r) * 1.3f, std::cos(r) * 1.3f, 5.0f);
                        } else {
                            steerXZ(0.0f, 0.0f, 6.0f);
                        }
                    } else {
                        m.yaw = approachAngleDeg(m.yaw, m.targetYaw, 120.0f * dt);
                    }
                }
            }
            if (m.onGround && (std::abs(m.vel.x) + std::abs(m.vel.z) > 0.4f)) {
                float r = glm::radians(m.yaw);
                int fx = static_cast<int>(std::floor(m.pos.x + std::sin(r) * 0.95f));
                int fz = static_cast<int>(std::floor(m.pos.z + std::cos(r) * 0.95f));
                int fy = static_cast<int>(std::floor(m.pos.y));
                if (blocks.get(world.getBlock(fx, fy, fz)).solid && !blocks.get(world.getBlock(fx, fy + 1, fz)).solid) {
                    m.vel.y = 8.4f;
                }
            }
            bool hCol = false;
            moveWithWorldCollision(m.pos, m.vel, m.width() * 0.45f, m.height(), 0.60f, m.onGround, m.inWater, hCol, dt, world, blocks);
            float hSpd = std::hypot(m.vel.x, m.vel.z);
            if (hSpd > 0.08f) m.walkPhase += hSpd * dt * 2.1f;
            continue;
        }

        // Slime hopping AI
        if (m.type == MobType::Slime) {
            m.aiTimer -= dt;
            bool chasing = !playerCreative && distP < 16.0f;
            if (chasing) {
                glm::vec3 toP = playerPos - m.pos;
                m.targetYaw = glm::degrees(std::atan2(toP.x, toP.z));
                m.yaw = approachAngleDeg(m.yaw, m.targetYaw, 260.0f * dt);
            } else {
                m.yaw = approachAngleDeg(m.yaw, m.targetYaw, 160.0f * dt);
            }
            if (m.onGround && m.aiTimer <= 0.0f) {
                m.aiTimer = chasing ? randF(0.45f, 0.85f) : randF(1.2f, 2.4f);
                if (!chasing) {
                    m.targetYaw = wrapAngleDeg(m.yaw + randF(-80.0f, 80.0f));
                    m.yaw = m.targetYaw;
                }
                float r = glm::radians(m.yaw);
                float hSpd = 1.6f + 0.55f * static_cast<float>(m.slimeSize);
                m.vel.x = std::sin(r) * hSpd;
                m.vel.z = std::cos(r) * hSpd;
                m.vel.y = 6.2f + 0.45f * static_cast<float>(m.slimeSize);
                if (sound && distP < 18.0f) sound->playEvent("entity.slime.jump", m.pos, true, 0.6f, 1.0f);
            } else if (m.onGround) {
                steerXZ(0.0f, 0.0f, 12.0f);
            }
            if (!playerCreative && distP < m.width() * 0.8f + 0.45f && m.attackCooldown <= 0.0f && m.slimeSize > 1) {
                m.attackCooldown = 0.8f;
                outPlayerDamage += static_cast<float>(m.slimeSize);
                outKnockback += glm::normalize(playerPos - m.pos + glm::vec3(0, 0.3f, 0)) * 5.0f;
            }
            bool hCol = false;
            moveWithWorldCollision(m.pos, m.vel, m.width() * 0.5f, m.height(), 0.6f, m.onGround, m.inWater, hCol, dt, world, blocks);
            continue;
        }

        // Villager panic flee from nearby Zombies / WitherSkeletons / Spiders
        if (m.type == MobType::Villager) {
            int threatIdx = -1;
            float threatD = 9.0f;
            for (size_t j = 0; j < mobs.size(); ++j) {
                if (mobs[j].dead) continue;
                if (mobs[j].type == MobType::Zombie || mobs[j].type == MobType::WitherSkeleton || mobs[j].type == MobType::Spider) {
                    float d = glm::length(mobs[j].pos - m.pos);
                    if (d < threatD) { threatD = d; threatIdx = static_cast<int>(j); }
                }
            }
            if (threatIdx >= 0) {
                glm::vec3 away = m.pos - mobs[static_cast<size_t>(threatIdx)].pos;
                away.y = 0.0f;
                if (glm::length(away) > 0.1f) {
                    away = glm::normalize(away);
                    m.targetYaw = glm::degrees(std::atan2(away.x, away.z));
                    m.yaw = approachAngleDeg(m.yaw, m.targetYaw, 300.0f * dt);
                    steerXZ(away.x * 3.1f, away.z * 3.1f, 9.0f);
                }
                m.panicTimer = std::max(m.panicTimer, 1.5f);
            }
        }

        bool chasing = (m.isHostile() && !playerCreative && distP < 18.0f);
        float speed = 1.6f;

        bool passiveSeekHandled = false;
        if (!chasing && m.loveTimer > 0.0f && !m.isBaby &&
            (m.type == MobType::Pig || m.type == MobType::Cow || m.type == MobType::Sheep || m.type == MobType::Chicken)) {
            int mateIdx = -1;
            float bestD = 9.0f;
            for (size_t j = 0; j < mobs.size(); ++j) {
                if (j == mi || mobs[j].dead || mobs[j].isBaby || mobs[j].type != m.type || mobs[j].loveTimer <= 0.0f) continue;
                float d = glm::length(mobs[j].pos - m.pos);
                if (d < bestD) { bestD = d; mateIdx = static_cast<int>(j); }
            }
            if (mateIdx >= 0) {
                Mob& mate = mobs[static_cast<size_t>(mateIdx)];
                glm::vec3 toM = mate.pos - m.pos;
                toM.y = 0.0f;
                float len = glm::length(toM);
                if (len > 0.05f) {
                    glm::vec3 dir = toM / len;
                    m.targetYaw = glm::degrees(std::atan2(dir.x, dir.z));
                    m.yaw = approachAngleDeg(m.yaw, m.targetYaw, 260.0f * dt);
                    steerXZ(dir.x * 2.1f, dir.z * 2.1f, 7.0f);
                }
                if (bestD < 1.85f && mi < static_cast<size_t>(mateIdx)) {
                    m.loveTimer = 0.0f;
                    mate.loveTimer = 0.0f;
                    m.breedCooldown = 25.0f;
                    mate.breedCooldown = 25.0f;
                    Mob baby;
                    baby.type = m.type;
                    baby.isBaby = true;
                    baby.pos = (m.pos + mate.pos) * 0.5f + glm::vec3(0.0f, 0.1f, 0.0f);
                    baby.maxHealth = baby.health = m.maxHealth;
                    baby.woolColor = (randInt(2) == 0) ? m.woolColor : mate.woolColor;
                    baby.yaw = randF(0.0f, 360.0f);
                    newlySpawned.push_back(baby);
                    spawnXpOrbs(baby.pos + glm::vec3(0.0f, 0.4f, 0.0f), 2 + randInt(5));
                    if (blocks.particleHeartLayer() > 0) {
                        for (int h = 0; h < 6; ++h) {
                            spawnParticle(baby.pos + glm::vec3(randF(-0.4f, 0.4f), 0.5f, randF(-0.4f, 0.4f)),
                                          glm::vec3(0.0f, 0.8f, 0.0f), blocks.particleHeartLayer(),
                                          glm::vec4(1.0f, 0.25f, 0.35f, 1.0f), 0.17f, 0.65f, -0.3f, true);
                        }
                    }
                }
                passiveSeekHandled = true;
            }
        } else if (!chasing && m.isBaby && m.panicTimer <= 0.0f &&
                   (m.type == MobType::Pig || m.type == MobType::Cow || m.type == MobType::Sheep || m.type == MobType::Chicken)) {
            int parentIdx = -1;
            float bestD = 12.0f;
            for (size_t j = 0; j < mobs.size(); ++j) {
                if (mobs[j].dead || mobs[j].isBaby || mobs[j].type != m.type) continue;
                float d = glm::length(mobs[j].pos - m.pos);
                if (d < bestD) { bestD = d; parentIdx = static_cast<int>(j); }
            }
            if (parentIdx >= 0 && bestD > 2.4f) {
                glm::vec3 toPar = mobs[static_cast<size_t>(parentIdx)].pos - m.pos;
                toPar.y = 0.0f;
                float len = glm::length(toPar);
                if (len > 0.1f) {
                    glm::vec3 dir = toPar / len;
                    m.targetYaw = glm::degrees(std::atan2(dir.x, dir.z));
                    m.yaw = approachAngleDeg(m.yaw, m.targetYaw, 240.0f * dt);
                    steerXZ(dir.x * 1.95f, dir.z * 1.95f, 6.5f);
                    passiveSeekHandled = true;
                }
            }
        }

        if (chasing && m.type != MobType::IronGolem) {
            glm::vec3 toP = playerPos - m.pos;
            toP.y = 0.0f;
            float len = glm::length(toP);
            if (len > 0.1f) {
                toP /= len;
                m.targetYaw = glm::degrees(std::atan2(toP.x, toP.z));
                m.yaw = approachAngleDeg(m.yaw, m.targetYaw, 320.0f * dt);

                // Skeleton maintains ranged bow distance and shoots Arrows!
                if (m.type == MobType::Skeleton) {
                    m.aiTimer -= dt;
                    if (m.aiTimer <= 0.0f) {
                        m.aiTimer = randF(1.6f, 3.2f);
                        if (randInt(2) == 0) m.strafeDir = -m.strafeDir;
                    }
                    if (distP > 11.5f) {
                        steerXZ(toP.x * 2.5f, toP.z * 2.5f, 8.0f);
                    } else if (distP < 5.5f) {
                        steerXZ(-toP.x * 1.9f, -toP.z * 1.9f, 8.0f);
                    } else {
                        steerXZ(-toP.z * 1.65f * static_cast<float>(m.strafeDir),
                                toP.x * 1.65f * static_cast<float>(m.strafeDir), 7.5f);
                    }
                    m.shootingTimer = std::max(m.shootingTimer, 0.25f);
                    if (m.attackCooldown <= 0.0f && distP < 17.5f) {
                        m.attackCooldown = 2.1f;
                        glm::vec3 org = m.pos + glm::vec3(0.0f, 1.55f, 0.0f);
                        glm::vec3 target = playerEye - glm::vec3(0.0f, 0.15f, 0.0f);
                        float d = glm::length(target - org);
                        glm::vec3 aim = glm::normalize(target - org + glm::vec3(0.0f, d * 0.075f, 0.0f));
                        spawnProjectile(ProjectileType::Arrow, org + aim * 0.6f, aim * 26.0f, false, 4.0f, false);
                        if (sound) sound->playEvent("entity.skeleton.shoot", org, true, 0.9f, 1.0f);
                    }
                } else {
                    if (m.type == MobType::Creeper && m.fuseTimer >= 0.0f) speed = 0.45f;
                    else if (m.type == MobType::Spider) speed = 3.65f;
                    else if (m.type == MobType::Enderman) speed = 4.5f;
                    else if (m.type == MobType::WitherSkeleton) speed = 3.2f;
                    else speed = 2.85f;
                    steerXZ(toP.x * speed, toP.z * speed, 9.0f);
                }
            }

            if (m.type == MobType::Creeper) {
                if (distP < 3.0f) {
                    if (m.fuseTimer < 0.0f) {
                        m.fuseTimer = 1.5f;
                        if (sound) sound->playEvent("entity.creeper.primed", m.pos, true, 1.0f, 1.0f);
                    }
                } else if (distP > 5.8f) {
                    m.fuseTimer = -1.0f;
                }

                if (m.fuseTimer >= 0.0f) {
                    m.fuseTimer -= dt;
                    if (m.fuseTimer <= 0.0f) {
                        world.explode(m.pos + glm::vec3(0.0f, 0.7f, 0.0f), 3.2f);
                        spawnExplosionParticles(m.pos + glm::vec3(0.0f, 0.7f, 0.0f));
                        if (distP < 5.2f) {
                            outPlayerDamage += std::max(2.0f, (5.2f - distP) * 3.5f);
                            outKnockback += glm::normalize(playerPos - m.pos + glm::vec3(0, 0.4f, 0)) * 9.0f;
                        }
                        m.dead = true;
                        continue;
                    }
                }
            } else if (m.type == MobType::Spider && m.onGround && distP > 2.4f && distP < 4.8f && m.attackCooldown <= 0.0f) {
                m.attackCooldown = 1.8f;
                m.vel.y = 6.2f;
                m.vel.x *= 1.35f;
                m.vel.z *= 1.35f;
            } else if (m.type != MobType::Skeleton && distP < 1.85f && m.attackCooldown <= 0.0f) {
                m.attackCooldown = 1.15f;
                m.attackSwing = 1.0f;
                outPlayerDamage += (m.type == MobType::Enderman || m.type == MobType::WitherSkeleton) ? 5.0f : 3.0f;
                outKnockback += glm::normalize(playerPos - m.pos + glm::vec3(0, 0.3f, 0)) * 5.5f;
            }
        } else if (!passiveSeekHandled && m.type != MobType::IronGolem && !(m.type == MobType::Villager && m.panicTimer > 0.2f)) {
            m.aiTimer -= dt;
            if (m.aiTimer <= 0.0f) {
                m.aiTimer = (m.panicTimer > 0.0f) ? randF(0.45f, 1.05f) : randF(2.2f, 5.8f);
                if (m.panicTimer > 0.0f || randF(0.0f, 1.0f) < 0.62f) {
                    m.targetYaw = wrapAngleDeg(m.yaw + randF(-95.0f, 95.0f));
                } else {
                    m.targetYaw = m.yaw;
                }
            }
            float turnSpd = (m.panicTimer > 0.0f) ? 320.0f : 140.0f;
            m.yaw = approachAngleDeg(m.yaw, m.targetYaw, turnSpd * dt);
            bool movingNow = (m.panicTimer > 0.0f) || (m.aiTimer > 1.2f);
            if (movingNow) {
                float r = glm::radians(m.yaw);
                float spd = (m.panicTimer > 0.0f) ? 3.5f : 1.50f;
                steerXZ(std::sin(r) * spd, std::cos(r) * spd, (m.panicTimer > 0.0f) ? 9.0f : 5.5f);
            } else {
                steerXZ(0.0f, 0.0f, 7.0f);
            }
        }

        // Swim up, jump 1-block obstacles, or Spider wall climbing
        if (m.inWater) {
            m.vel.y = std::min(m.vel.y + 14.0f * dt, 3.2f);
        } else if (m.onGround && (std::abs(m.vel.x) + std::abs(m.vel.z) > 0.5f)) {
            float r = glm::radians(m.yaw);
            int fx = static_cast<int>(std::floor(m.pos.x + std::sin(r) * 0.75f));
            int fz = static_cast<int>(std::floor(m.pos.z + std::cos(r) * 0.75f));
            int fy = static_cast<int>(std::floor(m.pos.y));
            if (blocks.get(world.getBlock(fx, fy, fz)).solid && !blocks.get(world.getBlock(fx, fy + 1, fz)).solid) {
                m.vel.y = 8.4f;
            }
        }

        bool horizCollided = false;
        moveWithWorldCollision(m.pos, m.vel, m.width() * 0.45f, m.height(), 0.60f, m.onGround, m.inWater, horizCollided, dt, world, blocks);

        // Turn cleanly away if stuck on a high wall when wandering calmly
        if (horizCollided && !chasing && m.type != MobType::Spider && m.onGround) {
            m.targetYaw = wrapAngleDeg(m.yaw + 145.0f);
        }

        // Chicken gentle glide fall
        if (m.type == MobType::Chicken && !m.onGround && m.vel.y < -2.6f) {
            m.vel.y = -2.6f;
        }
        // Spider climbs walls when pushing into solid surface
        if (m.type == MobType::Spider && horizCollided) {
            m.vel.y = 3.2f;
        }

        float horizSpeed = std::sqrt(m.vel.x * m.vel.x + m.vel.z * m.vel.z);
        if (horizSpeed > 0.1f) {
            m.walkPhase += horizSpeed * dt * 2.5f;
        }
    }

    // Spawn Slime splits for recently killed slimes
    for (const auto& m : mobs) {
        if (m.dead && m.type == MobType::Slime && m.slimeSize > 1) {
            int childSz = m.slimeSize / 2;
            for (int c = 0; c < 2; ++c) {
                Mob child;
                child.type = MobType::Slime;
                child.slimeSize = childSz;
                child.pos = m.pos + glm::vec3((c == 0 ? -0.35f : 0.35f), 0.1f, 0.0f);
                child.vel = glm::vec3(randF(-2.0f, 2.0f), 3.0f, randF(-2.0f, 2.0f));
                child.maxHealth = child.health = static_cast<float>(childSz * childSz);
                child.yaw = randF(0.0f, 360.0f);
                newlySpawned.push_back(child);
            }
        }
    }
    mobs.erase(std::remove_if(mobs.begin(), mobs.end(), [](const Mob& m) { return m.dead; }), mobs.end());
    for (auto& nm : newlySpawned) mobs.push_back(std::move(nm));

    // 2.5 Update End Crystals
    for (auto& ec : endCrystals) {
        ec.phase += dt * 2.4f;
    }
    endCrystals.erase(std::remove_if(endCrystals.begin(), endCrystals.end(), [](const EndCrystal& c) { return c.dead; }), endCrystals.end());

    // 3. Update dropped items + stack merging!
    for (size_t i = 0; i < drops.size(); ++i) {
        auto& d = drops[i];
        d.age += dt;
        if (d.pickupDelay > 0.0f) d.pickupDelay = std::max(0.0f, d.pickupDelay - dt);
        if (d.age > 300.0f) {
            d.dead = true;
            continue;
        }
        bool onG = false, inW = false, hCol = false;
        d.vel.x *= std::pow(0.91f, dt * 20.0f);
        d.vel.z *= std::pow(0.91f, dt * 20.0f);
        moveWithWorldCollision(d.pos, d.vel, 0.125f, 0.25f, 0.0f, onG, inW, hCol, dt, world, blocks);
        if (inW) d.vel.y = std::min(d.vel.y + 18.0f * dt, 2.2f);

        if (!d.dead && d.age > 0.4f && d.count < 64) {
            for (size_t j = i + 1; j < drops.size(); ++j) {
                auto& o = drops[j];
                if (o.dead || o.itemId != d.itemId || o.count >= 64) continue;
                if (glm::length(o.pos - d.pos) < 1.1f) {
                    int space = 64 - d.count;
                    int take = std::min(space, o.count);
                    d.count += take;
                    o.count -= take;
                    if (o.count <= 0) o.dead = true;
                    if (d.count >= 64) break;
                }
            }
        }
    }
    drops.erase(std::remove_if(drops.begin(), drops.end(), [](const DroppedItem& d) { return d.dead; }), drops.end());

    // 3.5 Update Falling Blocks (Sand, Red Sand, Gravel, Anvils)
    for (auto& fb : fallingBlocks) {
        fb.age += dt;
        fb.vel.y -= 16.0f * dt; // Mojang -0.04 b/tick^2
        fb.vel.y *= std::pow(0.98f, dt * 20.0f);
        bool onG = false, hCol = false;
        glm::vec3 pMinPos = fb.pos;
        world.moveBoxWithCollision(pMinPos, fb.vel, 0.48f, 0.96f, 0.0f, false, onG, hCol, dt);
        fb.pos = pMinPos;

        if (onG || fb.age > 25.0f || fb.pos.y < 1.5f) {
            int ix = static_cast<int>(std::floor(fb.pos.x));
            int iy = std::clamp(static_cast<int>(std::floor(fb.pos.y + 0.15f)), 1, CHUNK_H - 2);
            int iz = static_cast<int>(std::floor(fb.pos.z));
            BlockID cur = world.getBlock(ix, iy, iz);
            if (cur == Blocks::Air || blocks.get(cur).replaceable || cur == Blocks::Water || cur == Blocks::Lava) {
                world.setBlock(ix, iy, iz, fb.blockId, fb.meta);
            } else {
                const auto& bdef = blocks.get(fb.blockId);
                if (!bdef.dropItem.empty()) {
                    spawnDrop(bdef.dropItem, 1, fb.pos + glm::vec3(0.0f, 0.3f, 0.0f));
                }
            }
            fb.dead = true;
        }
    }
    fallingBlocks.erase(std::remove_if(fallingBlocks.begin(), fallingBlocks.end(), [](const FallingBlock& f) { return f.dead; }), fallingBlocks.end());

    // 3.8 Update Projectiles (Arrows, EnderPearls, Fireballs)
    for (auto& pr : projectiles) {
        pr.age += dt;
        if (pr.inGround) {
            if (pr.fromPlayer && pr.type == ProjectileType::Arrow && pr.age > 0.35f) {
                glm::vec3 pCenter = playerPos + glm::vec3(0.0f, 0.85f, 0.0f);
                if (glm::length(pCenter - pr.pos) < 1.35f) {
                    spawnDrop("arrow", 1, pr.pos, glm::vec3(0.0f), 0.0f);
                    pr.dead = true;
                    continue;
                }
            }
            if (pr.age > 45.0f) pr.dead = true;
            continue;
        }
        if (pr.age > 20.0f || pr.pos.y < -20.0f) {
            pr.dead = true;
            continue;
        }

        float grav = 0.0f;
        float drag = 0.99f;
        if (pr.type == ProjectileType::Arrow) { grav = 20.0f; drag = 0.99f; }
        else if (pr.type == ProjectileType::EnderPearl || pr.type == ProjectileType::Snowball || pr.type == ProjectileType::Egg) {
            grav = 12.0f; drag = 0.99f;
        } else {
            grav = 0.0f; drag = 1.0f;
        }

        pr.vel.y -= grav * dt;
        pr.vel *= std::pow(drag, dt * 20.0f);
        float speed = glm::length(pr.vel);
        glm::vec3 step = pr.vel * dt;
        float stepLen = glm::length(step);

        if (speed > 0.1f) {
            float h = std::hypot(pr.vel.x, pr.vel.z);
            pr.yaw = glm::degrees(std::atan2(pr.vel.x, pr.vel.z));
            pr.pitch = glm::degrees(std::atan2(pr.vel.y, std::max(0.0001f, h)));
        }

        // Check End Crystal hits
        for (auto& ec : endCrystals) {
            if (ec.dead) continue;
            if (glm::length((ec.pos + glm::vec3(0.0f, 1.0f, 0.0f)) - pr.pos) < 1.35f) {
                ec.dead = true;
                pr.dead = true;
                world.explode(ec.pos + glm::vec3(0.0f, 0.5f, 0.0f), 4.5f);
                spawnExplosionParticles(ec.pos + glm::vec3(0.0f, 0.8f, 0.0f));
                break;
            }
        }
        if (pr.dead) continue;

        // Check Mob hits
        if (pr.fromPlayer && speed > 0.5f) {
            int hitM = raycastMob(pr.pos, step / std::max(0.0001f, stepLen), stepLen + 0.35f);
            if (hitM >= 0) {
                if (pr.type == ProjectileType::GhastFireball) {
                    world.explode(pr.pos, 2.4f);
                    spawnExplosionParticles(pr.pos);
                    damageMob(hitM, 30.0f, pr.vel, sound);
                } else {
                    damageMob(hitM, pr.damage, pr.vel, sound);
                    if (pr.type == ProjectileType::Arrow && sound) {
                        sound->playEvent("entity.arrow.hit", pr.pos, true, 0.8f, 1.0f);
                    }
                }
                pr.dead = true;
                continue;
            }
        }

        // Check Player hits (enemy projectiles)
        if (!pr.fromPlayer && !playerCreative) {
            AABB pBox(playerPos - glm::vec3(0.32f, 0.0f, 0.32f), playerPos + glm::vec3(0.32f, 1.80f, 0.32f));
            if (pBox.intersects(AABB(pr.pos - glm::vec3(0.2f), pr.pos + glm::vec3(0.2f)))) {
                if (pr.type == ProjectileType::GhastFireball) {
                    world.explode(pr.pos, 1.8f);
                    spawnExplosionParticles(pr.pos);
                }
                outPlayerDamage += pr.damage;
                if (speed > 0.1f) outKnockback += glm::normalize(pr.vel) * 5.0f;
                pr.dead = true;
                continue;
            }
        }

        // Check World block impact
        RaycastHit bhit = (stepLen > 1e-4f) ? world.raycast(pr.pos, step / stepLen, stepLen, false) : RaycastHit{};
        if (bhit.hit && blocks.get(bhit.blockId).solid) {
            if (pr.type == ProjectileType::Arrow) {
                pr.pos = bhit.hitPoint - (step / std::max(0.0001f, stepLen)) * 0.05f;
                pr.vel = glm::vec3(0.0f);
                pr.inGround = true;
                pr.age = 0.0f;
                if (sound) sound->playEvent("entity.arrow.hit", pr.pos, true, 0.65f, 1.0f);
            } else if (pr.type == ProjectileType::EnderPearl) {
                outPearlTeleport = glm::vec3(bhit.placePos) + glm::vec3(0.5f, 0.1f, 0.5f);
                outHasPearlTeleport = true;
                if (blocks.particlePortalLayer() > 0) {
                    for (int k = 0; k < 16; ++k) {
                        spawnParticle(outPearlTeleport + glm::vec3(0, 0.8f, 0),
                                      glm::vec3(randF(-2.0f, 2.0f), randF(0.2f, 2.5f), randF(-2.0f, 2.0f)),
                                      blocks.particlePortalLayer(), glm::vec4(0.75f, 0.25f, 0.98f, 1.0f), 0.16f, 0.7f, 0.0f, true);
                    }
                }
                pr.dead = true;
            } else if (pr.type == ProjectileType::GhastFireball) {
                world.explode(bhit.hitPoint, 2.0f);
                spawnExplosionParticles(bhit.hitPoint);
                if (!playerCreative && glm::length(playerPos - bhit.hitPoint) < 3.5f) {
                    outPlayerDamage += 4.0f;
                    outKnockback += glm::normalize(playerPos - bhit.hitPoint + glm::vec3(0, 0.5f, 0)) * 7.0f;
                }
                pr.dead = true;
            } else if (pr.type == ProjectileType::BlazeFireball) {
                BlockID cur = world.getBlock(bhit.placePos.x, bhit.placePos.y, bhit.placePos.z);
                if (cur == Blocks::Air) world.setBlock(bhit.placePos.x, bhit.placePos.y, bhit.placePos.z, Blocks::Fire);
                pr.dead = true;
            } else {
                pr.dead = true;
            }
        } else {
            pr.pos += step;
            if (pr.type == ProjectileType::Arrow && pr.crit && blocks.particleCritLayer() > 0) {
                spawnParticle(pr.pos, glm::vec3(0.0f), blocks.particleCritLayer(),
                              glm::vec4(1.0f, 0.95f, 0.7f, 0.9f), 0.11f, 0.28f, 0.0f, true);
            } else if (pr.type == ProjectileType::EnderPearl && blocks.particlePortalLayer() > 0) {
                spawnParticle(pr.pos, glm::vec3(0.0f), blocks.particlePortalLayer(),
                              glm::vec4(0.7f, 0.2f, 0.95f, 0.9f), 0.12f, 0.35f, 0.0f, true);
            } else if ((pr.type == ProjectileType::GhastFireball || pr.type == ProjectileType::BlazeFireball) &&
                       blocks.particleFlameLayer() > 0) {
                spawnParticle(pr.pos, glm::vec3(0, 0.3f, 0), blocks.particleFlameLayer(),
                              glm::vec4(1.0f), 0.16f, 0.30f, 0.0f, true);
            }
        }
    }
    projectiles.erase(std::remove_if(projectiles.begin(), projectiles.end(), [](const Projectile& p) { return p.dead; }), projectiles.end());

    // 4. Update Primed TNT
    for (auto& t : tnts) {
        t.fuse -= dt;
        bool onG = false, inW = false, hCol = false;
        t.vel.x *= std::pow(0.98f, dt * 20.0f);
        t.vel.z *= std::pow(0.98f, dt * 20.0f);
        moveWithWorldCollision(t.pos, t.vel, 0.42f, 0.92f, 0.0f, onG, inW, hCol, dt, world, blocks);
        if (blocks.particleSmokeLayer() > 0 && randInt(3) == 0) {
            spawnParticle(t.pos + glm::vec3(0, 0.98f, 0), glm::vec3(0, 0.8f, 0),
                          blocks.particleSmokeLayer(), glm::vec4(0.45f, 0.45f, 0.45f, 0.8f), 0.12f, 0.45f, 0.0f);
        }
        if (t.fuse <= 0.0f) {
            world.explode(t.pos + glm::vec3(0.0f, 0.5f, 0.0f), 4.2f);
            spawnExplosionParticles(t.pos + glm::vec3(0.0f, 0.5f, 0.0f));
            float distP = glm::length(playerPos - t.pos);
            if (!playerCreative && distP < 6.5f) {
                outPlayerDamage += std::max(2.0f, (6.5f - distP) * 3.0f);
                outKnockback += glm::normalize(playerPos - t.pos + glm::vec3(0, 0.5f, 0)) * 12.0f;
            }
            t.dead = true;
        }
    }
    tnts.erase(std::remove_if(tnts.begin(), tnts.end(), [](const PrimedTNT& t) { return t.dead; }), tnts.end());

    // 5. Update particles
    for (auto& p : particles) {
        p.life -= dt;
        p.vel.y -= p.gravity * dt;
        p.pos += p.vel * dt;
    }
    particles.erase(std::remove_if(particles.begin(), particles.end(), [](const Particle& p) { return p.life <= 0.0f; }), particles.end());

    // 6. Update Experience Orbs (magnetic attraction + chime pickup)
    glm::vec3 xpTarget = playerPos + glm::vec3(0.0f, 0.72f, 0.0f);
    for (auto& orb : expOrbs) {
        orb.age += dt;
        if (orb.age > 180.0f) { orb.dead = true; continue; }
        glm::vec3 toP = xpTarget - orb.pos;
        float distP = glm::length(toP);
        if (distP < 7.25f && distP > 0.001f) {
            float pullStrength = 1.0f - (distP / 7.25f);
            float pullSpd = 6.5f + pullStrength * pullStrength * 14.0f;
            glm::vec3 want = (toP / distP) * pullSpd;
            orb.vel += (want - orb.vel) * std::min(1.0f, 14.0f * dt);
            orb.pos += orb.vel * dt;
        } else {
            bool onG = false, inW = false, hCol = false;
            orb.vel.x *= std::pow(0.91f, dt * 20.0f);
            orb.vel.z *= std::pow(0.91f, dt * 20.0f);
            moveWithWorldCollision(orb.pos, orb.vel, 0.14f, 0.28f, 0.0f, onG, inW, hCol, dt, world, blocks);
            if (inW) orb.vel.y = std::min(orb.vel.y + 18.0f * dt, 2.2f);
        }
        if (glm::length(xpTarget - orb.pos) < 1.25f) {
            outPlayerXp += orb.xpValue;
            orb.dead = true;
            if (sound && xpSoundCooldown_ <= 0.0f) {
                xpSoundCooldown_ = 0.07f;
                sound->playEvent("entity.experience_orb.pickup", playerPos, false, 0.25f, randF(0.65f, 1.25f));
            }
        }
    }
    expOrbs.erase(std::remove_if(expOrbs.begin(), expOrbs.end(), [](const ExpOrb& o) { return o.dead; }), expOrbs.end());
}

bool EntityManager::tryDeflectOrHitSpecial(const glm::vec3& origin, const glm::vec3& dir, float maxDist,
                                           World& world, SoundEngine* sound) {
    glm::vec3 rd = glm::normalize(dir);
    for (auto& pr : projectiles) {
        if (pr.dead || pr.type != ProjectileType::GhastFireball) continue;
        glm::vec3 toP = pr.pos - origin;
        float proj = glm::dot(toP, rd);
        if (proj >= 0.0f && proj <= maxDist + 1.0f) {
            float perp = glm::length(toP - rd * proj);
            if (perp < 1.25f) {
                pr.vel = rd * 22.0f;
                pr.fromPlayer = true;
                pr.age = 0.0f;
                if (sound) sound->playEvent("entity.ghast.shoot", pr.pos, true, 1.0f, 1.2f);
                return true;
            }
        }
    }
    for (auto& ec : endCrystals) {
        if (ec.dead) continue;
        glm::vec3 center = ec.pos + glm::vec3(0.0f, 1.0f, 0.0f);
        glm::vec3 toC = center - origin;
        float proj = glm::dot(toC, rd);
        if (proj >= 0.0f && proj <= maxDist + 0.8f) {
            float perp = glm::length(toC - rd * proj);
            if (perp < 1.15f) {
                ec.dead = true;
                world.explode(ec.pos + glm::vec3(0.0f, 0.5f, 0.0f), 4.8f);
                spawnExplosionParticles(center);
                return true;
            }
        }
    }
    return false;
}

int EntityManager::raycastMob(const glm::vec3& origin, const glm::vec3& dir, float maxDist) const {
    glm::vec3 rd = glm::normalize(dir);
    int bestIdx = -1;
    float bestT = maxDist;
    for (size_t i = 0; i < mobs.size(); ++i) {
        const Mob& m = mobs[i];
        float hw = m.width() * 0.55f;
        glm::vec3 mn(m.pos.x - hw, m.pos.y, m.pos.z - hw);
        glm::vec3 mx(m.pos.x + hw, m.pos.y + m.height(), m.pos.z + hw);

        float tmin = 0.0f, tmax = bestT;
        bool hit = true;
        for (int ax = 0; ax < 3; ++ax) {
            if (std::abs(rd[ax]) < 1e-6f) {
                if (origin[ax] < mn[ax] || origin[ax] > mx[ax]) { hit = false; break; }
            } else {
                float ood = 1.0f / rd[ax];
                float t1 = (mn[ax] - origin[ax]) * ood;
                float t2 = (mx[ax] - origin[ax]) * ood;
                if (t1 > t2) std::swap(t1, t2);
                tmin = std::max(tmin, t1);
                tmax = std::min(tmax, t2);
                if (tmin > tmax) { hit = false; break; }
            }
        }
        if (hit && tmin < bestT) {
            bestT = tmin;
            bestIdx = static_cast<int>(i);
        }
    }
    return bestIdx;
}

void EntityManager::damageMob(int idx, float dmg, const glm::vec3& knockDir, SoundEngine* sound, float knockMult) {
    if (idx < 0 || idx >= static_cast<int>(mobs.size())) return;
    Mob& m = mobs[idx];
    if (m.dead || m.invulnTimer > 0.0f) return;

    m.health -= dmg;
    m.invulnTimer = 0.48f;
    m.hurtFlash = 0.45f;
    m.panicTimer = 3.8f;
    if (m.type == MobType::Enderman) {
        m.aggro = true;
        if (m.health > 0.0f && (randInt(4) == 0)) {
            m.pos.x += randF(-5.0f, 5.0f);
            m.pos.z += randF(-5.0f, 5.0f);
            if (sound) sound->playEvent("entity.enderman.teleport", m.pos, true, 1.0f, 1.0f);
        }
    }
    if (m.type == MobType::IronGolem) {
        m.aggro = true;
        m.panicTimer = 28.0f;
    }
    if (m.type != MobType::EnderDragon) {
        glm::vec3 k = glm::vec3(knockDir.x, 0.0f, knockDir.z);
        if (glm::length(k) > 0.01f) k = glm::normalize(k);
        float kScale = (m.type == MobType::IronGolem) ? 1.8f : (4.8f * knockMult);
        m.vel.x = m.vel.x * 0.45f + k.x * kScale;
        m.vel.z = m.vel.z * 0.45f + k.z * kScale;
        float maxH = (m.type == MobType::IronGolem) ? 2.4f : (5.5f * std::clamp(knockMult, 0.5f, 1.8f));
        float hLen = std::hypot(m.vel.x, m.vel.z);
        if (hLen > maxH) {
            m.vel.x *= (maxH / hLen);
            m.vel.z *= (maxH / hLen);
        }
        m.vel.y = (m.type == MobType::IronGolem) ? 2.4f : std::clamp(4.3f * (0.85f + 0.15f * knockMult), 3.8f, 5.8f);
    }

    if (m.health <= 0.0f) {
        m.dead = true;
        auto mobEntityId = [](MobType t) -> std::string {
            switch (t) {
                case MobType::Pig: return "pig";
                case MobType::Cow: return "cow";
                case MobType::Sheep: return "sheep";
                case MobType::Chicken: return "chicken";
                case MobType::Zombie: return "zombie";
                case MobType::Creeper: return "creeper";
                case MobType::Skeleton: return "skeleton";
                case MobType::WitherSkeleton: return "wither_skeleton";
                case MobType::Spider: return "spider";
                case MobType::Slime: return "slime";
                case MobType::Blaze: return "blaze";
                case MobType::Villager: return "villager";
                case MobType::IronGolem: return "iron_golem";
                case MobType::Enderman: return "enderman";
                case MobType::Ghast: return "ghast";
                case MobType::Piglin: return "piglin";
                case MobType::EnderDragon: return "ender_dragon";
            }
            return "zombie";
        };
        pendingKilledMobs.push_back(mobEntityId(m.type));
        if (!m.isBaby) {
            int xpDrop = 0;
            if (m.type == MobType::EnderDragon) xpDrop = 500;
            else if (m.type == MobType::Blaze) xpDrop = 10;
            else if (m.type == MobType::Zombie || m.type == MobType::Skeleton || m.type == MobType::Creeper ||
                     m.type == MobType::Spider || m.type == MobType::Enderman || m.type == MobType::Piglin ||
                     m.type == MobType::WitherSkeleton || m.type == MobType::Ghast || m.type == MobType::Slime) xpDrop = 5;
            else if (m.type != MobType::Villager && m.type != MobType::IronGolem) xpDrop = 2;
            if (xpDrop > 0) spawnXpOrbs(m.pos + glm::vec3(0.0f, 0.5f, 0.0f), xpDrop);
        }
        if (sound) sound->playEvent(mobSoundPrefix(m.type) + "death", m.pos, m.type != MobType::EnderDragon, 1.0f, 1.0f);
        if (m.type == MobType::Pig) spawnDrop("porkchop", 1 + randInt(2), m.pos + glm::vec3(0, 0.5f, 0));
        else if (m.type == MobType::Cow) {
            spawnDrop("beef", 1 + randInt(2), m.pos + glm::vec3(0, 0.5f, 0));
            spawnDrop("leather", 1, m.pos + glm::vec3(0, 0.5f, 0));
        } else if (m.type == MobType::Sheep && !m.sheared) {
            spawnDrop("white_wool", 1, m.pos + glm::vec3(0, 0.5f, 0));
            spawnDrop("mutton", 1 + randInt(2), m.pos + glm::vec3(0, 0.5f, 0));
        } else if (m.type == MobType::Chicken) {
            spawnDrop("chicken", 1, m.pos + glm::vec3(0, 0.5f, 0));
            spawnDrop("feather", 1 + randInt(2), m.pos + glm::vec3(0, 0.5f, 0));
        } else if (m.type == MobType::Zombie) spawnDrop("rotten_flesh", 1 + randInt(2), m.pos + glm::vec3(0, 0.5f, 0));
        else if (m.type == MobType::Creeper) spawnDrop("gunpowder", 1 + randInt(2), m.pos + glm::vec3(0, 0.5f, 0));
        else if (m.type == MobType::Skeleton) {
            spawnDrop("bone", 1 + randInt(2), m.pos + glm::vec3(0, 0.5f, 0));
            spawnDrop("arrow", 1 + randInt(2), m.pos + glm::vec3(0, 0.5f, 0));
        } else if (m.type == MobType::WitherSkeleton) {
            spawnDrop("coal", 1, m.pos + glm::vec3(0, 0.5f, 0));
            spawnDrop("bone", 1 + randInt(2), m.pos + glm::vec3(0, 0.5f, 0));
        } else if (m.type == MobType::Spider) {
            spawnDrop("string", 1 + randInt(2), m.pos + glm::vec3(0, 0.5f, 0));
            if (randInt(2) == 0) spawnDrop("spider_eye", 1, m.pos + glm::vec3(0, 0.5f, 0));
        } else if (m.type == MobType::Slime && m.slimeSize == 1) {
            spawnDrop("slime_ball", 1 + randInt(2), m.pos + glm::vec3(0, 0.3f, 0));
        } else if (m.type == MobType::Blaze) {
            spawnDrop("blaze_rod", 1 + randInt(2), m.pos + glm::vec3(0, 0.6f, 0));
        } else if (m.type == MobType::IronGolem) {
            spawnDrop("iron_ingot", 3 + randInt(3), m.pos + glm::vec3(0, 0.8f, 0));
            spawnDrop("poppy", 1, m.pos + glm::vec3(0, 0.8f, 0));
        } else if (m.type == MobType::Enderman) {
            spawnDrop("ender_pearl", 1, m.pos + glm::vec3(0, 0.8f, 0));
        } else if (m.type == MobType::Ghast) {
            spawnDrop("ghast_tear", 1, m.pos + glm::vec3(0, 0.8f, 0));
            spawnDrop("gunpowder", 1, m.pos + glm::vec3(0, 0.8f, 0));
        } else if (m.type == MobType::Piglin) {
            spawnDrop("quartz", 1 + randInt(2), m.pos + glm::vec3(0, 0.5f, 0));
        } else if (m.type == MobType::EnderDragon) {
            dragonKilledPending_ = true;
            spawnExplosionParticles(m.pos);
            spawnDrop("diamond", 4, m.pos);
        }
    } else {
        if (sound) sound->playEvent(mobSoundPrefix(m.type) + "hurt", m.pos, true, 1.0f, 1.0f);
    }
}

const Mob* EntityManager::findEnderDragon() const {
    for (const auto& m : mobs) {
        if (!m.dead && m.type == MobType::EnderDragon) return &m;
    }
    return nullptr;
}

const EndCrystal* EntityManager::findHealingCrystalForDragon(const Mob& dragon) const {
    const EndCrystal* best = nullptr;
    float bestD = 32.0f;
    for (const auto& ec : endCrystals) {
        if (ec.dead) continue;
        float d = glm::length(ec.pos - dragon.pos);
        if (d < bestD) { bestD = d; best = &ec; }
    }
    return best;
}

} // namespace mc
