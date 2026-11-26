#pragma once

#include "assets/SoundEngine.hpp"
#include "core/Math.hpp"
#include "entity/Inventory.hpp"
#include "world/Biome.hpp"
#include "world/Block.hpp"
#include "world/Chunk.hpp"
#include "world/ChunkMesher.hpp"
#include "world/WorldGen.hpp"
#include <atomic>
#include <condition_variable>
#include <deque>
#include <filesystem>
#include <glm/glm.hpp>
#include <functional>
#include <memory>
#include <mutex>
#include <queue>
#include <shared_mutex>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace mc {

struct RaycastHit {
    bool hit = false;
    glm::ivec3 blockPos{0};
    glm::ivec3 normal{0};
    glm::ivec3 placePos{0};
    glm::vec3 hitPoint{0.0f};
    BlockID blockId = Blocks::Air;
    uint8_t hitMeta = 0;
    float distance = 0.0f;
};

struct PendingFallingBlock {
    glm::ivec3 pos{0};
    BlockID id = Blocks::Air;
    uint8_t meta = 0;
};

struct WorldSaveMeta {
    std::string folderName;
    std::string displayName;
    uint64_t seed = 4219837ULL;
    int gameMode = 0; // 0 = Survival, 1 = Creative
    int64_t timeOfDay = 1000;
    int64_t totalTicks = 1000;
    std::string lastPlayed;
    glm::vec3 playerPos{0.5f, 80.0f, 0.5f};
    float playerYaw = -90.0f;
    float playerPitch = 0.0f;
    float health = 20.0f;
    float hunger = 20.0f;
    int dimension = 0; // 0 = Overworld, 1 = Nether, 2 = End
    int worldType = 0; // 0 = Normal, 1 = Plano, 2 = Debug, 3 = Antiguo
    bool keepInventory = false;
    bool dragonDefeated = false;
    std::string sourceType; // "", "java", "bedrock"
    int yOffset = 0;
};

class World {
public:
    World() = default;
    ~World() { shutdown(); }

    World(const World&) = delete;
    World& operator=(const World&) = delete;

    void init(const std::string& worldFolderName, uint64_t seed, const BlockRegistry* blocks,
              const BiomeRegistry* biomes, SoundEngine* sound,
              WorldType worldType = WorldType::Normal);
    void initRemote(DimensionID dim, const BlockRegistry* blocks, const BiomeRegistry* biomes, SoundEngine* sound);
    void applyRemoteChunk(int cx, int cz, const std::vector<BlockID>& blockArr,
                          const std::vector<uint8_t>& metaArr, const std::vector<uint8_t>& biomeArr);
    void unloadRemoteChunk(int cx, int cz);
    void setRemoteDimension(DimensionID dim);
    bool isChunkReadyAt(float wx, float wz) const;
    bool isRemote() const { return remoteMode_; }
    void shutdown();

    void update(const glm::vec3& playerPos, int renderDistance, bool smoothLighting);
    void tickSimulation(float dt, const glm::vec3& playerPos);

    BlockID getBlock(int wx, int wy, int wz) const;
    uint8_t getMeta(int wx, int wy, int wz) const;
    bool isWaterAt(int wx, int wy, int wz) const;
    uint8_t getSkyLight(int wx, int wy, int wz) const;
    uint8_t getBlockLight(int wx, int wy, int wz) const;
    BiomeID getBiome(int wx, int wz) const;

    void setBlock(int wx, int wy, int wz, BlockID id, uint8_t meta = 0, bool markModified = true);
    void explode(const glm::vec3& center, float radius);
    RaycastHit raycast(const glm::vec3& origin, const glm::vec3& dir, float maxDist = 5.5f, bool hitFluids = false) const;
    glm::vec2 getFluidFlow(int wx, int wy, int wz) const;
    uint8_t getBlockConnectMask(int wx, int wy, int wz, BlockShapeKind selfKind) const;
    void gatherCollisionAABBs(const AABB& queryBox, std::vector<AABB>& out) const;
    void moveBoxWithCollision(glm::vec3& pos, glm::vec3& vel, float halfW, float height, float maxUpStep,
                              bool sneakEdgeGuard, bool& onGround, bool& horizCollided, float dt) const;
    void getBlockOutlineBoxes(int wx, int wy, int wz, std::vector<AABB>& out) const;
    uint8_t computeStairShapeAt(int wx, int wy, int wz) const;
    std::vector<PendingFallingBlock> popPendingFallingBlocks();

    // 27-slot persistent chest inventories & Survival Bonus Chest
    std::array<ItemStack, 27>& getOrOpenChest(const glm::ivec3& pos);
    void spawnBonusChest(const glm::ivec3& playerSpawn);
    void clearChestAt(const glm::ivec3& pos);
    bool isWorldReady() const { return blocks_ != nullptr; }

    int getTopSolidY(int wx, int wz) const;
    glm::vec3 findSafeSpawn();

    // Dimensions & Portals
    DimensionID dimension() const { return dimension_; }
    void switchDimension(DimensionID dim);
    bool tryIgniteNetherPortal(const glm::ivec3& firePos);
    bool tryActivateEndPortal(const glm::ivec3& framePos);
    glm::vec3 findOrBuildNetherPortalAt(const glm::vec3& targetPos);
    glm::vec3 ensureEndArrivalPlatform();
    void activateEndExitPortal();

    // Structures
    bool findNearestStructure(StructureType type, int originX, int originZ, StructureInfo& outInfo) const {
        return worldGen_.findNearestStructure(type, originX, originZ, dimension_, outInfo);
    }
    void ensureChunkGenerated(int wx, int wz) { ensureChunkSync(worldToChunk(wx, wz)); }

    // Render iteration helper (called on main thread while locking shared_lock)
    template <typename Fn>
    void forEachReadyChunk(Fn&& fn) const {
        std::shared_lock<std::shared_mutex> lock(worldMutex_);
        for (const auto& [coord, chunk] : chunks_) {
            if (chunk && (chunk->opaqueMesh.vertexCount > 0 || chunk->waterMesh.vertexCount > 0)) {
                fn(*chunk);
            }
        }
    }

    // Weather & Time
    int64_t worldTime() const { return worldTime_; }
    void setWorldTime(int64_t t) { worldTime_ = t; }
    int64_t totalTicks() const { return totalTicks_; }
    void setTotalTicks(int64_t t) { totalTicks_ = t; }
    bool isRaining() const { return raining_; }
    void setRaining(bool r) { raining_ = r; }
    bool isThundering() const { return thundering_; }
    void setThundering(bool t) { thundering_ = t; if (t) raining_ = true; }

    float getDaylightFactor() const; // 0.08 (midnight) .. 1.0 (noon)
    uint64_t seed() const { return worldGen_.seed(); }
    WorldType worldType() const { return worldGen_.worldType(); }
    const std::string& worldFolder() const { return worldFolder_; }
    const std::string& sourceType() const { return sourceType_; }
    int importYOffset() const { return importYOffset_; }

    size_t loadedChunkCount() const {
        std::shared_lock<std::shared_mutex> lock(worldMutex_);
        return chunks_.size();
    }

    // Save / Load
    void saveModifiedChunks() const;
    static std::vector<WorldSaveMeta> listSavedWorlds();

private:
    std::string worldFolder_;
    std::string sourceType_;
    int importYOffset_ = 0;
    bool remoteMode_ = false;
    WorldGen worldGen_;
    DimensionID dimension_ = DimensionID::Overworld;
    const BlockRegistry* blocks_ = nullptr;
    const BiomeRegistry* biomes_ = nullptr;
    SoundEngine* sound_ = nullptr;

    mutable std::shared_mutex worldMutex_;
    std::unordered_map<ChunkCoord, std::unique_ptr<Chunk>, ChunkCoordHash> chunks_;

    // Async worker pool
    struct WorkerJob {
        enum class Type { Generate, Mesh } type = Type::Generate;
        ChunkCoord coord{};
        bool smoothLighting = true;
    };
    std::vector<std::thread> workers_;
    std::mutex queueMutex_;
    std::condition_variable queueCv_;
    std::deque<WorkerJob> jobQueue_;
    std::atomic<bool> stopWorkers_{false};

    int64_t worldTime_ = 1200; // Morning
    int64_t totalTicks_ = 1200;
    float tickAccum_ = 0.0f;
    bool raining_ = false;
    bool thundering_ = false;
    float weatherTimer_ = 600.0f;

    struct IVec3Hash {
        size_t operator()(const glm::ivec3& p) const noexcept {
            uint64_t h = (static_cast<uint64_t>(static_cast<uint32_t>(p.x)) * 0x9E3779B97F4A7C15ULL) ^
                         (static_cast<uint64_t>(static_cast<uint32_t>(p.y)) * 0xBF58476D1CE4E5B9ULL) ^
                         (static_cast<uint64_t>(static_cast<uint32_t>(p.z)) * 0x94D049BB133111EBULL);
            h ^= h >> 30;
            h *= 0xBF58476D1CE4E5B9ULL;
            h ^= h >> 27;
            return static_cast<size_t>(h);
        }
    };
    struct ScheduledFluidTick {
        glm::ivec3 pos{0};
        int64_t executeTick = 0;
        bool operator>(const ScheduledFluidTick& o) const { return executeTick > o.executeTick; }
    };

    struct ChestKey {
        int x = 0, y = 0, z = 0, dim = 0;
        bool operator==(const ChestKey& o) const { return x == o.x && y == o.y && z == o.z && dim == o.dim; }
    };
    struct ChestKeyHash {
        size_t operator()(const ChestKey& k) const noexcept {
            uint64_t h = (static_cast<uint64_t>(static_cast<uint32_t>(k.x)) * 0x9E3779B97F4A7C15ULL) ^
                         (static_cast<uint64_t>(static_cast<uint32_t>(k.y)) * 0xBF58476D1CE4E5B9ULL) ^
                         (static_cast<uint64_t>(static_cast<uint32_t>(k.z)) * 0x94D049BB133111EBULL) ^
                         (static_cast<uint64_t>(k.dim) * 0x517CC1B727220A95ULL);
            h ^= h >> 30;
            h *= 0xBF58476D1CE4E5B9ULL;
            h ^= h >> 27;
            return static_cast<size_t>(h);
        }
    };

    std::vector<glm::ivec3> pendingGravityChecks_;
    std::vector<PendingFallingBlock> pendingFallingBlocks_;
    std::priority_queue<ScheduledFluidTick, std::vector<ScheduledFluidTick>, std::greater<ScheduledFluidTick>> fluidQueue_;
    std::unordered_set<glm::ivec3, IVec3Hash> queuedFluidSet_;
    mutable std::mutex chestMutex_;
    mutable std::unordered_map<ChestKey, std::array<ItemStack, 27>, ChestKeyHash> chestInventories_;
    ChunkCoord lastUpdateCenter_{999999, 999999};
    int lastRenderDistance_ = -1;
    bool lastSmoothLighting_ = true;

    static ChunkCoord worldToChunk(int wx, int wz);
    static int floorMod16(int v);
    Chunk* findChunkUnlocked(ChunkCoord c) const;
    bool isChunkGenerated(int wx, int wz) const;
    void setBlockRaw(int wx, int wy, int wz, BlockID id, uint8_t meta, bool markModified);
    int fluidDelayFor(BlockID fluidId) const;
    int fluidMaxDistFor(BlockID fluidId) const;
    void scheduleFluidTick(int wx, int wy, int wz, int delayTicks);
    void scheduleFluidAround(int wx, int wy, int wz);
    void tickFluidCell(int x, int y, int z, BlockID fluidId);
    bool canFluidReplace(BlockID bid, BlockID fluidId) const;
    int calcFluidSlopeDistance(int x, int y, int z, BlockID fluidId, uint8_t fallMeta, int depth, int excludedDir) const;
    void propagateBorderLightUnlocked(ChunkCoord cc);
    void relightAroundUnlocked(const glm::ivec3& pos, BlockID oldId, BlockID newId);
    std::filesystem::path chunkDir() const;
    void ensureChunkSync(ChunkCoord cc);
    bool loadChunkFromDisk(Chunk& chunk) const;
    void saveChunkToDisk(const Chunk& chunk) const;
    void workerLoop();
    void markNeighborsDirtyUnlocked(ChunkCoord c, int lx, int lz);
};

} // namespace mc
