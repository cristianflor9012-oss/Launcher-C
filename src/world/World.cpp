#include "world/World.hpp"
#include "world/ExternalWorldImporter.hpp"
#include "world/NbtStructure.hpp"
#include "core/Logger.hpp"
#include "core/PathUtils.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <ctime>
#include <fstream>
#include <nlohmann/json.hpp>
#include <queue>
#include <random>
#include <unordered_set>

namespace mc {

ChunkCoord World::worldToChunk(int wx, int wz) {
    auto fdiv = [](int a) {
        int q = a / CHUNK_W;
        if (a < 0 && (a % CHUNK_W) != 0) --q;
        return q;
    };
    return {fdiv(wx), fdiv(wz)};
}

int World::floorMod16(int v) {
    int r = v % 16;
    return r < 0 ? r + 16 : r;
}

Chunk* World::findChunkUnlocked(ChunkCoord c) const {
    auto it = chunks_.find(c);
    return (it != chunks_.end()) ? it->second.get() : nullptr;
}

void World::init(const std::string& worldFolderName, uint64_t seed, const BlockRegistry* blocks,
                 const BiomeRegistry* biomes, SoundEngine* sound, WorldType worldType) {
    shutdown();
    remoteMode_ = false;
    worldFolder_ = worldFolderName;
    sourceType_.clear();
    importYOffset_ = 0;
    blocks_ = blocks;
    biomes_ = biomes;
    sound_ = sound;
    dimension_ = DimensionID::Overworld;
    worldGen_.setDimension(dimension_);
    worldGen_.setWorldType(worldType);
    worldGen_.reseed(seed);
    worldTime_ = 1200;
    totalTicks_ = 1200;
    raining_ = false;
    thundering_ = false;
    {
        std::lock_guard<std::mutex> lock(chestMutex_);
        chestInventories_.clear();
    }

    if (!worldFolder_.empty()) {
        auto wdir = PathUtils::getSavesDir() / worldFolder_;
        ExternalWorldImporter::ensureWorldMetadataInitialized(wdir);
        auto wf = wdir / "world.json";
        if (std::filesystem::is_regular_file(wf)) {
            try {
                std::ifstream win(wf);
                nlohmann::json wj;
                win >> wj;
                sourceType_ = wj.value("sourceType", "");
                importYOffset_ = wj.value("yOffset", 0);
            } catch (...) {}
        }
        auto cf = wdir / "chests.json";
        if (std::filesystem::is_regular_file(cf)) {
            try {
                std::ifstream in(cf);
                nlohmann::json cj;
                in >> cj;
                if (cj.is_array()) {
                    for (const auto& entry : cj) {
                        ChestKey k{entry.value("x", 0), entry.value("y", 0), entry.value("z", 0), entry.value("dim", 0)};
                        std::array<ItemStack, 27> items{};
                        if (entry.contains("items") && entry["items"].is_array()) {
                            for (const auto& it : entry["items"]) {
                                int slot = it.value("slot", -1);
                                if (slot >= 0 && slot < 27) {
                                    items[static_cast<size_t>(slot)].itemId = it.value("id", "");
                                    items[static_cast<size_t>(slot)].count = it.value("count", 0);
                                }
                            }
                        }
                        std::lock_guard<std::mutex> lock(chestMutex_);
                        chestInventories_[k] = std::move(items);
                    }
                }
            } catch (...) {}
        }
    }

    stopWorkers_.store(false);

    unsigned int hc = std::thread::hardware_concurrency();
    int numWorkers = std::clamp(static_cast<int>(hc) - 1, 2, 4);
    for (int i = 0; i < numWorkers; ++i) {
        workers_.emplace_back(&World::workerLoop, this);
    }
    Logger::info("World initialized: '" + worldFolder_ + "' seed=" + std::to_string(seed) +
                 " (" + std::to_string(numWorkers) + " worker threads)");
}

void World::initRemote(DimensionID dim, const BlockRegistry* blocks, const BiomeRegistry* biomes, SoundEngine* sound) {
    shutdown();
    remoteMode_ = true;
    worldFolder_.clear();
    blocks_ = blocks;
    biomes_ = biomes;
    sound_ = sound;
    dimension_ = dim;
    worldGen_.setDimension(dim);
    worldTime_ = 6000;
    totalTicks_ = 6000;
    raining_ = false;
    thundering_ = false;
    stopWorkers_.store(false);
    unsigned int hc = std::thread::hardware_concurrency();
    int numWorkers = std::clamp(static_cast<int>(hc) - 1, 2, 4);
    for (int i = 0; i < numWorkers; ++i) {
        workers_.emplace_back(&World::workerLoop, this);
    }
    Logger::info("World initialized in REMOTE multiplayer mode (workers=" + std::to_string(numWorkers) + ")");
}

void World::setRemoteDimension(DimensionID dim) {
    if (!remoteMode_) return;
    {
        std::unique_lock<std::shared_mutex> wl(worldMutex_);
        chunks_.clear();
        dimension_ = dim;
        worldGen_.setDimension(dim);
    }
    std::lock_guard<std::mutex> ql(queueMutex_);
    jobQueue_.clear();
}

bool World::isChunkReadyAt(float wx, float wz) const {
    ChunkCoord cc = worldToChunk(static_cast<int>(std::floor(wx)), static_cast<int>(std::floor(wz)));
    std::shared_lock<std::shared_mutex> rlock(worldMutex_);
    Chunk* c = findChunkUnlocked(cc);
    return c != nullptr && c->state.load() >= ChunkState::Generated;
}

void World::applyRemoteChunk(int cx, int cz, const std::vector<BlockID>& blockArr,
                             const std::vector<uint8_t>& metaArr, const std::vector<uint8_t>& biomeArr) {
    if (!remoteMode_ || !blocks_) return;
    ChunkCoord cc{cx, cz};
    constexpr size_t TOTAL = static_cast<size_t>(CHUNK_W) * CHUNK_H * CHUNK_W;
    if (blockArr.size() < TOTAL) return;

    std::unique_lock<std::shared_mutex> wlock(worldMutex_);
    auto& slot = chunks_[cc];
    if (!slot) slot = std::make_unique<Chunk>(cc);
    Chunk& ch = *slot;
    for (int y = 0; y < CHUNK_H; ++y) {
        for (int z = 0; z < CHUNK_W; ++z) {
            for (int x = 0; x < CHUNK_W; ++x) {
                size_t idx = static_cast<size_t>((y * CHUNK_W + z) * CHUNK_W + x);
                ch.setBlock(x, y, z, blockArr[idx]);
                ch.setMeta(x, y, z, idx < metaArr.size() ? metaArr[idx] : 0);
            }
        }
    }
    for (int z = 0; z < CHUNK_W; ++z) {
        for (int x = 0; x < CHUNK_W; ++x) {
            size_t bidx = static_cast<size_t>(z * CHUNK_W + x);
            ch.setBiome(x, z, static_cast<BiomeID>(bidx < biomeArr.size() ? biomeArr[bidx] : 0));
        }
    }
    ch.recomputeLocalLighting(*blocks_);
    ch.borderLightDone.store(true);
    ch.modifiedByPlayer.store(false);
    ch.state.store(ChunkState::Generated);
    ch.meshDirty.store(true);

    static const int kNbr[4][2] = {{-1, 0}, {1, 0}, {0, -1}, {0, 1}};
    for (const auto& d : kNbr) {
        if (Chunk* nc = findChunkUnlocked({cx + d[0], cz + d[1]})) {
            if (nc->state.load() >= ChunkState::Generated) nc->meshDirty.store(true);
        }
    }
}

void World::unloadRemoteChunk(int cx, int cz) {
    if (!remoteMode_) return;
    std::unique_lock<std::shared_mutex> wlock(worldMutex_);
    auto it = chunks_.find({cx, cz});
    if (it != chunks_.end() && !it->second->hasPendingMesh.load()) {
        chunks_.erase(it);
    }
}

void World::shutdown() {
    if (!workers_.empty()) {
        stopWorkers_.store(true);
        queueCv_.notify_all();
        for (auto& t : workers_) {
            if (t.joinable()) t.join();
        }
        workers_.clear();
    }
    if (!remoteMode_) saveModifiedChunks();
    remoteMode_ = false;
    {
        std::lock_guard<std::mutex> ql(queueMutex_);
        jobQueue_.clear();
    }
    {
        std::unique_lock<std::shared_mutex> wl(worldMutex_);
        chunks_.clear();
    }
    pendingGravityChecks_.clear();
    pendingFallingBlocks_.clear();
    fluidQueue_ = {};
    queuedFluidSet_.clear();
    {
        std::lock_guard<std::mutex> lock(chestMutex_);
        chestInventories_.clear();
    }
    lastUpdateCenter_ = {999999, 999999};
    lastRenderDistance_ = -1;
}

void World::workerLoop() {
    while (!stopWorkers_.load()) {
        WorkerJob job{};
        {
            std::unique_lock<std::mutex> lock(queueMutex_);
            queueCv_.wait(lock, [&] { return stopWorkers_.load() || !jobQueue_.empty(); });
            if (stopWorkers_.load()) break;
            job = jobQueue_.front();
            jobQueue_.pop_front();
        }

        std::shared_lock<std::shared_mutex> wlock(worldMutex_);
        Chunk* c = findChunkUnlocked(job.coord);
        if (!c) continue;

        if (job.type == WorkerJob::Type::Generate) {
            if (!loadChunkFromDisk(*c)) {
                worldGen_.generateChunk(*c, *blocks_, dimension_);
            } else {
                c->recomputeLocalLighting(*blocks_);
                c->state.store(ChunkState::Generated);
                c->meshDirty.store(true);
            }
        } else if (job.type == WorkerJob::Type::Mesh) {
            if (c->state.load() < ChunkState::Generated) continue;
            ChunkNeighborView nv{};
            bool neighborsReady = true;
            for (int dz = -1; dz <= 1 && neighborsReady; ++dz) {
                for (int dx = -1; dx <= 1; ++dx) {
                    Chunk* nc = findChunkUnlocked({job.coord.x + dx, job.coord.z + dz});
                    if (!nc || nc->state.load() < ChunkState::Generated) {
                        neighborsReady = false;
                        break;
                    }
                    nv.grid[(dz + 1) * 3 + (dx + 1)] = nc;
                }
            }
            if (!neighborsReady) {
                c->state.store(ChunkState::Generated);
                c->meshDirty.store(true);
                continue;
            }
            if (c->lightDirty.load()) {
                c->recomputeLocalLighting(*blocks_);
            }
            ChunkMesher::buildMesh(*c, nv, *blocks_, *biomes_, job.smoothLighting);
        }
    }
}

void World::update(const glm::vec3& playerPos, int renderDistance, bool smoothLighting) {
    ChunkCoord center = worldToChunk(static_cast<int>(std::floor(playerPos.x)),
                                     static_cast<int>(std::floor(playerPos.z)));
    int genRadius = renderDistance + 2;
    bool regionChanged = (center.x != lastUpdateCenter_.x || center.z != lastUpdateCenter_.z ||
                          renderDistance != lastRenderDistance_);

    std::vector<ChunkCoord> toGenerate;
    std::vector<std::pair<int, ChunkCoord>> toMesh;

    {
        std::unique_lock<std::shared_mutex> wlock(worldMutex_);

        if (smoothLighting != lastSmoothLighting_) {
            lastSmoothLighting_ = smoothLighting;
            for (auto& [_, ch] : chunks_) {
                if (ch && ch->state.load() >= ChunkState::Generated) ch->meshDirty.store(true);
            }
        }

        if (regionChanged) {
            lastUpdateCenter_ = center;
            lastRenderDistance_ = renderDistance;

            if (!remoteMode_) {
                // 1. Unload far chunks
                for (auto it = chunks_.begin(); it != chunks_.end();) {
                    int dx = std::abs(it->first.x - center.x);
                    int dz = std::abs(it->first.z - center.z);
                    ChunkState st = it->second->state.load();
                    if ((dx > genRadius + 3 || dz > genRadius + 3) &&
                        (st == ChunkState::Ready || st == ChunkState::Generated) &&
                        !it->second->hasPendingMesh.load()) {
                        if (it->second->modifiedByPlayer.load()) {
                            saveChunkToDisk(*it->second);
                        }
                        it = chunks_.erase(it);
                    } else {
                        ++it;
                    }
                }

                // 2. Spiral perimeter ring chunk creation (O(r^2) instead of O(r^3), runs only on chunk change)
                for (int r = 0; r <= genRadius; ++r) {
                    for (int dz = -r; dz <= r; ++dz) {
                        for (int dx = -r; dx <= r; ++dx) {
                            if (std::max(std::abs(dx), std::abs(dz)) != r) continue;
                            ChunkCoord cc{center.x + dx, center.z + dz};
                            if (chunks_.find(cc) == chunks_.end()) {
                                auto ch = std::make_unique<Chunk>(cc);
                                ch->state.store(ChunkState::Generating);
                                chunks_.emplace(cc, std::move(ch));
                                toGenerate.push_back(cc);
                            }
                        }
                    }
                }
            }
        }

        // 3. Collect meshes to upload (capped to avoid frame hitches) and dirty chunks to mesh
        int uploaded = 0;
        for (auto& [cc, ch] : chunks_) {
            if (ch->hasPendingMesh.load() && uploaded < 4) {
                ch->uploadPendingMesh();
                ++uploaded;
            }
            ChunkState st = ch->state.load();
            if ((st == ChunkState::Generated || st == ChunkState::Ready) && ch->meshDirty.load() && !ch->hasPendingMesh.load()) {
                int dx = std::abs(cc.x - center.x);
                int dz = std::abs(cc.z - center.z);
                if (dx <= renderDistance && dz <= renderDistance) {
                    bool allNeighborsGen = true;
                    if (!remoteMode_) {
                        for (int nz = -1; nz <= 1 && allNeighborsGen; ++nz) {
                            for (int nx = -1; nx <= 1; ++nx) {
                                Chunk* nc = findChunkUnlocked({cc.x + nx, cc.z + nz});
                                if (!nc || nc->state.load() < ChunkState::Generated) {
                                    allNeighborsGen = false;
                                    break;
                                }
                            }
                        }
                    }
                    if (allNeighborsGen) {
                        if (!ch->borderLightDone.load()) {
                            propagateBorderLightUnlocked(cc);
                        }
                        ch->state.store(ChunkState::Meshing);
                        ch->meshDirty.store(false);
                        toMesh.push_back({dx * dx + dz * dz, cc});
                    }
                }
            }
        }
    }

    if (!toGenerate.empty() || !toMesh.empty()) {
        std::sort(toMesh.begin(), toMesh.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
        std::lock_guard<std::mutex> ql(queueMutex_);
        for (const auto& cc : toGenerate) {
            jobQueue_.push_back({WorkerJob::Type::Generate, cc, smoothLighting});
        }
        for (const auto& [dist, cc] : toMesh) {
            (void)dist;
            jobQueue_.push_back({WorkerJob::Type::Mesh, cc, smoothLighting});
        }
        queueCv_.notify_all();
    }
}

void World::tickSimulation(float dt, const glm::vec3& playerPos) {
    if (remoteMode_) return;
    tickAccum_ += dt;
    while (tickAccum_ >= 0.05f) {
        tickAccum_ -= 0.05f;
        worldTime_ = (worldTime_ + 1) % 24000;
        totalTicks_++;

        weatherTimer_ -= 0.05f;
        if (weatherTimer_ <= 0.0f) {
            static std::mt19937 rng{std::random_device{}()};
            std::uniform_real_distribution<float> d(0.0f, 1.0f);
            if (raining_) {
                raining_ = false;
                thundering_ = false;
                weatherTimer_ = 480.0f + d(rng) * 420.0f;
            } else if (d(rng) < 0.25f) {
                raining_ = true;
                thundering_ = (d(rng) < 0.2f);
                weatherTimer_ = 120.0f + d(rng) * 180.0f;
            } else {
                weatherTimer_ = 300.0f + d(rng) * 300.0f;
            }
        }

        // Process falling blocks (sand/gravel/anvils/concrete powder) -> spawn physical FallingBlock entities
        if (!pendingGravityChecks_.empty()) {
            std::vector<glm::ivec3> grav;
            std::swap(grav, pendingGravityChecks_);
            int processedG = 0;
            for (const glm::ivec3& p : grav) {
                if (++processedG > 48) {
                    pendingGravityChecks_.push_back(p);
                    continue;
                }
                if (p.y <= 1) continue;
                BlockID bid = getBlock(p.x, p.y, p.z);
                if (bid != Blocks::Air && blocks_ && blocks_->get(bid).gravityAffected) {
                    BlockID below = getBlock(p.x, p.y - 1, p.z);
                    if (below == Blocks::Air || below == Blocks::Water || below == Blocks::Lava || blocks_->get(below).replaceable) {
                        uint8_t meta = getMeta(p.x, p.y, p.z);
                        setBlock(p.x, p.y, p.z, Blocks::Air);
                        pendingFallingBlocks_.push_back({p, bid, meta});
                    }
                }
            }
        }

        int fluidProcessed = 0;
        while (!fluidQueue_.empty() && fluidProcessed < 128 && fluidQueue_.top().executeTick <= totalTicks_) {
            glm::ivec3 p = fluidQueue_.top().pos;
            fluidQueue_.pop();
            queuedFluidSet_.erase(p);
            BlockID fb = getBlock(p.x, p.y, p.z);
            if (fb == Blocks::Water || fb == Blocks::Lava) {
                tickFluidCell(p.x, p.y, p.z, fb);
            } else if (fb != Blocks::Air && isMetaWaterlogged(getMeta(p.x, p.y, p.z))) {
                tickFluidCell(p.x, p.y, p.z, Blocks::Water);
            }
            ++fluidProcessed;
        }
    }

    // Occasional ambient cave sound when player is underground in low skylight
    static float caveSoundTimer = 18.0f;
    caveSoundTimer -= dt;
    if (caveSoundTimer <= 0.0f && sound_) {
        caveSoundTimer = 22.0f;
        int px = static_cast<int>(std::floor(playerPos.x));
        int py = static_cast<int>(std::floor(playerPos.y));
        int pz = static_cast<int>(std::floor(playerPos.z));
        if (getSkyLight(px, py, pz) <= 3 && py < 56) {
            sound_->playEvent("ambient.cave", playerPos, false, 0.7f, 1.0f, SoundCategory::Ambient);
        }
    }
}

BlockID World::getBlock(int wx, int wy, int wz) const {
    if (wy < 0 || wy >= CHUNK_H) return Blocks::Air;
    std::shared_lock<std::shared_mutex> lock(worldMutex_);
    Chunk* c = findChunkUnlocked(worldToChunk(wx, wz));
    if (!c || c->state.load() < ChunkState::Generated) return Blocks::Air;
    return c->getBlock(floorMod16(wx), wy, floorMod16(wz));
}

uint8_t World::getMeta(int wx, int wy, int wz) const {
    if (wy < 0 || wy >= CHUNK_H) return 0;
    std::shared_lock<std::shared_mutex> lock(worldMutex_);
    Chunk* c = findChunkUnlocked(worldToChunk(wx, wz));
    if (!c || c->state.load() < ChunkState::Generated) return 0;
    return c->getMeta(floorMod16(wx), wy, floorMod16(wz));
}

bool World::isWaterAt(int wx, int wy, int wz) const {
    BlockID bid = getBlock(wx, wy, wz);
    if (bid == Blocks::Water) return true;
    return bid != Blocks::Air && bid != Blocks::Lava && isMetaWaterlogged(getMeta(wx, wy, wz));
}

uint8_t World::getSkyLight(int wx, int wy, int wz) const {
    if (wy < 0) return 0;
    if (wy >= CHUNK_H) return 15;
    std::shared_lock<std::shared_mutex> lock(worldMutex_);
    Chunk* c = findChunkUnlocked(worldToChunk(wx, wz));
    if (!c || c->state.load() < ChunkState::Generated) return 15;
    return c->getSkyLight(floorMod16(wx), wy, floorMod16(wz));
}

uint8_t World::getBlockLight(int wx, int wy, int wz) const {
    if (wy < 0 || wy >= CHUNK_H) return 0;
    std::shared_lock<std::shared_mutex> lock(worldMutex_);
    Chunk* c = findChunkUnlocked(worldToChunk(wx, wz));
    if (!c || c->state.load() < ChunkState::Generated) return 0;
    return c->getBlockLight(floorMod16(wx), wy, floorMod16(wz));
}

BiomeID World::getBiome(int wx, int wz) const {
    std::shared_lock<std::shared_mutex> lock(worldMutex_);
    Chunk* c = findChunkUnlocked(worldToChunk(wx, wz));
    if (c && c->state.load() >= ChunkState::Generated) {
        return c->getBiome(floorMod16(wx), floorMod16(wz));
    }
    return worldGen_.sampleBiome(wx, wz);
}

void World::markNeighborsDirtyUnlocked(ChunkCoord c, int lx, int lz) {
    if (lx == 0) if (Chunk* n = findChunkUnlocked({c.x - 1, c.z})) n->meshDirty.store(true);
    if (lx == 15) if (Chunk* n = findChunkUnlocked({c.x + 1, c.z})) n->meshDirty.store(true);
    if (lz == 0) if (Chunk* n = findChunkUnlocked({c.x, c.z - 1})) n->meshDirty.store(true);
    if (lz == 15) if (Chunk* n = findChunkUnlocked({c.x, c.z + 1})) n->meshDirty.store(true);
}

void World::propagateBorderLightUnlocked(ChunkCoord cc) {
    Chunk* center = findChunkUnlocked(cc);
    if (!center || center->state.load() < ChunkState::Generated) return;
    center->borderLightDone.store(true);

    std::queue<glm::ivec3> skyQ;
    std::queue<glm::ivec3> blkQ;

    auto seedPair = [&](int wxA, int wy, int wzA, int wxB, int wzB, Chunk* cA, Chunk* cB) {
        const auto& dA = blocks_->get(cA->getBlock(floorMod16(wxA), wy, floorMod16(wzA)));
        const auto& dB = blocks_->get(cB->getBlock(floorMod16(wxB), wy, floorMod16(wzB)));
        uint8_t sA = cA->getSkyLight(floorMod16(wxA), wy, floorMod16(wzA));
        uint8_t sB = cB->getSkyLight(floorMod16(wxB), wy, floorMod16(wzB));
        if (!dB.opaque && sA > sB + std::max<uint8_t>(1, dB.lightFilter)) skyQ.push({wxA, wy, wzA});
        if (!dA.opaque && sB > sA + std::max<uint8_t>(1, dA.lightFilter)) skyQ.push({wxB, wy, wzB});

        uint8_t bA = cA->getBlockLight(floorMod16(wxA), wy, floorMod16(wzA));
        uint8_t bB = cB->getBlockLight(floorMod16(wxB), wy, floorMod16(wzB));
        if (!dB.opaque && bA > bB + 1) blkQ.push({wxA, wy, wzA});
        if (!dA.opaque && bB > bA + 1) blkQ.push({wxB, wy, wzB});
    };

    int bx = cc.x * CHUNK_W;
    int bz = cc.z * CHUNK_D;
    if (Chunk* n = findChunkUnlocked({cc.x - 1, cc.z}); n && n->state.load() >= ChunkState::Generated) {
        for (int z = 0; z < CHUNK_D; ++z)
            for (int y = 0; y < CHUNK_H; ++y)
                seedPair(bx, y, bz + z, bx - 1, bz + z, center, n);
    }
    if (Chunk* n = findChunkUnlocked({cc.x + 1, cc.z}); n && n->state.load() >= ChunkState::Generated) {
        for (int z = 0; z < CHUNK_D; ++z)
            for (int y = 0; y < CHUNK_H; ++y)
                seedPair(bx + 15, y, bz + z, bx + 16, bz + z, center, n);
    }
    if (Chunk* n = findChunkUnlocked({cc.x, cc.z - 1}); n && n->state.load() >= ChunkState::Generated) {
        for (int x = 0; x < CHUNK_W; ++x)
            for (int y = 0; y < CHUNK_H; ++y)
                seedPair(bx + x, y, bz, bx + x, bz - 1, center, n);
    }
    if (Chunk* n = findChunkUnlocked({cc.x, cc.z + 1}); n && n->state.load() >= ChunkState::Generated) {
        for (int x = 0; x < CHUNK_W; ++x)
            for (int y = 0; y < CHUNK_H; ++y)
                seedPair(bx + x, y, bz + 15, bx + x, bz + 16, center, n);
    }

    constexpr int dx[6] = {1, -1, 0, 0, 0, 0};
    constexpr int dy[6] = {0, 0, 1, -1, 0, 0};
    constexpr int dz[6] = {0, 0, 0, 0, 1, -1};

    while (!skyQ.empty()) {
        glm::ivec3 p = skyQ.front();
        skyQ.pop();
        Chunk* sc = findChunkUnlocked(worldToChunk(p.x, p.z));
        if (!sc) continue;
        uint8_t sl = sc->getSkyLight(floorMod16(p.x), p.y, floorMod16(p.z));
        if (sl <= 1) continue;
        for (int d = 0; d < 6; ++d) {
            int nx = p.x + dx[d], ny = p.y + dy[d], nz = p.z + dz[d];
            if (ny < 0 || ny >= CHUNK_H) continue;
            ChunkCoord ncc = worldToChunk(nx, nz);
            Chunk* nc = findChunkUnlocked(ncc);
            if (!nc || nc->state.load() < ChunkState::Generated) continue;
            int lx = floorMod16(nx), lz = floorMod16(nz);
            const auto& nb = blocks_->get(nc->getBlock(lx, ny, lz));
            if (nb.opaque) continue;
            int nextL = static_cast<int>(sl) - std::max<int>(1, nb.lightFilter);
            if (nextL > static_cast<int>(nc->getSkyLight(lx, ny, lz))) {
                nc->setSkyLight(lx, ny, lz, static_cast<uint8_t>(nextL));
                nc->meshDirty.store(true);
                skyQ.push({nx, ny, nz});
            }
        }
    }

    while (!blkQ.empty()) {
        glm::ivec3 p = blkQ.front();
        blkQ.pop();
        Chunk* sc = findChunkUnlocked(worldToChunk(p.x, p.z));
        if (!sc) continue;
        uint8_t bl = sc->getBlockLight(floorMod16(p.x), p.y, floorMod16(p.z));
        if (bl <= 1) continue;
        for (int d = 0; d < 6; ++d) {
            int nx = p.x + dx[d], ny = p.y + dy[d], nz = p.z + dz[d];
            if (ny < 0 || ny >= CHUNK_H) continue;
            ChunkCoord ncc = worldToChunk(nx, nz);
            Chunk* nc = findChunkUnlocked(ncc);
            if (!nc || nc->state.load() < ChunkState::Generated) continue;
            int lx = floorMod16(nx), lz = floorMod16(nz);
            const auto& nb = blocks_->get(nc->getBlock(lx, ny, lz));
            if (nb.opaque) continue;
            int nextL = static_cast<int>(bl) - 1;
            if (nextL > static_cast<int>(nc->getBlockLight(lx, ny, lz))) {
                nc->setBlockLight(lx, ny, lz, static_cast<uint8_t>(nextL));
                nc->meshDirty.store(true);
                blkQ.push({nx, ny, nz});
            }
        }
    }
}

void World::relightAroundUnlocked(const glm::ivec3& pos, BlockID oldId, BlockID newId) {
    constexpr int dx[6] = {1, -1, 0, 0, 0, 0};
    constexpr int dy[6] = {0, 0, 1, -1, 0, 0};
    constexpr int dz[6] = {0, 0, 0, 0, 1, -1};

    auto getChunkAt = [&](int wx, int wy, int wz) -> Chunk* {
        if (wy < 0 || wy >= CHUNK_H) return nullptr;
        Chunk* c = findChunkUnlocked(worldToChunk(wx, wz));
        if (!c || c->state.load() < ChunkState::Generated) return nullptr;
        return c;
    };

    auto markTouched = [&](Chunk* c, int wx, int wz) {
        if (!c) return;
        c->meshDirty.store(true);
        markNeighborsDirtyUnlocked(c->coord(), floorMod16(wx), floorMod16(wz));
    };

    // 1. Block Light removal & flood-fill across chunk boundaries
    struct RemNode {
        glm::ivec3 p;
        uint8_t val;
    };
    std::queue<RemNode> blkRemQ;
    std::queue<glm::ivec3> blkAddQ;

    Chunk* pc = getChunkAt(pos.x, pos.y, pos.z);
    if (pc) {
        int lx = floorMod16(pos.x), lz = floorMod16(pos.z);
        uint8_t oldBlk = pc->getBlockLight(lx, pos.y, lz);
        uint8_t newEmit = blocks_->get(newId).lightEmit;

        if (oldBlk > 0 && newEmit < oldBlk) {
            pc->setBlockLight(lx, pos.y, lz, 0);
            markTouched(pc, pos.x, pos.z);
            blkRemQ.push({pos, oldBlk});
        }
        while (!blkRemQ.empty()) {
            RemNode r = blkRemQ.front();
            blkRemQ.pop();
            for (int d = 0; d < 6; ++d) {
                int nx = r.p.x + dx[d], ny = r.p.y + dy[d], nz = r.p.z + dz[d];
                Chunk* nc = getChunkAt(nx, ny, nz);
                if (!nc) continue;
                int nlx = floorMod16(nx), nlz = floorMod16(nz);
                uint8_t nl = nc->getBlockLight(nlx, ny, nlz);
                if (nl == 0) continue;
                if (nl < r.val) {
                    nc->setBlockLight(nlx, ny, nlz, 0);
                    markTouched(nc, nx, nz);
                    uint8_t nbEmit = blocks_->get(nc->getBlock(nlx, ny, nlz)).lightEmit;
                    if (nbEmit > 0) {
                        nc->setBlockLight(nlx, ny, nlz, nbEmit);
                        blkAddQ.push({nx, ny, nz});
                    }
                    blkRemQ.push({{nx, ny, nz}, nl});
                } else if (nl >= r.val) {
                    blkAddQ.push({nx, ny, nz});
                }
            }
        }

        if (newEmit > 0) {
            pc->setBlockLight(lx, pos.y, lz, newEmit);
            markTouched(pc, pos.x, pos.z);
            blkAddQ.push(pos);
        } else {
            // If an opaque wall was broken, seed adjacent lit blocks to spill light through the opening
            for (int d = 0; d < 6; ++d) {
                int nx = pos.x + dx[d], ny = pos.y + dy[d], nz = pos.z + dz[d];
                Chunk* nc = getChunkAt(nx, ny, nz);
                if (nc && nc->getBlockLight(floorMod16(nx), ny, floorMod16(nz)) > 1) {
                    blkAddQ.push({nx, ny, nz});
                }
            }
        }

        while (!blkAddQ.empty()) {
            glm::ivec3 p = blkAddQ.front();
            blkAddQ.pop();
            Chunk* sc = getChunkAt(p.x, p.y, p.z);
            if (!sc) continue;
            uint8_t bl = sc->getBlockLight(floorMod16(p.x), p.y, floorMod16(p.z));
            if (bl <= 1) continue;
            for (int d = 0; d < 6; ++d) {
                int nx = p.x + dx[d], ny = p.y + dy[d], nz = p.z + dz[d];
                Chunk* nc = getChunkAt(nx, ny, nz);
                if (!nc) continue;
                int nlx = floorMod16(nx), nlz = floorMod16(nz);
                if (blocks_->get(nc->getBlock(nlx, ny, nlz)).opaque) continue;
                int nextL = static_cast<int>(bl) - 1;
                if (nextL > static_cast<int>(nc->getBlockLight(nlx, ny, nlz))) {
                    nc->setBlockLight(nlx, ny, nlz, static_cast<uint8_t>(nextL));
                    markTouched(nc, nx, nz);
                    blkAddQ.push({nx, ny, nz});
                }
            }
        }

        // 2. Sky Light column recompute + cross-chunk flood fill when opacity changes
        if (blocks_->get(oldId).lightFilter != blocks_->get(newId).lightFilter ||
            blocks_->get(oldId).opaque != blocks_->get(newId).opaque) {
            std::queue<RemNode> skyRemQ;
            std::queue<glm::ivec3> skyAddQ;
            uint8_t sky = 15;
            for (int y = CHUNK_H - 1; y >= 0; --y) {
                const auto& bd = blocks_->get(pc->getBlock(lx, y, lz));
                if (bd.lightFilter > 0 && sky > 0) {
                    int atten = std::max<int>(1, bd.lightFilter);
                    sky = static_cast<uint8_t>(std::max(0, static_cast<int>(sky) - atten));
                }
                uint8_t prev = pc->getSkyLight(lx, y, lz);
                if (sky < prev) {
                    pc->setSkyLight(lx, y, lz, sky);
                    markTouched(pc, pos.x, pos.z);
                    skyRemQ.push({{pos.x, y, pos.z}, prev});
                } else if (sky > prev) {
                    pc->setSkyLight(lx, y, lz, sky);
                    markTouched(pc, pos.x, pos.z);
                    skyAddQ.push({pos.x, y, pos.z});
                }
            }
            for (int d = 0; d < 6; ++d) {
                int nx = pos.x + dx[d], ny = pos.y + dy[d], nz = pos.z + dz[d];
                Chunk* nc = getChunkAt(nx, ny, nz);
                if (nc && nc->getSkyLight(floorMod16(nx), ny, floorMod16(nz)) > 1) {
                    skyAddQ.push({nx, ny, nz});
                }
            }
            while (!skyRemQ.empty()) {
                RemNode r = skyRemQ.front();
                skyRemQ.pop();
                for (int d = 0; d < 6; ++d) {
                    int nx = r.p.x + dx[d], ny = r.p.y + dy[d], nz = r.p.z + dz[d];
                    Chunk* nc = getChunkAt(nx, ny, nz);
                    if (!nc) continue;
                    int nlx = floorMod16(nx), nlz = floorMod16(nz);
                    uint8_t ns = nc->getSkyLight(nlx, ny, nlz);
                    if (ns == 0) continue;
                    if (ns < r.val && (d != 3 || ns < 15)) {
                        nc->setSkyLight(nlx, ny, nlz, 0);
                        markTouched(nc, nx, nz);
                        skyRemQ.push({{nx, ny, nz}, ns});
                    } else if (ns >= r.val) {
                        skyAddQ.push({nx, ny, nz});
                    }
                }
            }
            while (!skyAddQ.empty()) {
                glm::ivec3 p = skyAddQ.front();
                skyAddQ.pop();
                Chunk* sc = getChunkAt(p.x, p.y, p.z);
                if (!sc) continue;
                uint8_t sl = sc->getSkyLight(floorMod16(p.x), p.y, floorMod16(p.z));
                if (sl <= 1) continue;
                for (int d = 0; d < 6; ++d) {
                    int nx = p.x + dx[d], ny = p.y + dy[d], nz = p.z + dz[d];
                    Chunk* nc = getChunkAt(nx, ny, nz);
                    if (!nc) continue;
                    int nlx = floorMod16(nx), nlz = floorMod16(nz);
                    const auto& nb = blocks_->get(nc->getBlock(nlx, ny, nlz));
                    if (nb.opaque) continue;
                    int nextL = static_cast<int>(sl) - std::max<int>(1, nb.lightFilter);
                    if (nextL > static_cast<int>(nc->getSkyLight(nlx, ny, nlz))) {
                        nc->setSkyLight(nlx, ny, nlz, static_cast<uint8_t>(nextL));
                        markTouched(nc, nx, nz);
                        skyAddQ.push({nx, ny, nz});
                    }
                }
            }
        }
    }
}

bool World::isChunkGenerated(int wx, int wz) const {
    std::shared_lock<std::shared_mutex> lock(worldMutex_);
    Chunk* c = findChunkUnlocked(worldToChunk(wx, wz));
    return c && c->state.load() >= ChunkState::Generated;
}

void World::setBlockRaw(int wx, int wy, int wz, BlockID id, uint8_t meta, bool markModified) {
    if (wy <= 0 || wy >= CHUNK_H) return;
    ChunkCoord cc = worldToChunk(wx, wz);
    int lx = floorMod16(wx);
    int lz = floorMod16(wz);

    std::unique_lock<std::shared_mutex> lock(worldMutex_);
    Chunk* c = findChunkUnlocked(cc);
    if (!c || c->state.load() < ChunkState::Generated) return;
    BlockID oldId = c->getBlock(lx, wy, lz);
    uint8_t oldMeta = c->getMeta(lx, wy, lz);
    if (oldId == id && oldMeta == meta) return;
    c->setBlock(lx, wy, lz, id, meta);
    if (markModified) {
        c->modifiedByPlayer.store(true);
        if ((id == Blocks::Water || id == Blocks::Lava) && wy > 1 && c->getBlock(lx, wy - 1, lz) == Blocks::GrassBlock) {
            c->setBlock(lx, wy - 1, lz, Blocks::Dirt, 0);
        }
    }
    relightAroundUnlocked({wx, wy, wz}, oldId, id);
    c->meshDirty.store(true);
    markNeighborsDirtyUnlocked(cc, lx, lz);
}

int World::fluidDelayFor(BlockID fluidId) const {
    if (fluidId == Blocks::Lava) {
        return (dimension_ == DimensionID::Nether) ? 6 : 30;
    }
    return 5;
}

int World::fluidMaxDistFor(BlockID fluidId) const {
    if (fluidId == Blocks::Lava) {
        return (dimension_ == DimensionID::Nether) ? 9 : 5;
    }
    return 7;
}

void World::scheduleFluidTick(int wx, int wy, int wz, int delayTicks) {
    if (wy <= 0 || wy >= CHUNK_H) return;
    glm::ivec3 p{wx, wy, wz};
    if (queuedFluidSet_.insert(p).second) {
        fluidQueue_.push({p, totalTicks_ + std::max(1, delayTicks)});
    }
}

void World::scheduleFluidAround(int wx, int wy, int wz) {
    static constexpr int kD[7][3] = {{0,0,0},{0,1,0},{1,0,0},{-1,0,0},{0,0,1},{0,0,-1},{0,-1,0}};
    for (int i = 0; i < 7; ++i) {
        int nx = wx + kD[i][0], ny = wy + kD[i][1], nz = wz + kD[i][2];
        if (ny <= 0 || ny >= CHUNK_H) continue;
        BlockID nb = getBlock(nx, ny, nz);
        if (nb == Blocks::Water || nb == Blocks::Lava) {
            scheduleFluidTick(nx, ny, nz, fluidDelayFor(nb));
        } else if (nb != Blocks::Air && isMetaWaterlogged(getMeta(nx, ny, nz))) {
            scheduleFluidTick(nx, ny, nz, fluidDelayFor(Blocks::Water));
        }
    }
}

bool World::canFluidReplace(BlockID bid, BlockID /*fluidId*/) const {
    if (bid == Blocks::Air) return true;
    if (bid == Blocks::Water || bid == Blocks::Lava ||
        bid == Blocks::NetherPortal || bid == Blocks::EndPortal) {
        return false;
    }
    const BlockDef& def = blocks_->get(bid);
    if (def.solid) return false;
    if (def.replaceable) return true;
    return bid == Blocks::ShortGrass || bid == Blocks::Fern ||
           bid == Blocks::Dandelion || bid == Blocks::Poppy ||
           bid == Blocks::BlueOrchid || bid == Blocks::Cornflower ||
           bid == Blocks::OxeyeDaisy || bid == Blocks::OakSapling ||
           bid == Blocks::DeadBush || bid == Blocks::BrownMushroom ||
           bid == Blocks::RedMushroom || bid == Blocks::Torch ||
           bid == Blocks::WallTorch || bid == Blocks::SnowLayer ||
           bid == Blocks::Cobweb || bid == Blocks::Fire;
}

int World::calcFluidSlopeDistance(int x, int y, int z, BlockID fluidId, uint8_t fallMeta, int depth, int excludedDir) const {
    static constexpr int dx[4] = {1, -1, 0, 0};
    static constexpr int dz[4] = {0, 0, 1, -1};
    static constexpr int opp[4] = {1, 0, 3, 2};
    (void)fallMeta;

    int best = 5;
    for (int d = 0; d < 4; ++d) {
        if (d == excludedDir) continue;
        int nx = x + dx[d], nz = z + dz[d];
        if (!isChunkGenerated(nx, nz)) continue;

        BlockID nb = getBlock(nx, y, nz);
        if (!canFluidReplace(nb, fluidId) && nb != fluidId) continue;
        if (nb == fluidId && getMeta(nx, y, nz) == 0) continue;

        BlockID below = getBlock(nx, y - 1, nz);
        bool dropOpen = canFluidReplace(below, fluidId) ||
                        (below == fluidId && getMeta(nx, y - 1, nz) != 0);
        if (dropOpen) return depth;

        if (depth < 4) {
            best = std::min(best, calcFluidSlopeDistance(nx, y, nz, fluidId, fallMeta, depth + 1, opp[d]));
        }
    }
    return best;
}

void World::tickFluidCell(int x, int y, int z, BlockID fluidId) {
    if (y <= 1 || y >= CHUNK_H - 1) return;
    if (!isChunkGenerated(x + 1, z) || !isChunkGenerated(x - 1, z) ||
        !isChunkGenerated(x, z + 1) || !isChunkGenerated(x, z - 1)) {
        return;
    }

    static constexpr int dx[4] = {1, -1, 0, 0};
    static constexpr int dz[4] = {0, 0, 1, -1};
    static constexpr int opp[4] = {1, 0, 3, 2};

    const bool isWater = (fluidId == Blocks::Water);
    const BlockID otherFluid = isWater ? Blocks::Lava : Blocks::Water;
    const uint8_t fallMeta = isWater ? 8 : 15;
    const int delay = fluidDelayFor(fluidId);
    const int maxDist = fluidMaxDistFor(fluidId);
    const bool allowInfiniteSource = isWater;

    BlockID selfId = getBlock(x, y, z);
    uint8_t myMeta = (selfId == fluidId) ? getMeta(x, y, z) : 0;
    const bool isWaterloggedHost = isWater && (selfId != fluidId);
    const bool isSource = isWaterloggedHost || (myMeta == 0);

    auto supportsHorizontalSpread = [&](int cx, int cy, int cz) -> bool {
        if (cy <= 1) return true;
        BlockID bb = getBlock(cx, cy - 1, cz);
        if (bb == fluidId) return getMeta(cx, cy - 1, cz) == 0;
        if (isWater && bb != Blocks::Air && isMetaWaterlogged(getMeta(cx, cy - 1, cz))) return true;
        return blocks_->get(bb).solid || (!canFluidReplace(bb, fluidId) && bb != otherFluid);
    };

    // 1. Recompute own fluid level when non-source
    if (!isSource) {
        bool aboveSame = isWater ? isWaterAt(x, y + 1, z) : (getBlock(x, y + 1, z) == fluidId);
        int sourceCount = 0;
        int minDist = 99;

        for (int d = 0; d < 4; ++d) {
            int nx = x + dx[d], nz = z + dz[d];
            BlockID nb = getBlock(nx, y, nz);
            if (isWater && nb != Blocks::Air && nb != Blocks::Lava && isMetaWaterlogged(getMeta(nx, y, nz))) {
                ++sourceCount;
                minDist = 0;
                continue;
            }
            if (nb != fluidId) continue;
            uint8_t nm = getMeta(nx, y, nz);
            if (nm == 0) {
                ++sourceCount;
                minDist = 0;
            } else if (nm == fallMeta) {
                if (supportsHorizontalSpread(nx, y, nz)) {
                    minDist = 0;
                }
            } else if (nm <= maxDist) {
                minDist = std::min(minDist, static_cast<int>(nm));
            }
        }

        uint8_t newMeta = myMeta;
        if (allowInfiniteSource && sourceCount >= 2 && supportsHorizontalSpread(x, y, z)) {
            newMeta = 0;
        } else if (aboveSame) {
            newMeta = fallMeta;
        } else if (minDist < maxDist) {
            newMeta = static_cast<uint8_t>(minDist + 1);
        } else {
            setBlockRaw(x, y, z, Blocks::Air, 0, true);
            scheduleFluidAround(x, y, z);
            return;
        }

        if (newMeta != myMeta) {
            setBlockRaw(x, y, z, fluidId, newMeta, true);
            myMeta = newMeta;
            scheduleFluidAround(x, y, z);
        }
    }

    // 2. Flow vertically downward first
    BlockID below = getBlock(x, y - 1, z);
    if (below == otherFluid) {
        BlockID rock = isWater
            ? ((getMeta(x, y - 1, z) == 0) ? Blocks::Obsidian : Blocks::Stone)
            : Blocks::Stone;
        setBlockRaw(x, y - 1, z, rock, 0, true);
        if (sound_) sound_->playEvent("block.lava.extinguish", glm::vec3(x, y - 1, z) + 0.5f, true, 0.7f, 1.0f);
        return;
    }

    bool fellOrFalling = false;
    if (canFluidReplace(below, fluidId)) {
        setBlockRaw(x, y - 1, z, fluidId, fallMeta, true);
        scheduleFluidTick(x, y - 1, z, delay);
        fellOrFalling = true;
    } else if (below == fluidId && getMeta(x, y - 1, z) != 0) {
        if (getMeta(x, y - 1, z) != fallMeta) {
            setBlockRaw(x, y - 1, z, fluidId, fallMeta, true);
            scheduleFluidTick(x, y - 1, z, delay);
        }
        fellOrFalling = true;
    }

    if (fellOrFalling) {
        return;
    }

    // 3. Flow horizontally onto supported ground (or source surface), seeking slopes <= 4 blocks
    int nextDist = (myMeta == 0 || myMeta == fallMeta) ? 1 : (static_cast<int>(myMeta) + 1);
    if (nextDist > maxDist) return;

    int slopeDist[4] = {99, 99, 99, 99};
    int minSlope = 99;
    for (int d = 0; d < 4; ++d) {
        int nx = x + dx[d], nz = z + dz[d];
        BlockID nb = getBlock(nx, y, nz);
        if (nb == otherFluid) {
            BlockID rock = (isWater && getMeta(nx, y, nz) == 0) ? Blocks::Obsidian : Blocks::Cobblestone;
            setBlockRaw(nx, y, nz, rock, 0, true);
            if (sound_) sound_->playEvent("block.lava.extinguish", glm::vec3(nx, y, nz) + 0.5f, true, 0.7f, 1.0f);
            continue;
        }
        bool openForFlow = canFluidReplace(nb, fluidId) ||
                           (nb == fluidId && getMeta(nx, y, nz) != 0 && getMeta(nx, y, nz) != fallMeta);
        if (!openForFlow) continue;

        BlockID nBelow = getBlock(nx, y - 1, nz);
        bool immDrop = canFluidReplace(nBelow, fluidId) || (nBelow == fluidId && getMeta(nx, y - 1, nz) != 0);
        slopeDist[d] = immDrop ? 1 : calcFluidSlopeDistance(nx, y, nz, fluidId, fallMeta, 2, opp[d]);
        minSlope = std::min(minSlope, slopeDist[d]);
    }

    if (minSlope >= 99) return;
    for (int d = 0; d < 4; ++d) {
        if (slopeDist[d] != minSlope) continue;
        int nx = x + dx[d], nz = z + dz[d];
        BlockID nb = getBlock(nx, y, nz);
        if (canFluidReplace(nb, fluidId)) {
            setBlockRaw(nx, y, nz, fluidId, static_cast<uint8_t>(nextDist), true);
            scheduleFluidTick(nx, y, nz, delay);
        } else if (nb == fluidId) {
            uint8_t nm = getMeta(nx, y, nz);
            if (nm != 0 && nm != fallMeta && static_cast<int>(nm) > nextDist) {
                setBlockRaw(nx, y, nz, fluidId, static_cast<uint8_t>(nextDist), true);
                scheduleFluidTick(nx, y, nz, delay);
            }
        }
    }
}

glm::vec2 World::getFluidFlow(int wx, int wy, int wz) const {
    BlockID fluidId = getBlock(wx, wy, wz);
    if (fluidId != Blocks::Water && fluidId != Blocks::Lava) return glm::vec2(0.0f);
    static constexpr int dx[4] = {1, -1, 0, 0};
    static constexpr int dz[4] = {0, 0, 1, -1};
    const uint8_t fallMeta = (fluidId == Blocks::Water) ? 8 : 15;
    const int maxDist = fluidMaxDistFor(fluidId);

    auto ownLevel = [&](int x, int y, int z) -> float {
        if (getBlock(x, y, z) != fluidId) return 0.0f;
        uint8_t m = getMeta(x, y, z);
        if (m == 0 || m == fallMeta || getBlock(x, y + 1, z) == fluidId) return 8.0f;
        float step = 7.2f / static_cast<float>(std::max(1, maxDist));
        return std::max(0.6f, 8.0f - static_cast<float>(std::min<int>(m, maxDist)) * step);
    };

    float myL = ownLevel(wx, wy, wz);
    float fx = 0.0f, fz = 0.0f;
    for (int d = 0; d < 4; ++d) {
        int nx = wx + dx[d], nz = wz + dz[d];
        BlockID nb = getBlock(nx, wy, nz);
        if (nb == fluidId) {
            float nl = ownLevel(nx, wy, nz);
            float diff = myL - nl;
            fx += static_cast<float>(dx[d]) * diff;
            fz += static_cast<float>(dz[d]) * diff;
        } else if (!blocks_->get(nb).solid) {
            if (getBlock(nx, wy - 1, nz) == fluidId) {
                fx += static_cast<float>(dx[d]) * (myL + 8.0f);
                fz += static_cast<float>(dz[d]) * (myL + 8.0f);
            } else if (wy > 1 && !blocks_->get(getBlock(nx, wy - 1, nz)).solid) {
                fx += static_cast<float>(dx[d]) * myL;
                fz += static_cast<float>(dz[d]) * myL;
            }
        }
    }
    float len = std::hypot(fx, fz);
    if (len < 1e-4f) return glm::vec2(0.0f);
    return glm::vec2(fx / len, fz / len);
}

void World::setBlock(int wx, int wy, int wz, BlockID id, uint8_t meta, bool markModified) {
    if (wy <= 0 || wy >= CHUNK_H) return;
    setBlockRaw(wx, wy, wz, id, meta, markModified);

    pendingGravityChecks_.push_back({wx, wy, wz});
    pendingGravityChecks_.push_back({wx, wy + 1, wz});
    scheduleFluidAround(wx, wy, wz);
}

void World::explode(const glm::vec3& center, float radius) {
    int r = static_cast<int>(std::ceil(radius));
    int cx = static_cast<int>(std::floor(center.x));
    int cy = static_cast<int>(std::floor(center.y));
    int cz = static_cast<int>(std::floor(center.z));

    {
        std::unique_lock<std::shared_mutex> lock(worldMutex_);
        std::unordered_map<ChunkCoord, Chunk*, ChunkCoordHash> touched;
        for (int dy = -r; dy <= r; ++dy) {
            for (int dz = -r; dz <= r; ++dz) {
                for (int dx = -r; dx <= r; ++dx) {
                    int wy = cy + dy;
                    if (wy <= 0 || wy >= CHUNK_H) continue;
                    float d2 = static_cast<float>(dx * dx + dy * dy + dz * dz);
                    if (d2 > radius * radius) continue;

                    int wx = cx + dx, wz = cz + dz;
                    ChunkCoord cc = worldToChunk(wx, wz);
                    Chunk* c = findChunkUnlocked(cc);
                    if (!c || c->state.load() < ChunkState::Generated) continue;

                    int lx = floorMod16(wx), lz = floorMod16(wz);
                    BlockID bid = c->getBlock(lx, wy, lz);
                    if (bid == Blocks::Air || blocks_->get(bid).hardness < 0.0f || blocks_->get(bid).resistance > 500.0f) continue;

                    c->setBlock(lx, wy, lz, Blocks::Air, 0);
                    c->modifiedByPlayer.store(true);
                    touched[cc] = c;
                    markNeighborsDirtyUnlocked(cc, lx, lz);
                }
            }
        }
        for (auto& [tcc, c] : touched) {
            c->recomputeLocalLighting(*blocks_);
            c->borderLightDone.store(false);
            c->meshDirty.store(true);
            for (int d = 0; d < 4; ++d) {
                static constexpr int ox[4] = {1, -1, 0, 0};
                static constexpr int oz[4] = {0, 0, 1, -1};
                if (Chunk* nc = findChunkUnlocked({tcc.x + ox[d], tcc.z + oz[d]})) {
                    nc->borderLightDone.store(false);
                    nc->meshDirty.store(true);
                }
            }
        }
    }

    // Trigger fluid checks along crater boundary
    for (int dy = -r - 1; dy <= r + 1; ++dy) {
        for (int dz = -r - 1; dz <= r + 1; ++dz) {
            for (int dx = -r - 1; dx <= r + 1; ++dx) {
                int wy = cy + dy;
                if (wy <= 0 || wy >= CHUNK_H) continue;
                float d2 = static_cast<float>(dx * dx + dy * dy + dz * dz);
                if (d2 >= (radius - 1.5f) * (radius - 1.5f) && d2 <= (radius + 1.5f) * (radius + 1.5f)) {
                    BlockID nb = getBlock(cx + dx, wy, cz + dz);
                    if (nb == Blocks::Water || nb == Blocks::Lava) {
                        scheduleFluidTick(cx + dx, wy, cz + dz, fluidDelayFor(nb));
                    }
                }
            }
        }
    }

    if (sound_) {
        sound_->playEvent("entity.generic.explode", center, true, 1.2f, 1.0f, SoundCategory::SFX);
    }
}

std::vector<PendingFallingBlock> World::popPendingFallingBlocks() {
    std::vector<PendingFallingBlock> out;
    out.swap(pendingFallingBlocks_);
    return out;
}

uint8_t World::getBlockConnectMask(int wx, int wy, int wz, BlockShapeKind selfKind) const {
    if (!blocks_) return 0;
    uint8_t mask = 0;
    if (blocks_->canConnect(getBlock(wx, wy, wz - 1), selfKind)) mask |= 1;
    if (blocks_->canConnect(getBlock(wx, wy, wz + 1), selfKind)) mask |= 2;
    if (blocks_->canConnect(getBlock(wx - 1, wy, wz), selfKind)) mask |= 4;
    if (blocks_->canConnect(getBlock(wx + 1, wy, wz), selfKind)) mask |= 8;
    return mask;
}

void World::gatherCollisionAABBs(const AABB& queryBox, std::vector<AABB>& out) const {
    out.clear();
    if (!blocks_) return;
    int x0 = static_cast<int>(std::floor(queryBox.min.x)) - 1;
    int x1 = static_cast<int>(std::floor(queryBox.max.x)) + 1;
    int y0 = std::max(0, static_cast<int>(std::floor(queryBox.min.y)) - 1);
    int y1 = std::min(CHUNK_H - 1, static_cast<int>(std::floor(queryBox.max.y)) + 1);
    int z0 = static_cast<int>(std::floor(queryBox.min.z)) - 1;
    int z1 = static_cast<int>(std::floor(queryBox.max.z)) + 1;

    for (int y = y0; y <= y1; ++y) {
        for (int z = z0; z <= z1; ++z) {
            for (int x = x0; x <= x1; ++x) {
                BlockID bid = getBlock(x, y, z);
                if (bid == Blocks::Air) continue;
                const BlockDef& def = blocks_->get(bid);
                if (!def.solid) continue;
                uint8_t meta = getMeta(x, y, z);
                uint8_t mask = 0;
                if (def.shapeKind == BlockShapeKind::Fence || def.shapeKind == BlockShapeKind::Wall || def.shapeKind == BlockShapeKind::Pane) {
                    mask = getBlockConnectMask(x, y, z, def.shapeKind);
                }
                blocks_->appendCollisionBoxes(bid, meta, {x, y, z}, mask, out);
            }
        }
    }
}

void World::moveBoxWithCollision(glm::vec3& pos, glm::vec3& vel, float halfW, float height, float maxUpStep,
                                 bool sneakEdgeGuard, bool& onGround, bool& horizCollided, float dt) const {
    constexpr float EPS = 1e-4f;
    AABB box(pos - glm::vec3(halfW, 0.0f, halfW), pos + glm::vec3(halfW, height, halfW));
    glm::vec3 d = vel * dt;

    auto clipAxis = [&](const AABB& cur, float delta, int ax, const std::vector<AABB>& cols) -> float {
        if (std::abs(delta) < 1e-7f) return delta;
        int ax1 = (ax + 1) % 3;
        int ax2 = (ax + 2) % 3;
        float res = delta;
        for (const AABB& c : cols) {
            if (c.max[ax1] <= cur.min[ax1] + EPS || c.min[ax1] >= cur.max[ax1] - EPS) continue;
            if (c.max[ax2] <= cur.min[ax2] + EPS || c.min[ax2] >= cur.max[ax2] - EPS) continue;
            if (delta > 0.0f && c.min[ax] >= cur.max[ax] - EPS) {
                float gap = c.min[ax] - cur.max[ax];
                if (gap < res) res = std::max(0.0f, gap);
            } else if (delta < 0.0f && c.max[ax] <= cur.min[ax] + EPS) {
                float gap = c.max[ax] - cur.min[ax];
                if (gap > res) res = std::min(0.0f, gap);
            }
        }
        return res;
    };

    std::vector<AABB> aabbs;
    AABB query(
        box.min - glm::vec3(std::abs(d.x) + 0.25f, std::abs(d.y) + 0.75f, std::abs(d.z) + 0.25f),
        box.max + glm::vec3(std::abs(d.x) + 0.25f, std::abs(d.y) + maxUpStep + 0.25f, std::abs(d.z) + 0.25f)
    );
    gatherCollisionAABBs(query, aabbs);

    if (sneakEdgeGuard && onGround) {
        auto hasSupport = [&](const AABB& testBox) -> bool {
            for (const AABB& c : aabbs) {
                if (testBox.intersects(c)) return true;
            }
            return false;
        };
        if (!hasSupport(box.offset({d.x, -0.601f, 0.0f}))) { d.x = 0.0f; vel.x = 0.0f; }
        if (!hasSupport(box.offset({0.0f, -0.601f, d.z}))) { d.z = 0.0f; vel.z = 0.0f; }
        if ((d.x != 0.0f || d.z != 0.0f) && !hasSupport(box.offset({d.x, -0.601f, d.z}))) {
            d.x = 0.0f; d.z = 0.0f; vel.x = 0.0f; vel.z = 0.0f;
        }
    }

    // 1. Y axis
    bool prevGround = onGround;
    float dy = clipAxis(box, d.y, 1, aabbs);
    pos.y += dy;
    box = box.offset({0.0f, dy, 0.0f});
    bool hitY = std::abs(dy - d.y) > 1e-5f;
    onGround = (d.y < 0.0f && hitY);
    if (hitY) vel.y = 0.0f;

    // 2. X & Z axes
    auto resolveXZ = [&](const AABB& b, float reqX, float reqZ, float& outX, float& outZ) {
        if (std::abs(reqZ) > std::abs(reqX)) {
            outZ = clipAxis(b, reqZ, 2, aabbs);
            outX = clipAxis(b.offset({0.0f, 0.0f, outZ}), reqX, 0, aabbs);
        } else {
            outX = clipAxis(b, reqX, 0, aabbs);
            outZ = clipAxis(b.offset({outX, 0.0f, 0.0f}), reqZ, 2, aabbs);
        }
    };

    float cdx = 0.0f, cdz = 0.0f;
    resolveXZ(box, d.x, d.z, cdx, cdz);
    horizCollided = (std::abs(cdx - d.x) > 1e-5f || std::abs(cdz - d.z) > 1e-5f);

    // 3. Mojang 3-step smooth step-up (maxUpStep = 0.60m)
    if ((onGround || prevGround) && maxUpStep > 0.0f && horizCollided) {
        float up = clipAxis(box, maxUpStep, 1, aabbs);
        if (up > 0.01f) {
            AABB stepped = box.offset({0.0f, up, 0.0f});
            float sdx = 0.0f, sdz = 0.0f;
            resolveXZ(stepped, d.x, d.z, sdx, sdz);
            if (sdx * sdx + sdz * sdz > cdx * cdx + cdz * cdz + 1e-6f) {
                stepped = stepped.offset({sdx, 0.0f, sdz});
                float down = clipAxis(stepped, -up, 1, aabbs);
                pos += glm::vec3(sdx, up + down, sdz);
                onGround = true;
                if (std::abs(sdx - d.x) > 1e-5f) vel.x = 0.0f;
                if (std::abs(sdz - d.z) > 1e-5f) vel.z = 0.0f;
                return;
            }
        }
    }

    pos.x += cdx;
    pos.z += cdz;
    if (std::abs(cdx - d.x) > 1e-5f) vel.x = 0.0f;
    if (std::abs(cdz - d.z) > 1e-5f) vel.z = 0.0f;
}

void World::getBlockOutlineBoxes(int wx, int wy, int wz, std::vector<AABB>& out) const {
    out.clear();
    if (!blocks_) return;
    BlockID bid = getBlock(wx, wy, wz);
    if (bid == Blocks::Air) return;
    const BlockDef& def = blocks_->get(bid);
    uint8_t meta = getMeta(wx, wy, wz);
    uint8_t mask = 0;
    if (def.shapeKind == BlockShapeKind::Fence || def.shapeKind == BlockShapeKind::Wall || def.shapeKind == BlockShapeKind::Pane) {
        mask = getBlockConnectMask(wx, wy, wz, def.shapeKind);
    }
    blocks_->appendOutlineBoxes(bid, meta, {wx, wy, wz}, mask, out);
}

uint8_t World::computeStairShapeAt(int wx, int wy, int wz) const {
    if (!blocks_) return 0;
    BlockID bid = getBlock(wx, wy, wz);
    if (blocks_->get(bid).shapeKind != BlockShapeKind::Stairs) return 0;
    uint8_t meta = getMeta(wx, wy, wz);
    uint8_t half = meta & 0x04;
    uint8_t dir = meta & 0x03;
    static constexpr int kDX[4] = {0, 0, -1, 1};
    static constexpr int kDZ[4] = {-1, 1, 0, 0};
    static constexpr int kOpp[4] = {1, 0, 3, 2};
    static constexpr int kCCW[4] = {2, 3, 1, 0};
    static constexpr int kCW[4] = {3, 2, 0, 1};
    auto matchStair = [&](int sx, int sy, int sz, uint8_t& outDir) -> bool {
        BlockID nb = getBlock(sx, sy, sz);
        if (blocks_->get(nb).shapeKind != BlockShapeKind::Stairs) return false;
        uint8_t nm = getMeta(sx, sy, sz);
        if ((nm & 0x04) != half) return false;
        outDir = nm & 0x03;
        return true;
    };
    uint8_t nd = 0;
    if (matchStair(wx + kDX[dir], wy, wz + kDZ[dir], nd) && nd != dir && nd != kOpp[dir]) {
        uint8_t sideDir = 0;
        if (nd == kCCW[dir] && (!matchStair(wx + kDX[kCW[dir]], wy, wz + kDZ[kCW[dir]], sideDir) || sideDir != dir)) return 1;
        if (nd == kCW[dir] && (!matchStair(wx + kDX[kCCW[dir]], wy, wz + kDZ[kCCW[dir]], sideDir) || sideDir != dir)) return 2;
    }
    if (matchStair(wx - kDX[dir], wy, wz - kDZ[dir], nd) && nd != dir && nd != kOpp[dir]) {
        uint8_t sideDir = 0;
        if (nd == kCCW[dir] && (!matchStair(wx + kDX[kCW[dir]], wy, wz + kDZ[kCW[dir]], sideDir) || sideDir != dir)) return 3;
        if (nd == kCW[dir] && (!matchStair(wx + kDX[kCCW[dir]], wy, wz + kDZ[kCCW[dir]], sideDir) || sideDir != dir)) return 4;
    }
    return 0;
}

RaycastHit World::raycast(const glm::vec3& origin, const glm::vec3& dir, float maxDist, bool hitFluids) const {
    RaycastHit res;
    float dlen = glm::length(dir);
    if (dlen < 1e-6f) return res;
    glm::vec3 rd = dir / dlen;

    int x = static_cast<int>(std::floor(origin.x));
    int y = static_cast<int>(std::floor(origin.y));
    int z = static_cast<int>(std::floor(origin.z));

    int stepX = (rd.x > 0) ? 1 : -1;
    int stepY = (rd.y > 0) ? 1 : -1;
    int stepZ = (rd.z > 0) ? 1 : -1;

    auto boundDist = [](float orig, float d, int step) -> float {
        if (std::abs(d) < 1e-7f) return 1e30f;
        float nextB = (step > 0) ? (std::floor(orig) + 1.0f) : std::floor(orig);
        return (nextB - orig) / d;
    };

    float tMaxX = boundDist(origin.x, rd.x, stepX);
    float tMaxY = boundDist(origin.y, rd.y, stepY);
    float tMaxZ = boundDist(origin.z, rd.z, stepZ);

    float tDeltaX = (std::abs(rd.x) < 1e-7f) ? 1e30f : std::abs(1.0f / rd.x);
    float tDeltaY = (std::abs(rd.y) < 1e-7f) ? 1e30f : std::abs(1.0f / rd.y);
    float tDeltaZ = (std::abs(rd.z) < 1e-7f) ? 1e30f : std::abs(1.0f / rd.z);

    glm::ivec3 hitNormal(0);
    float dist = 0.0f;
    std::vector<AABB> boxes;

    while (dist <= maxDist) {
        BlockID bid = getBlock(x, y, z);
        bool isFluid = (bid == Blocks::Water || bid == Blocks::Lava);
        if (bid != Blocks::Air && (hitFluids || !isFluid) &&
            bid != Blocks::NetherPortal && bid != Blocks::EndPortal) {
            uint8_t meta = getMeta(x, y, z);
            if (isFluid || !blocks_ || blocks_->get(bid).shapeKind == BlockShapeKind::FullCube) {
                res.hit = true;
                res.blockPos = {x, y, z};
                res.normal = hitNormal;
                res.placePos = res.blockPos + hitNormal;
                res.hitPoint = origin + rd * dist;
                res.blockId = bid;
                res.hitMeta = meta;
                res.distance = dist;
                return res;
            }
            getBlockOutlineBoxes(x, y, z, boxes);
            float bestSubT = maxDist + 1.0f;
            glm::ivec3 bestNorm = hitNormal;
            for (const AABB& b : boxes) {
                float tmin = 0.0f;
                float tmax = maxDist;
                glm::ivec3 subN = hitNormal;
                bool ok = true;
                for (int ax = 0; ax < 3; ++ax) {
                    if (std::abs(rd[ax]) < 1e-7f) {
                        if (origin[ax] < b.min[ax] || origin[ax] > b.max[ax]) { ok = false; break; }
                    } else {
                        float ood = 1.0f / rd[ax];
                        float t1 = (b.min[ax] - origin[ax]) * ood;
                        float t2 = (b.max[ax] - origin[ax]) * ood;
                        int s = -1;
                        if (t1 > t2) { std::swap(t1, t2); s = 1; }
                        if (t1 > tmin) {
                            tmin = t1;
                            subN = glm::ivec3(0);
                            subN[ax] = s;
                        }
                        tmax = std::min(tmax, t2);
                        if (tmin > tmax) { ok = false; break; }
                    }
                }
                if (ok && tmin >= 0.0f && tmin < bestSubT) {
                    bestSubT = tmin;
                    bestNorm = subN;
                }
            }
            if (bestSubT <= maxDist) {
                res.hit = true;
                res.blockPos = {x, y, z};
                res.normal = bestNorm;
                res.placePos = res.blockPos + bestNorm;
                res.hitPoint = origin + rd * bestSubT;
                res.blockId = bid;
                res.hitMeta = meta;
                res.distance = bestSubT;
                return res;
            }
        }

        if (tMaxX < tMaxY && tMaxX < tMaxZ) {
            x += stepX;
            dist = tMaxX;
            tMaxX += tDeltaX;
            hitNormal = {-stepX, 0, 0};
        } else if (tMaxY < tMaxZ) {
            y += stepY;
            dist = tMaxY;
            tMaxY += tDeltaY;
            hitNormal = {0, -stepY, 0};
        } else {
            z += stepZ;
            dist = tMaxZ;
            tMaxZ += tDeltaZ;
            hitNormal = {0, 0, -stepZ};
        }
    }

    return res;
}

int World::getTopSolidY(int wx, int wz) const {
    Chunk* c = nullptr;
    {
        std::shared_lock<std::shared_mutex> lock(worldMutex_);
        c = findChunkUnlocked(worldToChunk(wx, wz));
        if (c && c->state.load() >= ChunkState::Generated) {
            int lx = floorMod16(wx), lz = floorMod16(wz);
            for (int y = CHUNK_H - 1; y >= 1; --y) {
                BlockID b = c->getBlock(lx, y, lz);
                if (b != Blocks::Air && blocks_->get(b).solid) return y;
            }
        }
    }
    return worldGen_.sampleSurfaceHeight(wx, wz);
}

static bool isCanopyOrTrunkBlock(const BlockRegistry& reg, BlockID b) {
    if (b == Blocks::Air) return false;
    std::string_view nm = reg.get(b).name;
    return nm.ends_with("_leaves") || nm.ends_with("_log") || nm.ends_with("_stem");
}

glm::vec3 World::findSafeSpawn() {
    if (worldGen_.worldType() == WorldType::Flat) {
        ensureChunkSync({0, 0});
        return glm::vec3(0.5f, 4.0f, 0.5f);
    }
    if (worldGen_.worldType() == WorldType::Debug) {
        ensureChunkSync({0, 0});
        return glm::vec3(0.5f, 71.2f, 0.5f);
    }
    int spawnWX = 0, spawnWZ = 0;
    bool found = false;
    for (int r = 0; r <= 512 && !found; r += 8) {
        for (int a = 0; a < 8; ++a) {
            int wx = (a == 0 || a == 4 || a == 5) ? r : ((a == 1 || a == 6 || a == 7) ? -r : 0);
            int wz = (a == 2 || a == 4 || a == 6) ? r : ((a == 3 || a == 5 || a == 7) ? -r : 0);
            BiomeID b = BiomeID::Plains;
            int sy = worldGen_.sampleSurfaceHeight(wx, wz, &b);
            if (b != BiomeID::Ocean && b != BiomeID::DeepOcean && b != BiomeID::FrozenOcean &&
                b != BiomeID::River && b != BiomeID::Swamp && b != BiomeID::SnowyPeaks &&
                b != BiomeID::StonyPeaks && sy > SEA_LEVEL + 1 && sy < 112) {
                spawnWX = wx;
                spawnWZ = wz;
                found = true;
                break;
            }
        }
    }

    ChunkCoord sc = worldToChunk(spawnWX, spawnWZ);
    {
        std::unique_lock<std::shared_mutex> lock(worldMutex_);
        if (chunks_.find(sc) == chunks_.end()) {
            auto ch = std::make_unique<Chunk>(sc);
            worldGen_.generateChunk(*ch, *blocks_);
            chunks_.emplace(sc, std::move(ch));
        }
    }

    int topY = getTopSolidY(spawnWX, spawnWZ);
    if (isCanopyOrTrunkBlock(*blocks_, getBlock(spawnWX, topY, spawnWZ))) {
        // Look nearby for an open earth/grass clearing so the player spawns on the ground, not atop a tree canopy
        for (int rad = 1; rad <= 7; ++rad) {
            bool foundClear = false;
            for (int dz = -rad; dz <= rad && !foundClear; ++dz) {
                for (int dx = -rad; dx <= rad && !foundClear; ++dx) {
                    if (std::abs(dx) != rad && std::abs(dz) != rad) continue;
                    int cx = spawnWX + dx, cz = spawnWZ + dz;
                    ensureChunkGenerated(cx, cz);
                    int cy = getTopSolidY(cx, cz);
                    if (cy >= SEA_LEVEL + 1 && !isCanopyOrTrunkBlock(*blocks_, getBlock(cx, cy, cz))) {
                        spawnWX = cx;
                        spawnWZ = cz;
                        topY = cy;
                        foundClear = true;
                    }
                }
            }
            if (foundClear) break;
        }
        // If still under dense Dark Forest / Jungle canopy, place player safely beneath leaves on actual ground
        if (isCanopyOrTrunkBlock(*blocks_, getBlock(spawnWX, topY, spawnWZ))) {
            for (int y = std::min(topY - 1, CHUNK_H - 3); y >= SEA_LEVEL; --y) {
                BlockID bHere = getBlock(spawnWX, y, spawnWZ);
                if (blocks_->get(bHere).solid && !isCanopyOrTrunkBlock(*blocks_, bHere) &&
                    !blocks_->get(getBlock(spawnWX, y + 1, spawnWZ)).solid &&
                    !blocks_->get(getBlock(spawnWX, y + 2, spawnWZ)).solid) {
                    topY = y;
                    break;
                }
            }
        }
    }
    return glm::vec3(spawnWX + 0.5f, static_cast<float>(std::max(topY, SEA_LEVEL)) + 1.2f, spawnWZ + 0.5f);
}

float World::getDaylightFactor() const {
    // 0 = sunrise (6am), 6000 = noon, 12000 = sunset, 18000 = midnight
    float angle = (static_cast<float>(worldTime_) / 24000.0f) * 6.2831853f;
    float sunHeight = std::sin(angle);
    float raw = std::clamp(sunHeight * 1.45f + 0.35f, 0.0f, 1.0f);
    float weatherDim = raining_ ? (thundering_ ? 0.62f : 0.78f) : 1.0f;
    return std::max(0.11f, raw * weatherDim);
}

std::filesystem::path World::chunkDir() const {
    auto base = PathUtils::getSavesDir() / worldFolder_;
    if (dimension_ == DimensionID::Nether) return base / "dim_nether" / "chunks";
    if (dimension_ == DimensionID::End) return base / "dim_end" / "chunks";
    return base / "chunks";
}

void World::ensureChunkSync(ChunkCoord cc) {
    std::unique_lock<std::shared_mutex> lock(worldMutex_);
    Chunk* c = findChunkUnlocked(cc);
    if (!c) {
        auto ch = std::make_unique<Chunk>(cc);
        c = ch.get();
        if (!loadChunkFromDisk(*c)) {
            worldGen_.generateChunk(*c, *blocks_, dimension_);
        } else {
            c->recomputeLocalLighting(*blocks_);
            c->state.store(ChunkState::Generated);
            c->meshDirty.store(true);
        }
        chunks_.emplace(cc, std::move(ch));
    } else if (c->state.load() < ChunkState::Generated) {
        if (!loadChunkFromDisk(*c)) {
            worldGen_.generateChunk(*c, *blocks_, dimension_);
        } else {
            c->recomputeLocalLighting(*blocks_);
            c->state.store(ChunkState::Generated);
            c->meshDirty.store(true);
        }
    }
}

void World::switchDimension(DimensionID dim) {
    if (dimension_ == dim) return;
    if (!workers_.empty()) {
        stopWorkers_.store(true);
        queueCv_.notify_all();
        for (auto& t : workers_) {
            if (t.joinable()) t.join();
        }
        workers_.clear();
    }
    saveModifiedChunks();
    {
        std::lock_guard<std::mutex> ql(queueMutex_);
        jobQueue_.clear();
    }
    {
        std::unique_lock<std::shared_mutex> wl(worldMutex_);
        chunks_.clear();
    }
    pendingGravityChecks_.clear();
    pendingFallingBlocks_.clear();
    fluidQueue_ = {};
    queuedFluidSet_.clear();
    lastUpdateCenter_ = {999999, 999999};
    lastRenderDistance_ = -1;
    dimension_ = dim;
    worldGen_.setDimension(dim);

    stopWorkers_.store(false);
    unsigned int hc = std::thread::hardware_concurrency();
    int numWorkers = std::clamp(static_cast<int>(hc) - 1, 2, 4);
    for (int i = 0; i < numWorkers; ++i) {
        workers_.emplace_back(&World::workerLoop, this);
    }
    Logger::info("Switched dimension to: " + std::string(dimensionName(dim)));
}

bool World::tryIgniteNetherPortal(const glm::ivec3& firePos) {
    auto isFrameOk = [&](BlockID b) { return b == Blocks::Obsidian; };
    auto isInteriorOk = [&](BlockID b) {
        return b == Blocks::Air || b == Blocks::Fire || b == Blocks::NetherPortal;
    };

    for (int axis = 0; axis < 2; ++axis) {
        auto getAt = [&](int u, int y) {
            return (axis == 0) ? getBlock(u, y, firePos.z) : getBlock(firePos.x, y, u);
        };
        int u0 = (axis == 0) ? firePos.x : firePos.z;
        if (!isInteriorOk(getAt(u0, firePos.y))) continue;

        int minY = firePos.y, maxY = firePos.y;
        while (minY > 1 && firePos.y - minY <= 21 && isInteriorOk(getAt(u0, minY - 1))) --minY;
        while (maxY < CHUNK_H - 2 && maxY - firePos.y <= 21 && isInteriorOk(getAt(u0, maxY + 1))) ++maxY;
        int frameBot = minY - 1;
        int frameTop = maxY + 1;
        int height = frameTop - frameBot - 1;
        if (height < 3 || height > 21) continue;
        if (!isFrameOk(getAt(u0, frameBot)) || !isFrameOk(getAt(u0, frameTop))) continue;

        int minU = u0, maxU = u0;
        while (u0 - minU <= 21 && isInteriorOk(getAt(minU - 1, firePos.y))) --minU;
        while (maxU - u0 <= 21 && isInteriorOk(getAt(maxU + 1, firePos.y))) ++maxU;
        int frameL = minU - 1;
        int frameR = maxU + 1;
        int width = frameR - frameL - 1;
        if (width < 2 || width > 21) continue;

        bool valid = true;
        for (int u = frameL + 1; u <= frameR - 1 && valid; ++u) {
            if (!isFrameOk(getAt(u, frameBot)) || !isFrameOk(getAt(u, frameTop))) valid = false;
        }
        for (int y = frameBot + 1; y <= frameTop - 1 && valid; ++y) {
            if (!isFrameOk(getAt(frameL, y)) || !isFrameOk(getAt(frameR, y))) valid = false;
        }
        for (int y = frameBot + 1; y <= frameTop - 1 && valid; ++y) {
            for (int u = frameL + 1; u <= frameR - 1 && valid; ++u) {
                if (!isInteriorOk(getAt(u, y))) valid = false;
            }
        }
        if (!valid) continue;

        uint8_t meta = (axis == 0) ? 0 : 1;
        for (int y = frameBot + 1; y <= frameTop - 1; ++y) {
            for (int u = frameL + 1; u <= frameR - 1; ++u) {
                if (axis == 0) setBlock(u, y, firePos.z, Blocks::NetherPortal, meta);
                else setBlock(firePos.x, y, u, Blocks::NetherPortal, meta);
            }
        }
        if (sound_) {
            sound_->playEvent("block.portal.trigger", glm::vec3(firePos) + 0.5f, true, 1.0f, 1.0f, SoundCategory::SFX);
        }
        return true;
    }
    return false;
}

bool World::tryActivateEndPortal(const glm::ivec3& framePos) {
    int y = framePos.y;
    for (int cz = framePos.z - 2; cz <= framePos.z + 2; ++cz) {
        for (int cx = framePos.x - 2; cx <= framePos.x + 2; ++cx) {
            bool allFrames = true;
            for (int d = -1; d <= 1 && allFrames; ++d) {
                if (getBlock(cx + d, y, cz - 2) != Blocks::EndPortalFrame || getMeta(cx + d, y, cz - 2) != 1) allFrames = false;
                if (getBlock(cx + d, y, cz + 2) != Blocks::EndPortalFrame || getMeta(cx + d, y, cz + 2) != 1) allFrames = false;
                if (getBlock(cx - 2, y, cz + d) != Blocks::EndPortalFrame || getMeta(cx - 2, y, cz + d) != 1) allFrames = false;
                if (getBlock(cx + 2, y, cz + d) != Blocks::EndPortalFrame || getMeta(cx + 2, y, cz + d) != 1) allFrames = false;
            }
            if (!allFrames) continue;

            for (int dz = -1; dz <= 1; ++dz) {
                for (int dx = -1; dx <= 1; ++dx) {
                    setBlock(cx + dx, y, cz + dz, Blocks::EndPortal, 0);
                }
            }
            if (sound_) {
                sound_->playEvent("block.end_portal.spawn", glm::vec3(cx + 0.5f, y + 0.5f, cz + 0.5f),
                                  false, 1.0f, 1.0f, SoundCategory::SFX);
            }
            return true;
        }
    }
    return false;
}

glm::vec3 World::findOrBuildNetherPortalAt(const glm::vec3& targetPos) {
    int tx = static_cast<int>(std::floor(targetPos.x));
    int tz = static_cast<int>(std::floor(targetPos.z));
    ChunkCoord centerCC = worldToChunk(tx, tz);
    for (int dz = -1; dz <= 1; ++dz) {
        for (int dx = -1; dx <= 1; ++dx) {
            ensureChunkSync({centerCC.x + dx, centerCC.z + dz});
        }
    }

    int yMin = (dimension_ == DimensionID::Nether) ? 33 : 20;
    int yMax = (dimension_ == DimensionID::Nether) ? 116 : 130;
    float bestDist = 1e9f;
    glm::ivec3 foundPortal(-1);
    bool found = false;
    for (int dz = -14; dz <= 14; ++dz) {
        for (int dx = -14; dx <= 14; ++dx) {
            for (int y = yMin; y <= yMax; ++y) {
                if (getBlock(tx + dx, y, tz + dz) == Blocks::NetherPortal) {
                    float d = static_cast<float>(dx * dx + dz * dz);
                    if (d < bestDist && getBlock(tx + dx, y - 1, tz + dz) != Blocks::NetherPortal) {
                        bestDist = d;
                        foundPortal = {tx + dx, y, tz + dz};
                        found = true;
                    }
                }
            }
        }
    }
    if (found) {
        return glm::vec3(foundPortal.x + 0.5f, static_cast<float>(foundPortal.y) + 0.1f, foundPortal.z + 0.5f);
    }

    int py = (dimension_ == DimensionID::Nether) ? 54 : std::max(SEA_LEVEL + 1, getTopSolidY(tx, tz) + 1);
    if (dimension_ == DimensionID::Nether) {
        for (int y = 34; y <= 96; ++y) {
            BlockID fl = getBlock(tx, y - 1, tz);
            if (fl != Blocks::Air && fl != Blocks::Lava &&
                getBlock(tx, y, tz) == Blocks::Air && getBlock(tx, y + 1, tz) == Blocks::Air &&
                getBlock(tx, y + 2, tz) == Blocks::Air && getBlock(tx, y + 3, tz) == Blocks::Air) {
                py = y;
                break;
            }
        }
    }

    // Clear 6x5x5 pocket and lay obsidian safety floor around portal landing
    for (int dz = -2; dz <= 2; ++dz) {
        for (int dx = -2; dx <= 3; ++dx) {
            BlockID fl = getBlock(tx + dx, py - 1, tz + dz);
            if (fl == Blocks::Air || fl == Blocks::Lava || fl == Blocks::Water) {
                setBlock(tx + dx, py - 1, tz + dz, Blocks::Obsidian);
            }
            for (int dy = 0; dy <= 4; ++dy) {
                setBlock(tx + dx, py + dy, tz + dz, Blocks::Air);
            }
        }
    }
    // 4x5 Obsidian frame with 2x3 NetherPortal interior
    for (int dx = -1; dx <= 2; ++dx) {
        setBlock(tx + dx, py - 1, tz, Blocks::Obsidian);
        setBlock(tx + dx, py + 3, tz, Blocks::Obsidian);
    }
    for (int dy = 0; dy <= 2; ++dy) {
        setBlock(tx - 1, py + dy, tz, Blocks::Obsidian);
        setBlock(tx + 2, py + dy, tz, Blocks::Obsidian);
        setBlock(tx, py + dy, tz, Blocks::NetherPortal, 0);
        setBlock(tx + 1, py + dy, tz, Blocks::NetherPortal, 0);
    }
    return glm::vec3(tx + 1.0f, static_cast<float>(py) + 0.1f, tz + 1.4f);
}

glm::vec3 World::ensureEndArrivalPlatform() {
    for (int cz = -2; cz <= 2; ++cz) {
        for (int cx = 3; cx <= 7; ++cx) {
            ensureChunkSync({cx, cz});
        }
    }
    constexpr int px = 84, py = 58, pz = 0;
    for (int dz = -2; dz <= 2; ++dz) {
        for (int dx = -2; dx <= 2; ++dx) {
            setBlock(px + dx, py, pz + dz, Blocks::Obsidian);
            for (int dy = 1; dy <= 4; ++dy) {
                setBlock(px + dx, py + dy, pz + dz, Blocks::Air);
            }
        }
    }
    return glm::vec3(px + 0.5f, static_cast<float>(py + 1), pz + 0.5f);
}

void World::activateEndExitPortal() {
    ensureChunkSync({0, 0});
    ensureChunkSync({-1, 0});
    ensureChunkSync({0, -1});
    ensureChunkSync({-1, -1});
    for (int dz = -2; dz <= 2; ++dz) {
        for (int dx = -2; dx <= 2; ++dx) {
            int d2 = dx * dx + dz * dz;
            if (d2 >= 1 && d2 <= 5) {
                setBlock(dx, 65, dz, Blocks::EndPortal);
            }
        }
    }
    if (sound_) {
        sound_->playEvent("block.end_portal.spawn", glm::vec3(0.5f, 65.5f, 0.5f),
                          false, 1.0f, 1.0f, SoundCategory::SFX);
    }
}

void World::saveChunkToDisk(const Chunk& chunk) const {
    if (worldFolder_.empty()) return;
    auto dir = chunkDir();
    std::filesystem::create_directories(dir);
    auto file = dir / ("c_" + std::to_string(chunk.coord().x) + "_" + std::to_string(chunk.coord().z) + ".bin");

    std::ofstream out(file, std::ios::binary);
    if (!out) return;
    // Simple RLE on (blockId, meta) pairs
    uint32_t magic = 0x4D434331u; // "MCC1"
    out.write(reinterpret_cast<const char*>(&magic), 4);
    for (size_t i = 0; i < CHUNK_VOLUME;) {
        BlockID b = chunk.blocks_[i];
        uint8_t m = chunk.meta_[i];
        uint16_t run = 1;
        while (i + run < CHUNK_VOLUME && run < 65535 &&
               chunk.blocks_[i + run] == b && chunk.meta_[i + run] == m) {
            ++run;
        }
        out.write(reinterpret_cast<const char*>(&run), 2);
        out.write(reinterpret_cast<const char*>(&b), 2);
        out.write(reinterpret_cast<const char*>(&m), 1);
        i += run;
    }
}

bool World::loadChunkFromDisk(Chunk& chunk) const {
    if (worldFolder_.empty()) return false;
    auto file = chunkDir() /
                ("c_" + std::to_string(chunk.coord().x) + "_" + std::to_string(chunk.coord().z) + ".bin");
    if (std::filesystem::is_regular_file(file)) {
        std::ifstream in(file, std::ios::binary);
        if (in) {
            uint32_t magic = 0;
            in.read(reinterpret_cast<char*>(&magic), 4);
            if (magic == 0x4D434331u) {
                size_t idx = 0;
                while (idx < CHUNK_VOLUME && in.good()) {
                    uint16_t run = 0;
                    BlockID b = 0;
                    uint8_t m = 0;
                    in.read(reinterpret_cast<char*>(&run), 2);
                    in.read(reinterpret_cast<char*>(&b), 2);
                    in.read(reinterpret_cast<char*>(&m), 1);
                    if (!in || run == 0) break;
                    for (uint16_t k = 0; k < run && idx < CHUNK_VOLUME; ++k, ++idx) {
                        chunk.blocks_[idx] = b;
                        chunk.meta_[idx] = m;
                    }
                }
                int baseX = chunk.coord().x * CHUNK_W;
                int baseZ = chunk.coord().z * CHUNK_D;
                for (int z = 0; z < CHUNK_D; ++z) {
                    for (int x = 0; x < CHUNK_W; ++x) {
                        chunk.setBiome(x, z, worldGen_.sampleBiome(baseX + x, baseZ + z));
                    }
                }
                chunk.modifiedByPlayer.store(true);
                return idx == CHUNK_VOLUME;
            }
        }
    }

    auto applyImportedRaw = [&](const RawImportedChunk& raw) {
        if (!blocks_) return false;
        if (raw.isLegacy) {
            if (raw.legacyNumericIds.size() < CHUNK_VOLUME || raw.legacyDataNibbles.size() < CHUNK_VOLUME) return false;
            for (size_t i = 0; i < CHUNK_VOLUME; ++i) {
                auto [bid, meta] = NbtStructureLibrary::resolveLegacyBlock(
                    raw.legacyNumericIds[i], raw.legacyDataNibbles[i], *blocks_);
                chunk.blocks_[i] = bid;
                chunk.meta_[i] = meta;
            }
        } else {
            if (raw.blockPaletteIndices.size() < CHUNK_VOLUME || raw.palette.empty()) return false;
            std::vector<std::pair<BlockID, uint8_t>> resolved(raw.palette.size(), {Blocks::Air, 0});
            for (size_t pi = 0; pi < raw.palette.size(); ++pi) {
                NbtPaletteEntry pe;
                pe.blockName = raw.palette[pi].name;
                pe.props.reserve(raw.palette[pi].props.size());
                for (const auto& kv : raw.palette[pi].props) {
                    pe.props.push_back({kv.key, kv.val});
                }
                resolved[pi] = NbtStructureLibrary::resolveBlockState(pe, 0, *blocks_);
            }
            for (size_t i = 0; i < CHUNK_VOLUME; ++i) {
                uint16_t pIdx = raw.blockPaletteIndices[i];
                auto [bid, meta] = (pIdx < resolved.size()) ? resolved[pIdx] : std::pair<BlockID, uint8_t>{Blocks::Air, 0};
                chunk.blocks_[i] = bid;
                chunk.meta_[i] = meta;
            }
        }

        for (int z = 0; z < CHUNK_D; ++z) {
            for (int x = 0; x < CHUNK_W; ++x) {
                uint8_t bRaw = raw.biomes[z * CHUNK_W + x];
                BiomeID b = (bRaw < static_cast<uint8_t>(BiomeID::Count)) ? static_cast<BiomeID>(bRaw) : BiomeID::Plains;
                chunk.setBiome(x, z, b);
            }
        }

        if (!raw.chests.empty()) {
            std::lock_guard<std::mutex> lock(chestMutex_);
            for (const auto& chData : raw.chests) {
                ChestKey k{chData.x, chData.y, chData.z, chData.dim};
                if (chestInventories_.find(k) == chestInventories_.end()) {
                    std::array<ItemStack, 27> slots{};
                    for (const auto& it : chData.items) {
                        if (it.slot >= 0 && it.slot < 27 && !it.itemId.empty() && it.count > 0) {
                            slots[static_cast<size_t>(it.slot)] = {it.itemId, it.count};
                        }
                    }
                    chestInventories_.emplace(k, std::move(slots));
                }
            }
        }

        chunk.modifiedByPlayer.store(false);
        return true;
    };

    auto worldDir = PathUtils::getSavesDir() / worldFolder_;
    int dimInt = static_cast<int>(dimension_);

    // Try pre-decoded Bedrock chunk first
    auto bchkPath = worldDir / "bedrock_chunks" /
        ("d" + std::to_string(dimInt) + "_c_" + std::to_string(chunk.coord().x) + "_" + std::to_string(chunk.coord().z) + ".bchk");
    if (std::filesystem::is_regular_file(bchkPath)) {
        RawImportedChunk raw;
        if (ExternalWorldImporter::loadBedrockChunkFile(bchkPath, raw) && applyImportedRaw(raw)) {
            return true;
        }
    }

    // Try on-demand Java Anvil (.mca / .mcr) chunk
    RawImportedChunk jRaw;
    if (ExternalWorldImporter::loadJavaAnvilChunk(
            worldDir, dimInt, chunk.coord().x, chunk.coord().z, importYOffset_, worldGen_.seed(), jRaw) &&
        applyImportedRaw(jRaw)) {
        return true;
    }

    return false;
}

std::array<ItemStack, 27>& World::getOrOpenChest(const glm::ivec3& pos) {
    ChestKey k{pos.x, pos.y, pos.z, static_cast<int>(dimension_)};
    std::lock_guard<std::mutex> lock(chestMutex_);
    auto it = chestInventories_.find(k);
    if (it != chestInventories_.end()) {
        return it->second;
    }

    auto& slots = chestInventories_[k];
    uint32_t h = hash3D(pos.x, pos.y, pos.z, worldGen_.seed() ^ 0xC4E57ULL);
    // Automatically populate loot for natural/structure chests
    static constexpr const char* kLoot[] = {
        "bread", "apple", "iron_ingot", "gold_ingot", "torch",
        "oak_planks", "coal", "diamond", "emerald", "stick",
        "cooked_beef", "gunpowder", "redstone", "saddle"
    };
    int numItems = 3 + static_cast<int>(h % 4);
    for (int i = 0; i < numItems; ++i) {
        uint32_t sh = hash3D(pos.x + i * 7, pos.y, pos.z - i * 5, worldGen_.seed() ^ 0x1007ULL);
        int slotIdx = static_cast<int>((sh >> 4) % 27);
        const char* item = kLoot[(sh >> 10) % 13];
        int cnt = 1 + static_cast<int>((sh >> 16) % 4);
        if (std::string(item) == "diamond" || std::string(item) == "emerald") cnt = 1;
        slots[static_cast<size_t>(slotIdx)] = {item, cnt};
    }
    return slots;
}

void World::clearChestAt(const glm::ivec3& pos) {
    ChestKey k{pos.x, pos.y, pos.z, static_cast<int>(dimension_)};
    std::lock_guard<std::mutex> lock(chestMutex_);
    chestInventories_.erase(k);
}

void World::spawnBonusChest(const glm::ivec3& playerSpawn) {
    ensureChunkGenerated(playerSpawn.x - 6, playerSpawn.z - 6);
    ensureChunkGenerated(playerSpawn.x + 6, playerSpawn.z - 6);
    ensureChunkGenerated(playerSpawn.x - 6, playerSpawn.z + 6);
    ensureChunkGenerated(playerSpawn.x + 6, playerSpawn.z + 6);

    int bx = playerSpawn.x + 2;
    int bz = playerSpawn.z + 2;
    int by = getTopSolidY(bx, bz) + 1;
    bool placed = false;

    for (int maxDy : {2, 3, 6}) {
        for (int rad = 1; rad <= 5 && !placed; ++rad) {
            for (int dz = -rad; dz <= rad && !placed; ++dz) {
                for (int dx = -rad; dx <= rad && !placed; ++dx) {
                    if (dx == 0 && dz == 0) continue;
                    int cx = playerSpawn.x + dx;
                    int cz = playerSpawn.z + dz;
                    int sy = getTopSolidY(cx, cz);
                    BlockID topB = getBlock(cx, sy, cz);
                    if (isCanopyOrTrunkBlock(*blocks_, topB)) {
                        for (int y = std::min(sy - 1, playerSpawn.y + maxDy - 1); y >= SEA_LEVEL; --y) {
                            BlockID g = getBlock(cx, y, cz);
                            if (blocks_->get(g).solid && !isCanopyOrTrunkBlock(*blocks_, g) &&
                                !blocks_->get(getBlock(cx, y + 1, cz)).solid &&
                                getBlock(cx, y + 1, cz) != Blocks::Water) {
                                sy = y;
                                topB = g;
                                break;
                            }
                        }
                    }
                    if (sy >= SEA_LEVEL && !isCanopyOrTrunkBlock(*blocks_, topB) &&
                        std::abs((sy + 1) - playerSpawn.y) <= maxDy &&
                        !blocks_->get(getBlock(cx, sy + 1, cz)).solid &&
                        getBlock(cx, sy + 1, cz) != Blocks::Water) {
                        bx = cx;
                        by = sy + 1;
                        bz = cz;
                        placed = true;
                    }
                }
            }
        }
        if (placed) break;
    }

    if (!blocks_->get(getBlock(bx, by + 1, bz)).solid) {
        setBlock(bx, by + 1, bz, Blocks::Air, 0, true);
    }
    setBlock(bx, by, bz, Blocks::Chest, 0, true);
    static constexpr int tOff[4][2] = {{1,0},{-1,0},{0,1},{0,-1}};
    for (int i = 0; i < 4; ++i) {
        int tx = bx + tOff[i][0], tz = bz + tOff[i][1];
        BlockID tb = getBlock(tx, by, tz);
        if ((tb == Blocks::Air || !blocks_->get(tb).solid) && tb != Blocks::Water && blocks_->get(getBlock(tx, by - 1, tz)).solid) {
            setBlock(tx, by, tz, Blocks::Torch, 0, true);
        }
    }

    ChestKey k{bx, by, bz, static_cast<int>(dimension_)};
    std::lock_guard<std::mutex> lock(chestMutex_);
    auto& slots = chestInventories_[k];
    slots = {};
    slots[0]  = {"stone_pickaxe", 1};
    slots[1]  = {"wooden_axe", 1};
    slots[2]  = {"filled_map", 1};
    slots[4]  = {"apple", 5};
    slots[5]  = {"bread", 4};
    slots[9]  = {"oak_log", 6};
    slots[10] = {"oak_planks", 12};
    slots[11] = {"stick", 8};
    slots[13] = {"torch", 12};
    slots[18] = {"oak_sapling", 3};
}

void World::saveModifiedChunks() const {
    {
        std::shared_lock<std::shared_mutex> lock(worldMutex_);
        for (const auto& [_, ch] : chunks_) {
            if (ch && ch->modifiedByPlayer.load()) {
                saveChunkToDisk(*ch);
            }
        }
    }
    if (!worldFolder_.empty()) {
        std::lock_guard<std::mutex> lock(chestMutex_);
        if (!chestInventories_.empty()) {
            auto dir = PathUtils::getSavesDir() / worldFolder_;
            std::filesystem::create_directories(dir);
            nlohmann::json cj = nlohmann::json::array();
            for (const auto& [k, slots] : chestInventories_) {
                nlohmann::json items = nlohmann::json::array();
                for (int i = 0; i < 27; ++i) {
                    if (!slots[static_cast<size_t>(i)].empty()) {
                        items.push_back({
                            {"slot", i},
                            {"id", slots[static_cast<size_t>(i)].itemId},
                            {"count", slots[static_cast<size_t>(i)].count}
                        });
                    }
                }
                cj.push_back({{"x", k.x}, {"y", k.y}, {"z", k.z}, {"dim", k.dim}, {"items", items}});
            }
            std::ofstream out(dir / "chests.json");
            out << cj.dump(2);
        }
    }
}

std::vector<WorldSaveMeta> World::listSavedWorlds() {
    struct EntryWithMtime {
        WorldSaveMeta meta;
        time_t mtime = 0;
    };
    std::vector<EntryWithMtime> items;
    auto root = PathUtils::getSavesDir();
    if (!std::filesystem::is_directory(root)) return {};

    for (const auto& entry : std::filesystem::directory_iterator(root)) {
        if (!entry.is_directory()) continue;
        auto metaFile = entry.path() / "world.json";
        if (!std::filesystem::is_regular_file(metaFile)) {
            ExternalWorldImporter::ensureWorldMetadataInitialized(entry.path());
        }
        if (!std::filesystem::is_regular_file(metaFile)) continue;
        try {
            std::ifstream in(metaFile);
            nlohmann::json j;
            in >> j;
            WorldSaveMeta m;
            m.folderName = entry.path().filename().string();
            m.displayName = j.value("displayName", m.folderName);
            m.seed = j.value("seed", 4219837ULL);
            m.gameMode = j.value("gameMode", 0);
            m.timeOfDay = j.value("timeOfDay", 1200LL);
            m.totalTicks = j.value("totalTicks", m.timeOfDay);
            m.lastPlayed = j.value("lastPlayed", "");

            std::error_code ftec;
            time_t mt = 0;
            auto ftime = std::filesystem::last_write_time(metaFile, ftec);
            if (!ftec) {
                auto sctp = std::chrono::time_point_cast<std::chrono::system_clock::duration>(
                    ftime - std::filesystem::file_time_type::clock::now() + std::chrono::system_clock::now());
                mt = std::chrono::system_clock::to_time_t(sctp);
                if (m.lastPlayed.empty()) {
                    char tbuf[32]{};
                    std::tm tmLocal{};
                    PathUtils::safeLocaltime(mt, tmLocal);
                    std::strftime(tbuf, sizeof(tbuf), "%d/%m/%Y %H:%M", &tmLocal);
                    m.lastPlayed = tbuf;
                }
            }

            if (j.contains("playerPos") && j["playerPos"].size() == 3) {
                m.playerPos = {j["playerPos"][0], j["playerPos"][1], j["playerPos"][2]};
            }
            m.playerYaw = j.value("playerYaw", -90.0f);
            m.playerPitch = j.value("playerPitch", 0.0f);
            m.health = j.value("health", 20.0f);
            m.hunger = j.value("hunger", 20.0f);
            m.dimension = j.value("dimension", 0);
            m.worldType = j.value("worldType", 0);
            m.keepInventory = j.value("keepInventory", false);
            m.dragonDefeated = j.value("dragonDefeated", false);
            m.sourceType = j.value("sourceType", "");
            m.yOffset = j.value("yOffset", 0);
            items.push_back({std::move(m), mt});
        } catch (...) {
        }
    }

    std::sort(items.begin(), items.end(), [](const EntryWithMtime& a, const EntryWithMtime& b) {
        return a.mtime > b.mtime;
    });
    std::vector<WorldSaveMeta> res;
    res.reserve(items.size());
    for (auto& it : items) res.push_back(std::move(it.meta));
    return res;
}

} // namespace mc
