#include "entity/Player.hpp"

#include <algorithm>
#include <cmath>

namespace mc {

namespace {
bool isStorageContainer(BlockID id, const BlockRegistry& blocks) {
    if (id == Blocks::Chest || id == Blocks::TrappedChest) return true;
    const std::string& name = blocks.get(id).name;
    return name == "barrel" || name.find("copper_chest") != std::string::npos ||
           name.find("shulker_box") != std::string::npos;
}

int xpNeededForNextLevel(int lvl) {
    if (lvl >= 30) return 112 + (lvl - 30) * 9;
    if (lvl >= 15) return 37 + (lvl - 15) * 5;
    return 7 + lvl * 2;
}

float wrapAngleDegP(float a) {
    while (a > 180.0f) a -= 360.0f;
    while (a < -180.0f) a += 360.0f;
    return a;
}
} // namespace

float Player::attackSpeedForItem(const ItemDef* def) const {
    if (!def) return 4.0f;
    const std::string& id = def->id;
    if (def->toolType == ToolType::Sword || id.find("_sword") != std::string::npos) return 1.6f;
    if (def->toolType == ToolType::Axe || id.find("_axe") != std::string::npos) {
        if (id == "wooden_axe" || id == "stone_axe") return 0.8f;
        if (id == "iron_axe" || id == "copper_axe") return 0.9f;
        return 1.0f;
    }
    if (def->toolType == ToolType::Pickaxe || id.find("_pickaxe") != std::string::npos) return 1.2f;
    if (def->toolType == ToolType::Shovel || id.find("_shovel") != std::string::npos) return 1.0f;
    if (id.find("_hoe") != std::string::npos) {
        if (id == "wooden_hoe") return 1.0f;
        if (id == "stone_hoe") return 2.0f;
        if (id == "iron_hoe" || id == "copper_hoe") return 3.0f;
        return 4.0f;
    }
    if (id == "trident") return 1.1f;
    if (id == "mace") return 0.6f;
    return 4.0f;
}

void Player::reset(const glm::vec3& spawnPos, GameMode m) {
    pos = spawnPos;
    respawnPos = spawnPos;
    hasBedRespawn = false;
    vel = glm::vec3(0.0f);
    yaw = -90.0f;
    bodyYaw = -90.0f;
    pitch = 0.0f;
    attackRecharge = 1.0f;
    mode = m;
    flying = (m == GameMode::Creative);
    health = maxHealth = 20.0f;
    hunger = 20.0f;
    saturation = 5.0f;
    airBubbles = 20.0f;
    xpTotal = 0;
    xpLevel = 0;
    xpProgress = 0.0f;
    fallDistance_ = 0.0f;
    isMining = false;
    miningProgress = 0.0f;
    portalProgress = 0.0f;
    portalCooldown = 0.0f;
    pendingTravel = PortalTravelType::None;
    fireTimer_ = 0.0f;
    fireSeconds = 0.0f;
    armorPoints = 0;
    blocking = false;
    blockAnim = 0.0f;
    swimming = false;
    onLadder = false;
    inCobweb = false;
    smoothEyeHeight = 1.62f;
    smoothFovOffset = 0.0f;
    hurtTiltAngle = 0.0f;
    equipOffset = 0.0f;
    eatProgress = 0.0f;
    bowPull = 0.0f;
    hotbarFadeTimer = 2.2f;
    blinkHeartsTimer = 0.0f;
    actionBarMsg.clear();
    actionBarTimer = 0.0f;
    mineParticleAccum_ = 0.0f;
    sprintParticleAccum_ = 0.0f;
    wasDrawingBow_ = false;
    allowFlying = (m == GameMode::Creative);
    remotePlayReady = false;
    pendingUseItemAir = false;
    pendingRemoteActions.clear();
    if (m == GameMode::Creative) inventory.setupCreativeDefaults();
    else inventory.setupSurvivalDefaults();
    lastHeldItemId_ = inventory.heldStack().itemId;
}

void Player::addXp(int amount) {
    if (amount <= 0) return;
    xpTotal += amount;
    int rem = xpTotal;
    int lvl = 0;
    while (true) {
        int need = xpNeededForNextLevel(lvl);
        if (rem < need) {
            xpLevel = lvl;
            xpProgress = static_cast<float>(rem) / static_cast<float>(need);
            break;
        }
        rem -= need;
        ++lvl;
    }
}

void Player::applyDamage(float dmg, const glm::vec3& knockback, SoundEngine* sound, bool canBlock) {
    if (mode == GameMode::Creative || dmg <= 0.0f || health <= 0.0f) return;
    if (canBlock && blocking) {
        if (sound) sound->playEvent("item.shield.block", pos, false, 0.9f, 1.0f);
        vel += knockback * 0.25f;
        pendingTriggers.push_back({"deflected_projectile", ""});
        return;
    }
    if (canBlock && armorPoints > 0) {
        float red = std::min(20.0f, static_cast<float>(armorPoints)) / 25.0f;
        dmg *= (1.0f - red);
    }
    health = std::max(0.0f, health - dmg);
    hurtTimer = 0.35f;
    blinkHeartsTimer = 0.70f;
    hurtTiltAngle = (glm::length(knockback) > 0.01f && glm::dot(rightDir(), knockback) < 0.0f) ? 12.0f : -12.0f;
    vel += knockback;
    if (sound) {
        sound->playEvent("entity.player.hurt", pos, false, 1.0f, 1.0f);
    }
}

void Player::handleSpaceTap() {
    if (mode != GameMode::Creative && !allowFlying) return;
    if (elapsed_ - lastSpaceTapTime_ < 0.32f) {
        flying = !flying;
        if (flying) {
            vel.y = std::max(vel.y, 0.0f);
            swimming = false;
        }
        lastSpaceTapTime_ = -10.0f;
    } else {
        lastSpaceTapTime_ = elapsed_;
    }
}

bool Player::collidesWithWorld(const glm::vec3& testPos, float testHeight, const World& world) const {
    AABB box(testPos - glm::vec3(HALF_WIDTH, 0.0f, HALF_WIDTH),
             testPos + glm::vec3(HALF_WIDTH, testHeight, HALF_WIDTH));
    std::vector<AABB> aabbs;
    world.gatherCollisionAABBs(box, aabbs);
    for (const AABB& c : aabbs) {
        if (box.intersects(c)) return true;
    }
    return false;
}

void Player::moveAndCollide(float dt, const World& world) {
    bool sneakGuard = sneaking && onGround && !flying;
    world.moveBoxWithCollision(pos, vel, HALF_WIDTH, currentHeight(), 0.60f, sneakGuard, onGround, horizCollided_, dt);
}

void Player::update(float dt, const PlayerInput& in, World& world, const BlockRegistry& blocks,
                    const BiomeRegistry& biomes, EntityManager& entities, SoundEngine* sound) {
    elapsed_ += dt;
    armorPoints = inventory.totalArmorPoints(blocks);
    if (hurtTimer > 0.0f) hurtTimer = std::max(0.0f, hurtTimer - dt);
    if (blinkHeartsTimer > 0.0f) blinkHeartsTimer = std::max(0.0f, blinkHeartsTimer - dt);
    if (hotbarFadeTimer > 0.0f) hotbarFadeTimer = std::max(0.0f, hotbarFadeTimer - dt);
    if (actionBarTimer > 0.0f) {
        actionBarTimer = std::max(0.0f, actionBarTimer - dt);
        if (actionBarTimer <= 0.0f) actionBarMsg.clear();
    }
    hurtTiltAngle *= std::max(0.0f, 1.0f - 8.5f * dt);
    if (swingTimer > 0.0f) swingTimer = std::max(0.0f, swingTimer - dt * 3.333f);
    if (breakCooldown_ > 0.0f) breakCooldown_ = std::max(0.0f, breakCooldown_ - dt);
    if (placeCooldown_ > 0.0f) placeCooldown_ = std::max(0.0f, placeCooldown_ - dt);
    if (cactusTimer_ > 0.0f) cactusTimer_ = std::max(0.0f, cactusTimer_ - dt);
    if (fireSeconds > 0.0f) fireSeconds = std::max(0.0f, fireSeconds - dt);

    const std::string& curHeldId = inventory.heldStack().itemId;
    const ItemDef* heldDefNow = curHeldId.empty() ? nullptr : blocks.findItem(curHeldId);
    attackRecharge = std::min(1.0f, attackRecharge + dt * attackSpeedForItem(heldDefNow));

    if (inventory.selectedHotbar != lastHotbarSlot_ || curHeldId != lastHeldItemId_) {
        lastHotbarSlot_ = inventory.selectedHotbar;
        lastHeldItemId_ = curHeldId;
        hotbarFadeTimer = 2.4f;
        attackRecharge = 0.0f;
        equipOffset = 0.85f;
        eatProgress = 0.0f;
        bowPull = 0.0f;
        wasDrawingBow_ = false;
    }
    float rechargeDip = std::max(0.0f, (1.0f - attackRecharge) * 0.42f);
    equipOffset = std::max(0.0f, equipOffset - dt * 4.5f);
    if (!isMining && attackRecharge < 0.99f) {
        equipOffset = std::max(equipOffset, rechargeDip);
    }

    // Check fluids & climbables & cobwebs
    BlockID feetBlock = world.getBlock(static_cast<int>(std::floor(pos.x)), static_cast<int>(std::floor(pos.y + 0.1f)), static_cast<int>(std::floor(pos.z)));
    BlockID bodyBlock = world.getBlock(static_cast<int>(std::floor(pos.x)), static_cast<int>(std::floor(pos.y + 0.9f)), static_cast<int>(std::floor(pos.z)));
    glm::vec3 eyeCur = eyePosition();
    BlockID eyeBlock = world.getBlock(static_cast<int>(std::floor(eyeCur.x)), static_cast<int>(std::floor(eyeCur.y)), static_cast<int>(std::floor(eyeCur.z)));

    inWater = world.isWaterAt(static_cast<int>(std::floor(pos.x)), static_cast<int>(std::floor(pos.y + 0.1f)), static_cast<int>(std::floor(pos.z))) ||
              world.isWaterAt(static_cast<int>(std::floor(pos.x)), static_cast<int>(std::floor(pos.y + 0.9f)), static_cast<int>(std::floor(pos.z)));
    eyesInWater = world.isWaterAt(static_cast<int>(std::floor(eyeCur.x)), static_cast<int>(std::floor(eyeCur.y)), static_cast<int>(std::floor(eyeCur.z)));
    bool inLava = (feetBlock == Blocks::Lava || bodyBlock == Blocks::Lava);
    eyesInLava = (eyeBlock == Blocks::Lava);
    bool inFire = (feetBlock == Blocks::Fire || bodyBlock == Blocks::Fire);
    onLadder = !flying && (blocks.isClimbable(feetBlock) || blocks.isClimbable(bodyBlock));
    inCobweb = !flying && (feetBlock == Blocks::Cobweb || bodyBlock == Blocks::Cobweb);

    if (inFire || inLava) fireSeconds = std::max(fireSeconds, inLava ? 6.0f : 4.0f);
    if (inWater) fireSeconds = 0.0f;

    // Sneak & Swimming pose transitions (with head-clearance checks!)
    bool wantSneak = in.sneak && !flying && !swimming;
    if (wantSneak) {
        sneaking = true;
    } else if (sneaking) {
        if (!collidesWithWorld(pos, HEIGHT, world)) {
            sneaking = false;
        }
    }

    bool wantSprint = in.sprint && in.forward && !sneaking && (hunger > 6.0f || mode == GameMode::Creative);
    if (inWater && !flying && wantSprint && in.forward) {
        swimming = true;
    } else if (swimming) {
        if (!inWater || !in.forward) {
            if (!collidesWithWorld(pos, HEIGHT, world)) {
                swimming = false;
            }
        }
    }
    sprinting = wantSprint && eatProgress <= 0.0f && bowPull <= 0.0f && !blocking;

    // Smooth camera eye height & dynamic FOV offset
    smoothEyeHeight += (targetEyeHeight() - smoothEyeHeight) * std::min(1.0f, 13.0f * dt);
    float targetFovOff = 0.0f;
    if (sprinting) targetFovOff += 7.5f;
    if (bowPull > 0.01f) targetFovOff -= bowPull * 14.0f;
    if (eyesInWater) targetFovOff -= 7.0f;
    smoothFovOffset += (targetFovOff - smoothFovOffset) * std::min(1.0f, 10.0f * dt);

    // Portals
    bool inNetherPortal = (feetBlock == Blocks::NetherPortal || bodyBlock == Blocks::NetherPortal || eyeBlock == Blocks::NetherPortal);
    bool inEndPortal = (feetBlock == Blocks::EndPortal || bodyBlock == Blocks::EndPortal);

    if (!inNetherPortal && !inEndPortal && portalCooldown > 0.0f) {
        portalCooldown = std::max(0.0f, portalCooldown - dt);
    }
    if (inNetherPortal && portalCooldown <= 0.0f) {
        float rate = (mode == GameMode::Creative) ? 2.4f : 0.45f;
        if (portalProgress == 0.0f && sound) {
            sound->playEvent("block.portal.ambient", pos, false, 0.7f, 1.0f);
        }
        portalProgress = std::min(1.0f, portalProgress + dt * rate);
        if (portalProgress >= 1.0f) {
            portalProgress = 0.0f;
            portalCooldown = 3.0f;
            pendingTravel = PortalTravelType::Nether;
            portalOriginPos = pos;
            if (sound) sound->playEvent("block.portal.travel", pos, false, 0.85f, 1.0f);
        }
    } else {
        portalProgress = std::max(0.0f, portalProgress - dt * 2.5f);
    }

    if (inEndPortal && portalCooldown <= 0.0f) {
        portalCooldown = 3.0f;
        pendingTravel = PortalTravelType::End;
        portalOriginPos = pos;
        if (sound) sound->playEvent("block.portal.travel", pos, false, 0.9f, 1.0f);
    }

    if (inWater && !wasInWater_ && vel.y < -2.6f) {
        if (sound) sound->playEvent("entity.player.splash", pos, false, 0.85f, 1.0f);
        int splashLayer = (blocks.particleSplashLayer() > 0) ? blocks.particleSplashLayer() : blocks.particleBubbleLayer();
        if (splashLayer > 0) {
            for (int si = 0; si < 12; ++si) {
                float ang = static_cast<float>(si) * 0.5236f;
                entities.spawnParticle(
                    pos + glm::vec3(std::cos(ang) * 0.35f, 0.65f, std::sin(ang) * 0.35f),
                    glm::vec3(std::cos(ang) * 1.8f, 1.8f + (si % 3) * 0.6f, std::sin(ang) * 1.8f),
                    splashLayer, glm::vec4(0.65f, 0.85f, 1.0f, 0.95f), 0.16f, 0.45f, 9.0f, false);
            }
        }
    }
    wasInWater_ = inWater;
    wasInLava_ = inLava;

    // Horizontal movement vector
    float yr = glm::radians(yaw);
    glm::vec3 fwdFlat(std::cos(yr), 0.0f, std::sin(yr));
    glm::vec3 rightFlat(-fwdFlat.z, 0.0f, fwdFlat.x);
    glm::vec3 wish(0.0f);
    if (in.forward) wish += fwdFlat;
    if (in.backward) wish -= fwdFlat;
    if (in.right) wish += rightFlat;
    if (in.left) wish -= rightFlat;
    bool hasMoveInput = (glm::length(wish) > 0.01f);
    if (hasMoveInput) wish = glm::normalize(wish);

    // Smooth torso/bodyYaw separation (head turns immediately, shoulders follow within +-45 deg like Mojang)
    if (hasMoveInput) {
        float moveYaw = glm::degrees(std::atan2(wish.z, wish.x));
        // If strafing/backpedaling keep torso facing forward hemisphere within +-45 deg of look yaw
        if (std::abs(wrapAngleDegP(moveYaw - yaw)) > 110.0f) moveYaw = yaw;
        bodyYaw = wrapAngleDegP(bodyYaw + wrapAngleDegP(moveYaw - bodyYaw) * std::min(1.0f, 10.0f * dt));
    }
    float headDiff = wrapAngleDegP(yaw - bodyYaw);
    if (std::abs(headDiff) > 45.0f) {
        bodyYaw = wrapAngleDegP(yaw - (headDiff > 0.0f ? 45.0f : -45.0f));
    } else if (!hasMoveInput && std::abs(headDiff) > 0.5f) {
        bodyYaw = wrapAngleDegP(bodyYaw + headDiff * std::min(1.0f, 2.4f * dt));
    }

    float moveSpeed = 4.317f;
    if (flying) moveSpeed = sprinting ? 21.78f : 10.89f;
    else if (swimming) moveSpeed = 5.45f;
    else if (inWater) moveSpeed = sprinting ? 4.20f : 2.20f;
    else if (sneaking) moveSpeed = 1.295f;
    else if (sprinting) moveSpeed = 5.612f;

    if (eatProgress > 0.0f || bowPull > 0.01f || blocking) {
        moveSpeed *= 0.32f;
    }

    BlockID underBlock = world.getBlock(static_cast<int>(std::floor(pos.x)),
                                        static_cast<int>(std::floor(pos.y - 0.15f)),
                                        static_cast<int>(std::floor(pos.z)));
    if (onGround && underBlock == Blocks::SoulSand) {
        moveSpeed *= 0.42f;
    }

    float slip = onGround ? blocks.getSlipperiness(underBlock) : 0.91f;

    if (flying) {
        float flyAccel = hasMoveInput ? 12.0f : 9.0f;
        vel.x = vel.x + (wish.x * moveSpeed - vel.x) * std::min(1.0f, flyAccel * dt);
        vel.z = vel.z + (wish.z * moveSpeed - vel.z) * std::min(1.0f, flyAccel * dt);
    } else if (swimming) {
        glm::vec3 look3D = forwardDir();
        glm::vec3 swimWish = look3D * (in.forward ? 1.0f : (in.backward ? -1.0f : 0.0f)) +
                             rightFlat * ((in.right ? 1.0f : 0.0f) - (in.left ? 1.0f : 0.0f));
        if (glm::length(swimWish) > 0.01f) swimWish = glm::normalize(swimWish);
        float swimAccel = 7.5f;
        vel += (swimWish * moveSpeed - vel) * std::min(1.0f, swimAccel * dt);
        if (in.jump) vel.y = std::min(vel.y + 14.0f * dt, 4.2f);
    } else if (onGround) {
        // Authentic Mojang ground slipperiness (0.60 normal, 0.98 ice, 0.989 blue ice)
        if (slip > 0.70f) {
            float tickDrag = std::pow(slip * 0.91f, dt * 20.0f);
            vel.x *= tickDrag;
            vel.z *= tickDrag;
            if (hasMoveInput) {
                float iceAccel = (slip > 0.985f) ? 3.2f : 4.2f;
                vel.x += wish.x * moveSpeed * iceAccel * dt * (1.0f - slip * 0.65f);
                vel.z += wish.z * moveSpeed * iceAccel * dt * (1.0f - slip * 0.65f);
            }
        } else {
            float groundAccel = hasMoveInput ? 22.0f : 24.0f;
            vel.x = vel.x + (wish.x * moveSpeed - vel.x) * std::min(1.0f, groundAccel * dt);
            vel.z = vel.z + (wish.z * moveSpeed - vel.z) * std::min(1.0f, groundAccel * dt);
        }
    } else if (inWater || inLava) {
        float fluidAccel = inLava ? 4.0f : 6.5f;
        vel.x = vel.x + (wish.x * moveSpeed - vel.x) * std::min(1.0f, fluidAccel * dt);
        vel.z = vel.z + (wish.z * moveSpeed - vel.z) * std::min(1.0f, fluidAccel * dt);
    } else {
        float airDrag = std::pow(0.91f, dt * 20.0f);
        vel.x *= airDrag;
        vel.z *= airDrag;
        if (hasMoveInput) {
            float airAccel = 3.2f;
            vel.x = vel.x + (wish.x * moveSpeed - vel.x) * std::min(1.0f, airAccel * dt);
            vel.z = vel.z + (wish.z * moveSpeed - vel.z) * std::min(1.0f, airAccel * dt);
        }
    }

    bool holdForRemoteChunk = world.isRemote() && (!remotePlayReady || !world.isChunkReadyAt(pos.x, pos.z));
    if (holdForRemoteChunk) {
        vel = glm::vec3(0.0f);
        fallDistance_ = 0.0f;
    } else if (flying) {
        float vyTarget = 0.0f;
        if (in.jump) vyTarget += (sprinting ? 12.0f : 8.5f);
        if (in.sneak) vyTarget -= (sprinting ? 12.0f : 8.5f);
        vel.y = vel.y + (vyTarget - vel.y) * std::min(1.0f, 14.0f * dt);
        fallDistance_ = 0.0f;
    } else if (onLadder) {
        vel.x = std::clamp(vel.x, -2.5f, 2.5f);
        vel.z = std::clamp(vel.z, -2.5f, 2.5f);
        if (in.jump || (horizCollided_ && hasMoveInput)) {
            vel.y = 2.35f; // Exact Mojang 0.1176 b/tick ladder climb
        } else if (in.sneak) {
            vel.y = 0.0f;
        } else {
            vel.y = std::max(vel.y - 16.0f * dt, -3.0f); // Mojang -0.15 b/tick max ladder slide
        }
        fallDistance_ = 0.0f;
    } else if (swimming) {
        glm::vec2 flow = world.getFluidFlow(
            static_cast<int>(std::floor(pos.x)),
            static_cast<int>(std::floor(pos.y + 0.3f)),
            static_cast<int>(std::floor(pos.z)));
        if (glm::length(flow) > 0.001f) {
            vel.x += flow.x * 8.5f * dt;
            vel.z += flow.y * 8.5f * dt;
        }
        fallDistance_ = 0.0f;
    } else if (inWater) {
        glm::vec2 flow = world.getFluidFlow(
            static_cast<int>(std::floor(pos.x)),
            static_cast<int>(std::floor(pos.y + 0.35f)),
            static_cast<int>(std::floor(pos.z)));
        if (glm::length(flow) > 0.001f) {
            vel.x += flow.x * 8.5f * dt;
            vel.z += flow.y * 8.5f * dt;
        }
        vel.y -= 8.0f * dt;
        vel.y *= std::pow(0.80f, dt * 20.0f);
        if (in.jump) {
            vel.y = std::min(vel.y + 16.0f * dt, 3.8f);
            if (horizCollided_ && !eyesInWater) {
                vel.y = 6.0f; // Mojang jumpOutOfFluid shore hop
            }
        }
        vel.y = std::clamp(vel.y, -4.0f, 6.0f);
        fallDistance_ = 0.0f;
    } else if (inLava) {
        vel.y -= 8.0f * dt;
        vel.y *= std::pow(0.50f, dt * 20.0f);
        if (in.jump) vel.y = std::min(vel.y + 11.0f * dt, 2.2f);
        vel.y = std::clamp(vel.y, -2.5f, 2.5f);
        fallDistance_ = 0.0f;
    } else {
        // Exact Minecraft Java gravity: -0.08 blocks/tick^2 (-32 m/s^2) and 0.98 per-tick drag
        vel.y -= 32.0f * dt;
        vel.y *= std::pow(0.98f, dt * 20.0f);
        vel.y = std::max(vel.y, -78.4f);
        if (in.jump && onGround) {
            vel.y = 9.20f; // Exact 1.252m jump height
            onGround = false;
            if (sprinting) {
                vel.x += fwdFlat.x * 2.4f;
                vel.z += fwdFlat.z * 2.4f;
            }
        }
    }

    if (inCobweb) {
        vel.x *= 0.25f;
        vel.y *= 0.05f;
        vel.z *= 0.25f;
        fallDistance_ = 0.0f;
    }

    float prevY = pos.y;
    float preVelY = vel.y;
    bool wasOnGround = onGround;
    if (!holdForRemoteChunk) {
        moveAndCollide(dt, world);
    }

    // Slime block bounce, Bed bounce, Hay Bale fall reduction & Fall Damage
    if (!world.isRemote() && !flying && !inWater && !inLava && !onLadder && !inCobweb) {
        if (!onGround && pos.y < prevY) {
            fallDistance_ += (prevY - pos.y);
        } else if (onGround) {
            BlockID landed = world.getBlock(static_cast<int>(std::floor(pos.x)),
                                            static_cast<int>(std::floor(pos.y - 0.15f)),
                                            static_cast<int>(std::floor(pos.z)));
            const BlockDef& ldef = blocks.get(landed);
            if (!wasOnGround && ldef.name == "slime_block" && !in.sneak && preVelY < -1.8f) {
                vel.y = -preVelY * 0.85f;
                onGround = false;
                fallDistance_ = 0.0f;
                if (sound) sound->playEvent("block.slime_block.fall", pos, false, 0.8f, 1.0f);
            } else if (!wasOnGround && ldef.shapeKind == BlockShapeKind::Bed && !in.sneak && preVelY < -2.2f) {
                vel.y = -preVelY * 0.66f;
                onGround = false;
                if (fallDistance_ > 3.5f && mode == GameMode::Survival) {
                    applyDamage(std::floor((fallDistance_ - 3.0f) * 0.5f), glm::vec3(0.0f), sound, false);
                }
                fallDistance_ = 0.0f;
            } else {
                if (fallDistance_ > 3.5f && mode == GameMode::Survival) {
                    float mult = (landed == Blocks::HayBlock) ? 0.20f : 1.0f;
                    float dmg = std::floor((fallDistance_ - 3.0f) * mult);
                    if (dmg >= 1.0f) applyDamage(dmg, glm::vec3(0.0f), sound, false);
                }
                fallDistance_ = 0.0f;
            }
        }
    }

    // Cactus contact damage
    if (!world.isRemote() && mode == GameMode::Survival && cactusTimer_ <= 0.0f) {
        int px0 = static_cast<int>(std::floor(pos.x - HALF_WIDTH - 0.04f));
        int px1 = static_cast<int>(std::floor(pos.x + HALF_WIDTH + 0.04f));
        int pz0 = static_cast<int>(std::floor(pos.z - HALF_WIDTH - 0.04f));
        int pz1 = static_cast<int>(std::floor(pos.z + HALF_WIDTH + 0.04f));
        int py0 = static_cast<int>(std::floor(pos.y));
        int py1 = static_cast<int>(std::floor(pos.y + currentHeight() - 0.05f));
        bool hitCactus = false;
        for (int cy = py0; cy <= py1 && !hitCactus; ++cy)
            for (int cz = pz0; cz <= pz1 && !hitCactus; ++cz)
                for (int cx = px0; cx <= px1 && !hitCactus; ++cx)
                    if (world.getBlock(cx, cy, cz) == Blocks::Cactus) hitCactus = true;
        if (hitCactus) {
            cactusTimer_ = 0.5f;
            applyDamage(1.0f, glm::vec3(0.0f), sound, false);
        }
    }

    // Smooth Minecraft Java view bobbing & footsteps cadence
    float horizDist = std::sqrt(vel.x * vel.x + vel.z * vel.z) * dt;
    if (onGround && !flying && horizDist > 0.001f) {
        walkDist += horizDist;
        bobPhase += horizDist * 1.885f;
        bobAmount = std::min(1.0f, bobAmount + dt * 8.0f);
        stepSoundAccum_ += horizDist;
        if (stepSoundAccum_ >= 2.25f) {
            stepSoundAccum_ = 0.0f;
            BlockID under = world.getBlock(static_cast<int>(std::floor(pos.x)),
                                           static_cast<int>(std::floor(pos.y - 0.15f)),
                                           static_cast<int>(std::floor(pos.z)));
            if (under != Blocks::Air && sound) {
                sound->playEvent("block." + blocks.get(under).soundGroup + ".step", pos, false, 0.45f, 1.0f);
            }
        }
        if (sprinting && !inWater) {
            sprintParticleAccum_ += dt;
            if (sprintParticleAccum_ >= 0.075f) {
                sprintParticleAccum_ = 0.0f;
                BlockID under = world.getBlock(static_cast<int>(std::floor(pos.x)),
                                               static_cast<int>(std::floor(pos.y - 0.15f)),
                                               static_cast<int>(std::floor(pos.z)));
                if (under != Blocks::Air) {
                    const BlockDef& udef = blocks.get(under);
                    const auto& ub = biomes.get(world.getBiome(static_cast<int>(std::floor(pos.x)), static_cast<int>(std::floor(pos.z))));
                    glm::vec3 tint = resolveBlockTint(udef.tint, ub.grassColor, ub.foliageColor, ub.waterColor);
                    entities.spawnParticle(pos + glm::vec3((std::sin(elapsed_ * 17.0f)) * 0.2f, 0.08f, (std::cos(elapsed_ * 13.0f)) * 0.2f),
                                           glm::vec3(-vel.x * 0.25f, 1.45f, -vel.z * 0.25f),
                                           udef.iconTexLayer, glm::vec4(tint, 0.9f), 0.11f, 0.35f, 12.0f, false);
                }
            }
        }
    } else {
        sprintParticleAccum_ = 0.0f;
        bobAmount = std::max(0.0f, bobAmount - dt * 5.0f);
        if (inWater && horizDist > 0.01f) {
            stepSoundAccum_ += horizDist;
            if (stepSoundAccum_ >= 2.6f && sound) {
                stepSoundAccum_ = 0.0f;
                sound->playEvent("entity.player.swim", pos, false, 0.5f, 1.0f);
            }
        }
    }

    // Survival vitals (hunger, regen, drowning, lava, fire)
    if (!world.isRemote() && mode == GameMode::Survival && health > 0.0f) {
        if (sprinting && horizDist > 0.01f) {
            hunger = std::max(0.0f, hunger - horizDist * 0.025f);
        } else if (horizDist > 0.01f) {
            hunger = std::max(0.0f, hunger - horizDist * 0.005f);
        }

        if (hunger >= 18.0f && health < maxHealth) {
            regenTimer_ += dt;
            if (regenTimer_ >= 3.0f) {
                regenTimer_ = 0.0f;
                health = std::min(maxHealth, health + 1.0f);
                hunger = std::max(0.0f, hunger - 0.35f);
            }
        } else if (hunger <= 0.0f) {
            starveTimer_ += dt;
            if (starveTimer_ >= 4.0f) {
                starveTimer_ = 0.0f;
                if (health > 1.0f) applyDamage(1.0f, glm::vec3(0.0f), sound, false);
            }
        }

        if (eyesInWater) {
            airBubbles = std::max(0.0f, airBubbles - dt * 1.33f);
            if (airBubbles <= 0.0f) {
                drownTimer_ += dt;
                if (drownTimer_ >= 1.0f) {
                    drownTimer_ = 0.0f;
                    applyDamage(2.0f, glm::vec3(0.0f), sound, false);
                }
            }
        } else {
            airBubbles = std::min(20.0f, airBubbles + dt * 5.0f);
            drownTimer_ = 0.0f;
        }

        if (inLava) {
            lavaTimer_ += dt;
            if (lavaTimer_ >= 0.5f) {
                lavaTimer_ = 0.0f;
                applyDamage(4.0f, glm::vec3(0.0f), sound, false);
            }
        }
        if (fireSeconds > 0.0f) {
            fireTimer_ += dt;
            if (fireTimer_ >= 0.85f) {
                fireTimer_ = 0.0f;
                applyDamage(1.0f, glm::vec3(0.0f), sound, false);
            }
        } else {
            fireTimer_ = 0.0f;
        }
        if (pos.y < -12.0f) {
            lavaTimer_ += dt;
            if (lavaTimer_ >= 0.5f) {
                lavaTimer_ = 0.0f;
                applyDamage(4.0f, glm::vec3(0.0f), sound, false);
            }
        }
    }

    // Pickup nearby dropped items
    for (auto& d : entities.drops) {
        if (d.dead || d.pickupDelay > 0.0f) continue;
        glm::vec3 target = pos + glm::vec3(0.0f, 0.7f, 0.0f);
        float dist = glm::length(target - d.pos);
        if (dist < 2.2f) {
            glm::vec3 pull = glm::normalize(target - d.pos);
            d.pos += pull * (9.0f * dt);
        }
        if (dist < 0.95f) {
            if (inventory.addItem(d.itemId, d.count, blocks)) {
                d.dead = true;
                if (sound) sound->playEvent("entity.item.pickup", pos, false, 0.45f, 1.2f);
            }
        }
    }

    // Raycast for interaction
    glm::vec3 eye = eyePosition();
    glm::vec3 lookDir = forwardDir();
    RaycastHit blockHit = world.raycast(eye, lookDir, 5.2f);

    if (in.attackPressed) {
        float cd = attackCooldown();
        attackRecharge = 0.0f;
        swingTimer = 1.0f;
        if (!entities.tryDeflectOrHitSpecial(eye, lookDir, 4.5f, world, sound)) {
            int mobIdx = entities.raycastMob(eye, lookDir, 3.8f);
            if (mobIdx >= 0) {
                const ItemDef* heldDef = blocks.findItem(inventory.heldStack().itemId);
                float baseDmg = heldDef ? heldDef->attackDamage : 1.0f;
                float dmg = baseDmg * (0.2f + cd * cd * 0.8f);
                bool fullPower = (cd >= 0.848f);
                bool isCrit = fullPower && (!onGround && vel.y < -0.5f && !inWater && !onLadder);
                float knockMult = fullPower ? (sprinting ? 1.6f : 1.0f) : 0.45f;
                if (isCrit) {
                    dmg *= 1.5f;
                    entities.spawnCritBurst(entities.mobs[static_cast<size_t>(mobIdx)].pos, blocks.particleCritLayer());
                    if (sound) sound->playEvent("entity.player.attack.crit", pos, false, 0.9f, 1.0f);
                } else if (fullPower && sprinting && sound) {
                    sound->playEvent("entity.player.attack.knockback", pos, false, 0.8f, 1.0f);
                } else if (sound) {
                    sound->playEvent(fullPower ? "entity.player.attack.strong" : "entity.player.attack.weak", pos, false, 0.7f, 1.0f);
                }
                entities.damageMob(mobIdx, dmg, lookDir, sound, knockMult);
            }
        }
    }

    // Check shield blocking first
    bool hasShield = (inventory.heldStack().itemId == "shield" || inventory.offhand.itemId == "shield");
    blocking = hasShield && in.useDown && (!blockHit.hit || sneaking || (blockHit.blockId != Blocks::CraftingTable && blockHit.blockId != Blocks::Furnace));
    blockAnim = std::clamp(blockAnim + (blocking ? dt * 10.0f : -dt * 10.0f), 0.0f, 1.0f);

    handleBlockBreaking(dt, in, blockHit, world, blocks, biomes, entities, sound);
    if (!blocking) {
        handleUseAction(dt, in, blockHit, world, blocks, entities, sound);
    } else {
        eatProgress = 0.0f;
        bowPull = 0.0f;
        wasDrawingBow_ = false;
    }
}

void Player::handleBlockBreaking(float dt, const PlayerInput& in, const RaycastHit& hit, World& world,
                                 const BlockRegistry& blocks, const BiomeRegistry& biomes,
                                 EntityManager& entities, SoundEngine* sound) {
    if (!in.attackDown || !hit.hit) {
        isMining = false;
        miningProgress = 0.0f;
        return;
    }

    if (in.attackPressed && entities.raycastMob(eyePosition(), forwardDir(), hit.distance) >= 0) {
        isMining = false;
        miningProgress = 0.0f;
        return;
    }

    const BlockDef& def = blocks.get(hit.blockId);
    if (hit.blockId == Blocks::Fire && in.attackPressed) {
        if (sound) sound->playEvent("block.fire.extinguish", glm::vec3(hit.blockPos) + 0.5f, true, 0.7f, 1.0f);
        world.setBlock(hit.blockPos.x, hit.blockPos.y, hit.blockPos.z, Blocks::Air);
        swingTimer = 1.0f;
        isMining = false;
        miningProgress = 0.0f;
        return;
    }
    if (def.hardness < 0.0f && mode != GameMode::Creative) {
        isMining = false;
        miningProgress = 0.0f;
        return;
    }

    auto computeBlockTint = [&]() -> glm::vec3 {
        const auto& bInfo = biomes.get(world.getBiome(hit.blockPos.x, hit.blockPos.z));
        glm::vec3 c = resolveBlockTint(def.tint, bInfo.grassColor, bInfo.foliageColor, bInfo.waterColor);
        if (def.tint == TintType::Foliage || def.tint == TintType::Spruce || def.tint == TintType::Birch) {
            c = glm::clamp(c * 1.12f, glm::vec3(0.0f), glm::vec3(1.0f));
        }
        return c;
    };

    auto breakExtraLinkedHalf = [&](BlockID bid, uint8_t meta, const glm::ivec3& bpos) {
        if (def.shapeKind == BlockShapeKind::Door) {
            bool isUpper = (meta & 0x04) != 0;
            glm::ivec3 other = bpos + glm::ivec3(0, isUpper ? -1 : 1, 0);
            if (world.getBlock(other.x, other.y, other.z) == bid) {
                uint8_t om = world.getMeta(other.x, other.y, other.z);
                world.setBlock(other.x, other.y, other.z, isMetaWaterlogged(om) ? Blocks::Water : Blocks::Air);
            }
        } else if (def.shapeKind == BlockShapeKind::Bed) {
            static constexpr int kDX[4] = {0, 0, -1, 1};
            static constexpr int kDZ[4] = {-1, 1, 0, 0};
            uint8_t dir = meta & 0x03;
            bool isHead = (meta & 0x04) != 0;
            int s = isHead ? -1 : 1;
            glm::ivec3 other = bpos + glm::ivec3(kDX[dir] * s, 0, kDZ[dir] * s);
            if (world.getBlock(other.x, other.y, other.z) == bid) {
                world.setBlock(other.x, other.y, other.z, Blocks::Air);
            }
        }
    };

    if (mode == GameMode::Creative) {
        if (breakCooldown_ <= 0.0f) {
            breakCooldown_ = 0.22f;
            swingTimer = 1.0f;
            entities.spawnBlockBreakParticles(hit.blockPos, def.iconTexLayer, computeBlockTint());
            if (sound) sound->playEvent("block." + def.soundGroup + ".break", glm::vec3(hit.blockPos) + 0.5f, true);
            if (isStorageContainer(hit.blockId, blocks)) {
                world.clearChestAt(hit.blockPos);
            }
            uint8_t oldMeta = world.getMeta(hit.blockPos.x, hit.blockPos.y, hit.blockPos.z);
            world.setBlock(hit.blockPos.x, hit.blockPos.y, hit.blockPos.z,
                           isMetaWaterlogged(oldMeta) ? Blocks::Water : Blocks::Air);
            breakExtraLinkedHalf(hit.blockId, oldMeta, hit.blockPos);
            pendingRemoteActions.push_back({true, hit.blockPos, 1});
        }
        isMining = false;
        miningProgress = 0.0f;
        return;
    }

    if (!isMining || miningBlock != hit.blockPos) {
        isMining = true;
        miningBlock = hit.blockPos;
        miningProgress = 0.0f;
        mineSoundAccum_ = 0.0f;
        mineParticleAccum_ = 0.0f;
    }

    float speedMult = 1.0f;
    const ItemDef* held = blocks.findItem(inventory.heldStack().itemId);
    if (held && held->toolType != ToolType::None && held->toolType == def.preferredTool) {
        speedMult = held->miningSpeed;
    } else if (def.preferredTool == ToolType::Pickaxe) {
        speedMult = 0.35f;
    }

    float breakTime = std::max(0.08f, (def.hardness * 1.35f) / speedMult);
    miningProgress += dt / breakTime;

    mineSoundAccum_ += dt;
    if (mineSoundAccum_ >= 0.24f) {
        mineSoundAccum_ = 0.0f;
        swingTimer = 1.0f;
        if (sound) sound->playEvent("block." + def.soundGroup + ".hit", glm::vec3(hit.blockPos) + 0.5f, true, 0.45f, 0.8f);
    }

    mineParticleAccum_ += dt;
    if (mineParticleAccum_ >= 0.50f) {
        mineParticleAccum_ = 0.0f;
        entities.spawnBlockBreakParticles(hit.blockPos, def.iconTexLayer, computeBlockTint(), 8, true);
    }

    if (miningProgress >= 1.0f) {
        swingTimer = 1.0f;
        entities.spawnBlockBreakParticles(hit.blockPos, def.iconTexLayer, computeBlockTint());
        if (sound) sound->playEvent("block." + def.soundGroup + ".break", glm::vec3(hit.blockPos) + 0.5f, true);

        if (!def.dropItem.empty()) {
            entities.spawnDrop(def.dropItem, def.dropCount, glm::vec3(hit.blockPos) + glm::vec3(0.5f, 0.4f, 0.5f));
        }
        int oreXp = 0;
        if (hit.blockId == Blocks::CoalOre) oreXp = 1;
        else if (hit.blockId == Blocks::RedstoneOre || hit.blockId == Blocks::LapisOre || hit.blockId == Blocks::NetherQuartzOre) oreXp = 3;
        else if (hit.blockId == Blocks::DiamondOre || hit.blockId == Blocks::DeepslateDiamondOre || hit.blockId == Blocks::EmeraldOre) oreXp = 5;
        if (oreXp > 0) entities.spawnXpOrbs(glm::vec3(hit.blockPos) + glm::vec3(0.5f), oreXp);

        if (isStorageContainer(hit.blockId, blocks)) {
            auto& chestItems = world.getOrOpenChest(hit.blockPos);
            for (const ItemStack& cs : chestItems) {
                if (!cs.empty()) {
                    entities.spawnDrop(cs.itemId, cs.count, glm::vec3(hit.blockPos) + glm::vec3(0.5f, 0.5f, 0.5f));
                }
            }
            world.clearChestAt(hit.blockPos);
        }
        uint8_t oldMeta = world.getMeta(hit.blockPos.x, hit.blockPos.y, hit.blockPos.z);
        world.setBlock(hit.blockPos.x, hit.blockPos.y, hit.blockPos.z,
                       isMetaWaterlogged(oldMeta) ? Blocks::Water : Blocks::Air);
        breakExtraLinkedHalf(hit.blockId, oldMeta, hit.blockPos);
        pendingRemoteActions.push_back({true, hit.blockPos, 1});
        isMining = false;
        miningProgress = 0.0f;
    }
}

void Player::handleUseAction(float dt, const PlayerInput& in, const RaycastHit& hit, World& world,
                             const BlockRegistry& blocks, EntityManager& entities, SoundEngine* sound) {
    auto consumeStack = [&](ItemStack& stk, int n) {
        if (mode == GameMode::Creative || stk.empty()) return;
        stk.count -= n;
        if (stk.count <= 0) stk.clear();
    };

    ItemStack& heldMut = inventory.heldStack();
    const ItemDef* heldDef = heldMut.empty() ? nullptr : blocks.findItem(heldMut.itemId);

    // 0. Continuous Bow Pulling & Release
    if (heldDef && heldMut.itemId == "bow") {
        bool hasArrow = (mode == GameMode::Creative) || inventory.countItem("arrow") > 0;
        if (in.useDown && hasArrow && (!hit.hit || sneaking || (blocks.get(hit.blockId).shapeKind != BlockShapeKind::Door &&
                                                                 hit.blockId != Blocks::CraftingTable && hit.blockId != Blocks::Furnace))) {
            wasDrawingBow_ = true;
            bowPull = std::min(1.0f, bowPull + dt * 1.15f);
            return;
        } else if (wasDrawingBow_) {
            float power = bowPull;
            wasDrawingBow_ = false;
            bowPull = 0.0f;
            if (power >= 0.15f && hasArrow) {
                if (mode != GameMode::Creative) inventory.consumeItem("arrow", 1);
                float speed = 14.0f + power * 38.0f;
                float dmg = 2.0f + power * 7.5f;
                bool crit = (power >= 0.96f);
                entities.spawnProjectile(ProjectileType::Arrow, eyePosition() + forwardDir() * 0.4f,
                                         forwardDir() * speed, true, dmg, crit);
                if (sound) sound->playEvent("entity.arrow.shoot", eyePosition(), false, 0.9f, 0.9f + power * 0.3f);
                swingTimer = 1.0f;
                placeCooldown_ = 0.25f;
            }
            return;
        }
    } else {
        wasDrawingBow_ = false;
        bowPull = 0.0f;
    }

    // 0.5 Continuous 1.6s Food Eating
    if (heldDef && heldDef->foodRestore > 0 && mode == GameMode::Survival && hunger < 20.0f &&
        in.useDown && (!hit.hit || sneaking || !isStorageContainer(hit.blockId, blocks))) {
        eatProgress += dt / 1.50f;
        eatSoundAccum_ += dt;
        if (eatSoundAccum_ >= 0.24f) {
            eatSoundAccum_ = 0.0f;
            if (sound) sound->playEvent("entity.generic.eat", pos, false, 0.75f, 0.9f + (eatProgress * 0.2f));
        }
        if (eatProgress >= 1.0f) {
            eatProgress = 0.0f;
            eatSoundAccum_ = 0.0f;
            std::string eatenId = heldMut.itemId;
            hunger = std::min(20.0f, hunger + static_cast<float>(heldDef->foodRestore));
            saturation = std::min(20.0f, saturation + heldDef->foodRestore * 0.6f);
            consumeStack(heldMut, 1);
            pendingConsumedItems.push_back(eatenId);
            if (sound) sound->playEvent("entity.player.burp", pos, false, 0.7f, 1.0f);
            swingTimer = 1.0f;
            placeCooldown_ = 0.25f;
        }
        return;
    } else {
        eatProgress = 0.0f;
        eatSoundAccum_ = 0.0f;
    }

    if (!in.usePressed && (!in.useDown || placeCooldown_ > 0.0f)) return;

    // 1. Interact with targeted entities (shears, milk bucket, breeding) or functional/openable blocks
    if (in.usePressed) {
        int mobIdx = entities.raycastMob(eyePosition(), forwardDir(), 4.0f);
        if (mobIdx >= 0) {
            Mob& tm = entities.mobs[static_cast<size_t>(mobIdx)];
            if (heldMut.itemId == "shears" && tm.type == MobType::Sheep && !tm.sheared && !tm.isBaby) {
                tm.sheared = true;
                entities.spawnDrop("white_wool", 1 + (static_cast<int>(elapsed_ * 100.0f) % 3), tm.pos + glm::vec3(0, 0.8f, 0));
                if (sound) sound->playEvent("entity.sheep.shear", tm.pos, true, 1.0f, 1.0f);
                swingTimer = 1.0f;
                placeCooldown_ = 0.25f;
                return;
            }
            if (heldMut.itemId == "bucket" && tm.type == MobType::Cow && !tm.isBaby) {
                if (mode != GameMode::Creative) {
                    if (heldMut.count == 1) heldMut = {"milk_bucket", 1};
                    else { heldMut.count -= 1; inventory.addItem("milk_bucket", 1, blocks); }
                }
                if (sound) sound->playEvent("entity.cow.milk", tm.pos, true, 1.0f, 1.0f);
                swingTimer = 1.0f;
                placeCooldown_ = 0.28f;
                return;
            }
            bool matchFood = (heldMut.itemId == "wheat" && (tm.type == MobType::Cow || tm.type == MobType::Sheep)) ||
                             ((heldMut.itemId == "carrot" || heldMut.itemId == "potato") && tm.type == MobType::Pig) ||
                             (heldMut.itemId == "wheat_seeds" && tm.type == MobType::Chicken);
            if (matchFood) {
                if (tm.isBaby) {
                    tm.growthAge += 18.0f;
                    if (tm.growthAge >= 120.0f) { tm.isBaby = false; tm.growthAge = 0.0f; }
                    consumeStack(heldMut, 1);
                    if (blocks.particleHappyLayer() > 0) {
                        for (int h = 0; h < 5; ++h) {
                            entities.spawnParticle(tm.pos + glm::vec3((h - 2) * 0.12f, tm.height() + 0.2f, 0.0f),
                                                   glm::vec3(0, 0.7f, 0), blocks.particleHappyLayer(),
                                                   glm::vec4(0.25f, 0.95f, 0.30f, 1.0f), 0.14f, 0.55f, 0.0f, true);
                        }
                    }
                    swingTimer = 1.0f;
                    placeCooldown_ = 0.25f;
                    return;
                } else if (tm.breedCooldown <= 0.0f && tm.loveTimer <= 0.0f) {
                    tm.loveTimer = 25.0f;
                    consumeStack(heldMut, 1);
                    pendingTriggers.push_back({"bred_animals", ""});
                    if (blocks.particleHeartLayer() > 0) {
                        for (int h = 0; h < 6; ++h) {
                            entities.spawnParticle(tm.pos + glm::vec3((h - 2.5f) * 0.14f, tm.height() + 0.3f, (h % 2 - 0.5f) * 0.2f),
                                                   glm::vec3(0, 0.75f, 0), blocks.particleHeartLayer(),
                                                   glm::vec4(1.0f, 0.3f, 0.35f, 1.0f), 0.17f, 0.65f, -0.2f, true);
                        }
                    }
                    swingTimer = 1.0f;
                    placeCooldown_ = 0.25f;
                    return;
                }
            }
        }
    }

    if (in.usePressed && hit.hit && !sneaking) {
        const BlockDef& hitDef = blocks.get(hit.blockId);
        const std::string& hitName = hitDef.name;
        if (hit.blockId == Blocks::CraftingTable) {
            requestOpenCrafting = true;
            return;
        }
        if (hit.blockId == Blocks::Furnace || hitName == "blast_furnace" || hitName == "smoker") {
            requestOpenFurnace = true;
            return;
        }
        if (hitName == "stonecutter") {
            requestOpenStonecutter = true;
            return;
        }
        if (hitName == "smithing_table") {
            requestOpenSmithing = true;
            return;
        }
        if (isStorageContainer(hit.blockId, blocks) || hit.blockId == Blocks::EnderChest) {
            requestOpenChest = true;
            openChestPos = hit.blockPos;
            if (sound) {
                sound->playEvent(hit.blockId == Blocks::EnderChest ? "block.ender_chest.open" : "block.chest.open",
                                 glm::vec3(hit.blockPos) + 0.5f, true, 0.7f, 1.0f);
            }
            return;
        }
        if (hitDef.shapeKind == BlockShapeKind::Door && hit.blockId != Blocks::IronDoor) {
            uint8_t curMeta = world.getMeta(hit.blockPos.x, hit.blockPos.y, hit.blockPos.z);
            uint8_t newMeta = curMeta ^ 0x08;
            world.setBlock(hit.blockPos.x, hit.blockPos.y, hit.blockPos.z, hit.blockId, newMeta);
            bool isUpper = (curMeta & 0x04) != 0;
            glm::ivec3 other = hit.blockPos + glm::ivec3(0, isUpper ? -1 : 1, 0);
            if (world.getBlock(other.x, other.y, other.z) == hit.blockId) {
                uint8_t om = world.getMeta(other.x, other.y, other.z);
                world.setBlock(other.x, other.y, other.z, hit.blockId, static_cast<uint8_t>((om & ~0x08) | (newMeta & 0x08)));
            }
            if (sound) {
                sound->playEvent((newMeta & 0x08) ? "block.wooden_door.open" : "block.wooden_door.close",
                                 glm::vec3(hit.blockPos) + 0.5f, true, 0.9f, 1.0f);
            }
            swingTimer = 1.0f;
            placeCooldown_ = 0.22f;
            return;
        }
        if (hitDef.shapeKind == BlockShapeKind::Trapdoor && hitName != "iron_trapdoor") {
            uint8_t curMeta = world.getMeta(hit.blockPos.x, hit.blockPos.y, hit.blockPos.z);
            uint8_t newMeta = curMeta ^ 0x08;
            world.setBlock(hit.blockPos.x, hit.blockPos.y, hit.blockPos.z, hit.blockId, newMeta);
            if (sound) {
                sound->playEvent((newMeta & 0x08) ? "block.wooden_trapdoor.open" : "block.wooden_trapdoor.close",
                                 glm::vec3(hit.blockPos) + 0.5f, true, 0.9f, 1.0f);
            }
            swingTimer = 1.0f;
            placeCooldown_ = 0.22f;
            return;
        }
        if (hitDef.shapeKind == BlockShapeKind::FenceGate) {
            uint8_t curMeta = world.getMeta(hit.blockPos.x, hit.blockPos.y, hit.blockPos.z);
            uint8_t newMeta = curMeta ^ 0x08;
            world.setBlock(hit.blockPos.x, hit.blockPos.y, hit.blockPos.z, hit.blockId, newMeta);
            if (sound) {
                sound->playEvent((newMeta & 0x08) ? "block.fence_gate.open" : "block.fence_gate.close",
                                 glm::vec3(hit.blockPos) + 0.5f, true, 0.9f, 1.0f);
            }
            swingTimer = 1.0f;
            placeCooldown_ = 0.22f;
            return;
        }
        if (hitDef.shapeKind == BlockShapeKind::Bed) {
            if (world.dimension() == DimensionID::Overworld) {
                respawnPos = glm::vec3(hit.blockPos) + glm::vec3(0.5f, 0.6f, 0.5f);
                hasBedRespawn = true;
                if (world.getDaylightFactor() < 0.55f) {
                    world.setWorldTime(1000);
                    world.setRaining(false);
                    pendingTriggers.push_back({"slept_in_bed", ""});
                    setActionBar("§eHas dormido hasta el amanecer y fijado tu punto de reaparicion.", 3.5f);
                } else {
                    setActionBar("§ePunto de reaparicion establecido.", 2.6f);
                }
            } else {
                world.explode(glm::vec3(hit.blockPos) + 0.5f, 4.5f);
                entities.spawnExplosionParticles(glm::vec3(hit.blockPos) + 0.5f);
            }
            swingTimer = 1.0f;
            placeCooldown_ = 0.30f;
            return;
        }
        if (hit.blockId == Blocks::TNT) {
            world.setBlock(hit.blockPos.x, hit.blockPos.y, hit.blockPos.z, Blocks::Air);
            entities.spawnTNT(glm::vec3(hit.blockPos) + glm::vec3(0.5f, 0.0f, 0.5f), sound);
            swingTimer = 1.0f;
            return;
        }
        if (hit.blockId == Blocks::NoteBlock) {
            static int noteStep = 0;
            int stepMod = (noteStep++ % 24);
            float pitchV = std::pow(2.0f, static_cast<float>(stepMod - 12) / 12.0f);
            if (sound) sound->playEvent("block.note_block.harp", glm::vec3(hit.blockPos) + 0.5f, true, 1.0f, pitchV);
            if (blocks.particleNoteLayer() > 0) {
                float hue = static_cast<float>(stepMod) / 24.0f;
                entities.spawnParticle(glm::vec3(hit.blockPos) + glm::vec3(0.5f, 1.15f, 0.5f),
                                       glm::vec3(0.0f, 1.4f, 0.0f), blocks.particleNoteLayer(),
                                       glm::vec4(0.3f + 0.7f * std::abs(std::sin(hue * 6.28f)),
                                                 0.3f + 0.7f * std::abs(std::sin(hue * 6.28f + 2.1f)),
                                                 0.3f + 0.7f * std::abs(std::sin(hue * 6.28f + 4.2f)), 1.0f),
                                       0.22f, 0.65f, 0.0f, true);
            }
            swingTimer = 1.0f;
            return;
        }
        if (hit.blockId == Blocks::Jukebox) {
            if (heldDef && !heldDef->musicDiscSound.empty()) {
                if (sound) sound->playMusicTrack(heldDef->musicDiscSound);
                setActionBar("§d\xE2\x99\xAA Reproduciendo disco: " + heldMut.itemId, 3.6f);
                swingTimer = 1.0f;
                return;
            }
        }
    }

    auto tryUseStack = [&](ItemStack& stk) -> bool {
        if (stk.empty()) return false;
        const ItemDef* def = blocks.findItem(stk.itemId);
        if (!def) return false;

        // Right-click Armor auto-equip
        if (in.usePressed && def->armorSlot != ArmorSlot::None) {
            int sIdx = static_cast<int>(def->armorSlot) - 1;
            if (sIdx >= 0 && sIdx < 4) {
                std::swap(stk, inventory.armorSlots[sIdx]);
                std::string mat = (def->armorMaterial == "chainmail") ? "chain" : def->armorMaterial;
                if (sound) sound->playEvent("item.armor.equip_" + mat, pos, false, 0.85f, 1.0f);
                swingTimer = 1.0f;
                placeCooldown_ = 0.25f;
                return true;
            }
        }

        // Buckets, Flint & Steel, Ender Eye, Throwables
        if (in.usePressed) {
            if (stk.itemId == "bucket") {
                if (hit.hit) {
                    uint8_t hm = world.getMeta(hit.blockPos.x, hit.blockPos.y, hit.blockPos.z);
                    if (isMetaWaterlogged(hm) && blocks.isWaterloggable(hit.blockId, hm)) {
                        world.setBlock(hit.blockPos.x, hit.blockPos.y, hit.blockPos.z, hit.blockId, static_cast<uint8_t>(hm & META_STATE_MASK));
                        pendingTriggers.push_back({"filled_bucket", "water_bucket"});
                        if (mode != GameMode::Creative) {
                            if (stk.count == 1) stk = {"water_bucket", 1};
                            else { stk.count -= 1; inventory.addItem("water_bucket", 1, blocks); }
                        }
                        if (sound) sound->playEvent("item.bucket.fill", glm::vec3(hit.blockPos) + 0.5f, true, 1.0f, 1.0f);
                        swingTimer = 1.0f;
                        placeCooldown_ = 0.22f;
                        return true;
                    }
                }
                RaycastHit fluidHit = world.raycast(eyePosition(), forwardDir(), 5.2f, true);
                if (fluidHit.hit && (fluidHit.blockId == Blocks::Water || fluidHit.blockId == Blocks::Lava) &&
                    world.getMeta(fluidHit.blockPos.x, fluidHit.blockPos.y, fluidHit.blockPos.z) == 0) {
                    world.setBlock(fluidHit.blockPos.x, fluidHit.blockPos.y, fluidHit.blockPos.z, Blocks::Air);
                    std::string filled = (fluidHit.blockId == Blocks::Lava) ? "lava_bucket" : "water_bucket";
                    pendingTriggers.push_back({"filled_bucket", filled});
                    if (mode != GameMode::Creative) {
                        if (stk.count == 1) {
                            stk = {filled, 1};
                        } else {
                            stk.count -= 1;
                            inventory.addItem(filled, 1, blocks);
                        }
                    }
                    if (sound) {
                        sound->playEvent(fluidHit.blockId == Blocks::Lava ? "item.bucket.fill_lava" : "item.bucket.fill",
                                         glm::vec3(fluidHit.blockPos) + 0.5f, true, 1.0f, 1.0f);
                    }
                    swingTimer = 1.0f;
                    placeCooldown_ = 0.22f;
                    return true;
                }
            }
            if (stk.itemId == "water_bucket" && hit.hit) {
                uint8_t hitM = world.getMeta(hit.blockPos.x, hit.blockPos.y, hit.blockPos.z);
                if (blocks.isWaterloggable(hit.blockId, hitM) && !isMetaWaterlogged(hitM)) {
                    world.setBlock(hit.blockPos.x, hit.blockPos.y, hit.blockPos.z, hit.blockId,
                                   static_cast<uint8_t>((hitM & META_STATE_MASK) | META_WATERLOGGED));
                    if (mode != GameMode::Creative) stk = {"bucket", 1};
                    if (sound) sound->playEvent("item.bucket.empty", glm::vec3(hit.blockPos) + 0.5f, true, 1.0f, 1.0f);
                    swingTimer = 1.0f;
                    placeCooldown_ = 0.22f;
                    return true;
                }
            }
            if ((stk.itemId == "water_bucket" || stk.itemId == "lava_bucket") && hit.hit) {
                glm::ivec3 target = hit.placePos;
                BlockID cur = world.getBlock(target.x, target.y, target.z);
                uint8_t curM = world.getMeta(target.x, target.y, target.z);
                if (stk.itemId == "water_bucket" && blocks.isWaterloggable(cur, curM) && !isMetaWaterlogged(curM)) {
                    world.setBlock(target.x, target.y, target.z, cur, static_cast<uint8_t>((curM & META_STATE_MASK) | META_WATERLOGGED));
                    if (mode != GameMode::Creative) stk = {"bucket", 1};
                    if (sound) sound->playEvent("item.bucket.empty", glm::vec3(target) + 0.5f, true, 1.0f, 1.0f);
                    swingTimer = 1.0f;
                    placeCooldown_ = 0.22f;
                    return true;
                }
                if (cur == Blocks::Air || blocks.get(cur).replaceable) {
                    BlockID fid = (stk.itemId == "lava_bucket") ? Blocks::Lava : Blocks::Water;
                    world.setBlock(target.x, target.y, target.z, fid, 0);
                    if (mode != GameMode::Creative) stk = {"bucket", 1};
                    if (sound) {
                        sound->playEvent(fid == Blocks::Lava ? "item.bucket.empty_lava" : "item.bucket.empty",
                                         glm::vec3(target) + 0.5f, true, 1.0f, 1.0f);
                    }
                    swingTimer = 1.0f;
                    placeCooldown_ = 0.22f;
                    return true;
                }
            }
            if (stk.itemId == "bone_meal" && hit.hit) {
                const BlockDef& tgt = blocks.get(hit.blockId);
                bool grew = false;
                auto spawnHappyBurst = [&](const glm::vec3& c) {
                    if (blocks.particleHappyLayer() > 0) {
                        for (int k = 0; k < 10; ++k) {
                            entities.spawnParticle(
                                c + glm::vec3((k % 3 - 1) * 0.25f, (k / 3) * 0.15f, ((k * 7) % 3 - 1) * 0.25f),
                                glm::vec3(0.0f, 0.55f, 0.0f), blocks.particleHappyLayer(),
                                glm::vec4(0.25f, 0.96f, 0.30f, 1.0f), 0.14f, 0.65f, -0.15f, true);
                        }
                    }
                };
                if (hit.blockId == Blocks::OakSapling) {
                    int h = 4 + (std::abs(hit.blockPos.x + hit.blockPos.z) % 2);
                    for (int dy = h; dy >= 0; --dy) {
                        if (dy >= h - 2) {
                            int rad = (dy == h) ? 1 : 2;
                            for (int dx = -rad; dx <= rad; ++dx) {
                                for (int dz = -rad; dz <= rad; ++dz) {
                                    if (rad == 2 && std::abs(dx) == 2 && std::abs(dz) == 2) continue;
                                    glm::ivec3 lp = hit.blockPos + glm::ivec3(dx, dy, dz);
                                    if (world.getBlock(lp.x, lp.y, lp.z) == Blocks::Air) {
                                        world.setBlock(lp.x, lp.y, lp.z, Blocks::OakLeaves, 0);
                                    }
                                }
                            }
                        }
                        if (dy < h) {
                            world.setBlock(hit.blockPos.x, hit.blockPos.y + dy, hit.blockPos.z, Blocks::OakLog, 0);
                        }
                    }
                    spawnHappyBurst(glm::vec3(hit.blockPos) + glm::vec3(0.5f, 0.7f, 0.5f));
                    grew = true;
                } else if (hit.blockId == Blocks::GrassBlock) {
                    static const BlockID kFlora[] = {
                        Blocks::ShortGrass, Blocks::ShortGrass, Blocks::ShortGrass,
                        Blocks::Dandelion, Blocks::Poppy, Blocks::Cornflower, Blocks::OxeyeDaisy
                    };
                    for (int dx = -2; dx <= 2; ++dx) {
                        for (int dz = -2; dz <= 2; ++dz) {
                            if (std::abs(dx) + std::abs(dz) > 3) continue;
                            glm::ivec3 gp = hit.blockPos + glm::ivec3(dx, 0, dz);
                            if (world.getBlock(gp.x, gp.y, gp.z) == Blocks::GrassBlock &&
                                world.getBlock(gp.x, gp.y + 1, gp.z) == Blocks::Air &&
                                ((dx * 17 + dz * 31 + static_cast<int>(elapsed_ * 23.0f)) & 3) == 0) {
                                BlockID fid = kFlora[std::abs(dx * 5 + dz * 9 + static_cast<int>(elapsed_ * 13.0f)) % 7];
                                world.setBlock(gp.x, gp.y + 1, gp.z, fid, 0);
                                grew = true;
                            }
                        }
                    }
                    spawnHappyBurst(glm::vec3(hit.blockPos) + glm::vec3(0.5f, 1.15f, 0.5f));
                } else if (tgt.name == "wheat" || tgt.name == "carrots" || tgt.name == "potatoes") {
                    std::string dropId = (tgt.name == "wheat") ? "wheat" : ((tgt.name == "carrots") ? "carrot" : "potato");
                    entities.spawnDrop(dropId, 1, glm::vec3(hit.blockPos) + glm::vec3(0.5f, 0.6f, 0.5f));
                    spawnHappyBurst(glm::vec3(hit.blockPos) + glm::vec3(0.5f, 0.6f, 0.5f));
                    grew = true;
                }
                if (grew) {
                    consumeStack(stk, 1);
                    if (sound) sound->playEvent("item.bone_meal.use", glm::vec3(hit.blockPos) + 0.5f, true, 1.0f, 1.0f);
                    swingTimer = 1.0f;
                    placeCooldown_ = 0.25f;
                    return true;
                }
            }
            if (stk.itemId == "flint_and_steel" && hit.hit) {
                swingTimer = 1.0f;
                placeCooldown_ = 0.22f;
                if (sound) sound->playEvent("item.flintandsteel.use", glm::vec3(hit.blockPos) + 0.5f, true, 1.0f, 1.0f);
                if (hit.blockId == Blocks::TNT) {
                    world.setBlock(hit.blockPos.x, hit.blockPos.y, hit.blockPos.z, Blocks::Air);
                    entities.spawnTNT(glm::vec3(hit.blockPos) + glm::vec3(0.5f, 0.0f, 0.5f), sound);
                    return true;
                }
                glm::ivec3 firePos = hit.placePos;
                BlockID cur = world.getBlock(firePos.x, firePos.y, firePos.z);
                if (cur == Blocks::Air || blocks.get(cur).replaceable) {
                    if (!world.tryIgniteNetherPortal(firePos)) {
                        world.setBlock(firePos.x, firePos.y, firePos.z, Blocks::Fire);
                    }
                }
                return true;
            }
            if (stk.itemId == "ender_eye") {
                swingTimer = 1.0f;
                placeCooldown_ = 0.28f;
                if (hit.hit && hit.blockId == Blocks::EndPortalFrame) {
                    if (world.getMeta(hit.blockPos.x, hit.blockPos.y, hit.blockPos.z) == 0) {
                        world.setBlock(hit.blockPos.x, hit.blockPos.y, hit.blockPos.z, Blocks::EndPortalFrame, 1);
                        if (sound) sound->playEvent("entity.ender_eye.launch", glm::vec3(hit.blockPos) + 0.5f, true, 0.9f, 1.2f);
                        world.tryActivateEndPortal(hit.blockPos);
                        consumeStack(stk, 1);
                    }
                    return true;
                } else {
                    if (sound) sound->playEvent("entity.ender_eye.launch", eyePosition(), false, 0.9f, 1.0f);
                    StructureInfo stronghold;
                    if (world.dimension() == DimensionID::Overworld &&
                        world.findNearestStructure(StructureType::Stronghold,
                                                   static_cast<int>(std::floor(pos.x)),
                                                   static_cast<int>(std::floor(pos.z)), stronghold)) {
                        float dx = static_cast<float>(stronghold.wx) - pos.x;
                        float dz = static_cast<float>(stronghold.wz) - pos.z;
                        int dist = static_cast<int>(std::round(std::hypot(dx, dz)));
                        yaw = glm::degrees(std::atan2(dz, dx));
                        pendingNotice = "§dOjo de Ender: Stronghold a " + std::to_string(dist) +
                                        " bloques (" + std::to_string(stronghold.wx) + ", " +
                                        std::to_string(stronghold.wy) + ", " +
                                        std::to_string(stronghold.wz) + ")";
                    } else {
                        pendingNotice = "§7El Ojo de Ender no detecta ningun Stronghold aqui.";
                    }
                    consumeStack(stk, 1);
                    return true;
                }
            }
            if (stk.itemId == "ender_pearl" || stk.itemId == "snowball" || stk.itemId == "egg") {
                swingTimer = 1.0f;
                placeCooldown_ = 0.35f;
                ProjectileType pt = (stk.itemId == "ender_pearl") ? ProjectileType::EnderPearl
                                  : ((stk.itemId == "snowball") ? ProjectileType::Snowball : ProjectileType::Egg);
                entities.spawnProjectile(pt, eyePosition() + forwardDir() * 0.45f,
                                         forwardDir() * 21.0f + glm::vec3(0, 1.2f, 0), true, 0.0f);
                if (sound) {
                    sound->playEvent(pt == ProjectileType::EnderPearl ? "entity.ender_pearl.throw" : "entity.snowball.throw",
                                     eyePosition(), false, 0.8f, 1.0f);
                }
                consumeStack(stk, 1);
                return true;
            }
        }

        // Place block
        if (!hit.hit || def->placesBlock == Blocks::Air) return false;
        placeCooldown_ = 0.22f;
        BlockID placeId = def->placesBlock;
        const BlockDef& pdef = blocks.get(placeId);

        if (pdef.placement == PlacementType::Slab && hit.blockId == placeId && (world.getMeta(hit.blockPos.x, hit.blockPos.y, hit.blockPos.z) & META_STATE_MASK) != 2) {
            uint8_t curM = world.getMeta(hit.blockPos.x, hit.blockPos.y, hit.blockPos.z) & META_STATE_MASK;
            if ((curM == 0 && hit.normal.y > 0) || (curM == 1 && hit.normal.y < 0)) {
                world.setBlock(hit.blockPos.x, hit.blockPos.y, hit.blockPos.z, placeId, 2);
                if (sound) sound->playEvent("block." + pdef.soundGroup + ".place", glm::vec3(hit.blockPos) + 0.5f, true);
                consumeStack(stk, 1);
                swingTimer = 1.0f;
                return true;
            }
        }

        glm::ivec3 targetPos = hit.placePos;
        BlockID existing = world.getBlock(targetPos.x, targetPos.y, targetPos.z);
        uint8_t existingMeta = world.getMeta(targetPos.x, targetPos.y, targetPos.z);
        bool existingWaterSrc = (existing == Blocks::Water && existingMeta == 0);
        if (existing != Blocks::Air && !blocks.get(existing).replaceable) return false;

        // Automatic Wall Torch when clicking a vertical wall
        uint8_t meta = 0;
        if (placeId == Blocks::Torch && hit.normal.y == 0) {
            placeId = Blocks::WallTorch;
            if (hit.normal.z < 0) meta = 0;      // north
            else if (hit.normal.z > 0) meta = 1; // south
            else if (hit.normal.x < 0) meta = 2; // west
            else meta = 3;                       // east
        } else if (pdef.name == "soul_torch" && hit.normal.y == 0) {
            BlockID wt = blocks.findBlockByName("soul_wall_torch");
            if (wt != Blocks::Air) {
                placeId = wt;
                if (hit.normal.z < 0) meta = 0;
                else if (hit.normal.z > 0) meta = 1;
                else if (hit.normal.x < 0) meta = 2;
                else meta = 3;
            }
        } else if (pdef.name == "redstone_torch" && hit.normal.y == 0) {
            BlockID wt = blocks.findBlockByName("redstone_wall_torch");
            if (wt != Blocks::Air) {
                placeId = wt;
                if (hit.normal.z < 0) meta = 0;
                else if (hit.normal.z > 0) meta = 1;
                else if (hit.normal.x < 0) meta = 2;
                else meta = 3;
            }
        } else {
            const BlockDef& finalDef = blocks.get(placeId);
            if (finalDef.solid) {
                AABB blockBox(glm::vec3(targetPos), glm::vec3(targetPos) + glm::vec3(1.0f));
                if (boundingBox().intersects(blockBox)) return false;
            }

            float hitFracY = hit.hitPoint.y - static_cast<float>(hit.blockPos.y);
            bool topHalf = (hit.normal.y < 0) || (hit.normal.y == 0 && hitFracY > 0.5f);
            glm::vec3 fwd = forwardDir();
            uint8_t facing4 = 0;
            if (std::abs(fwd.x) > std::abs(fwd.z)) facing4 = (fwd.x > 0) ? 3 : 2; // E : W
            else facing4 = (fwd.z > 0) ? 1 : 0; // S : N

            if (finalDef.placement == PlacementType::Axis) {
                if (std::abs(hit.normal.x) > 0) meta = 1;
                else if (std::abs(hit.normal.z) > 0) meta = 2;
                else meta = 0;
            } else if (finalDef.placement == PlacementType::Facing4) {
                if (finalDef.shapeKind == BlockShapeKind::Stairs) {
                    meta = static_cast<uint8_t>(facing4 | (topHalf ? 4 : 0));
                } else {
                    // Furnace / Chest / Carved Pumpkin face TOWARD the player (opposite of fwd)
                    meta = static_cast<uint8_t>((facing4 == 0) ? 1 : (facing4 == 1) ? 0 : (facing4 == 2) ? 3 : 2);
                }
            } else if (finalDef.placement == PlacementType::Slab) {
                meta = topHalf ? 1 : 0;
            } else if (finalDef.placement == PlacementType::Lantern) {
                meta = (hit.normal.y < 0) ? 1 : 0;
            } else if (finalDef.placement == PlacementType::Trapdoor) {
                meta = static_cast<uint8_t>(facing4 | (topHalf ? 4 : 0));
            } else if (finalDef.placement == PlacementType::FenceGate) {
                meta = facing4;
            } else if (finalDef.placement == PlacementType::Door) {
                BlockID upB = world.getBlock(targetPos.x, targetPos.y + 1, targetPos.z);
                bool upWaterSrc = (upB == Blocks::Water && world.getMeta(targetPos.x, targetPos.y + 1, targetPos.z) == 0);
                if (upB != Blocks::Air && !blocks.get(upB).replaceable) return false;
                meta = facing4;
                uint8_t upMeta = static_cast<uint8_t>(facing4 | 4 | (upWaterSrc ? META_WATERLOGGED : 0));
                world.setBlock(targetPos.x, targetPos.y + 1, targetPos.z, placeId, upMeta);
            } else if (finalDef.placement == PlacementType::Bed) {
                static constexpr int kDX[4] = {0, 0, -1, 1};
                static constexpr int kDZ[4] = {-1, 1, 0, 0};
                glm::ivec3 headPos = targetPos + glm::ivec3(kDX[facing4], 0, kDZ[facing4]);
                BlockID hb = world.getBlock(headPos.x, headPos.y, headPos.z);
                if (hb != Blocks::Air && !blocks.get(hb).replaceable) return false;
                meta = facing4;
                world.setBlock(headPos.x, headPos.y, headPos.z, placeId, static_cast<uint8_t>(facing4 | 4));
            }
        }

        const BlockDef& placedDef = blocks.get(placeId);
        if (existingWaterSrc && blocks.isWaterloggable(placeId, meta)) {
            meta |= META_WATERLOGGED;
        }
        world.setBlock(targetPos.x, targetPos.y, targetPos.z, placeId, meta);
        pendingPlacedBlocks.push_back({placedDef.name, stk.itemId});
        int faceCode = 1;
        if (hit.normal.y < 0) faceCode = 0;
        else if (hit.normal.y > 0) faceCode = 1;
        else if (hit.normal.z < 0) faceCode = 2;
        else if (hit.normal.z > 0) faceCode = 3;
        else if (hit.normal.x < 0) faceCode = 4;
        else if (hit.normal.x > 0) faceCode = 5;
        pendingRemoteActions.push_back({false, hit.blockPos, faceCode});
        if (sound) sound->playEvent("block." + placedDef.soundGroup + ".place", glm::vec3(targetPos) + 0.5f, true);
        consumeStack(stk, 1);
        swingTimer = 1.0f;
        return true;
    };

    if (!tryUseStack(inventory.heldStack())) {
        tryUseStack(inventory.offhand);
    }
    if (world.isRemote() && in.usePressed) {
        if (!hit.hit || !heldDef || heldDef->placesBlock == Blocks::Air) {
            pendingUseItemAir = true;
            swingTimer = 1.0f;
            placeCooldown_ = 0.18f;
        }
        if (hit.hit && (!heldDef || heldDef->placesBlock == Blocks::Air)) {
            int faceCode = 1;
            if (hit.normal.y < 0) faceCode = 0;
            else if (hit.normal.y > 0) faceCode = 1;
            else if (hit.normal.z < 0) faceCode = 2;
            else if (hit.normal.z > 0) faceCode = 3;
            else if (hit.normal.x < 0) faceCode = 4;
            else if (hit.normal.x > 0) faceCode = 5;
            pendingRemoteActions.push_back({false, hit.blockPos, faceCode});
        }
    }
}

} // namespace mc
