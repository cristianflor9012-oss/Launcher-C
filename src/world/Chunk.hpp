#pragma once

#include "world/Biome.hpp"
#include "world/Block.hpp"
#include "render/GLPlatform.hpp"
#include <array>
#include <atomic>
#include <cstdint>
#include <glm/glm.hpp>
#include <vector>

namespace mc {

constexpr int CHUNK_W = 16;
constexpr int CHUNK_H = 256;
constexpr int CHUNK_D = 16;
constexpr int CHUNK_VOLUME = CHUNK_W * CHUNK_H * CHUNK_D;
constexpr int SEA_LEVEL = 63;

struct ChunkCoord {
    int x = 0;
    int z = 0;
    bool operator==(const ChunkCoord& o) const { return x == o.x && z == o.z; }
};

struct ChunkCoordHash {
    size_t operator()(const ChunkCoord& c) const {
        uint64_t a = static_cast<uint32_t>(c.x);
        uint64_t b = static_cast<uint32_t>(c.z);
        return std::hash<uint64_t>{}((a << 32) | b);
    }
};

struct ChunkVertex {
    glm::vec3 pos{};
    glm::vec2 uv{};
    float texLayer = 0.0f;
    uint32_t colorRGBA = 0xFFFFFFFFu;
    uint32_t lightData = 0x000000FFu;
};

struct ChunkMeshBuffer {
    GLuint vao = 0;
    GLuint vbo = 0;
    GLsizei vertexCount = 0;

    void upload(const std::vector<ChunkVertex>& verts);
    void draw() const;
    void destroy();
};

enum class ChunkState : uint8_t {
    Empty = 0,
    Generating,
    Generated,
    Meshing,
    Ready
};

class Chunk {
public:
    explicit Chunk(ChunkCoord coord);
    ~Chunk();

    Chunk(const Chunk&) = delete;
    Chunk& operator=(const Chunk&) = delete;

    static int index(int x, int y, int z) {
        return (y * CHUNK_D + z) * CHUNK_W + x;
    }

    BlockID getBlock(int x, int y, int z) const {
        if (y < 0 || y >= CHUNK_H || x < 0 || x >= CHUNK_W || z < 0 || z >= CHUNK_D) return Blocks::Air;
        return blocks_[index(x, y, z)];
    }

    void setBlock(int x, int y, int z, BlockID id, uint8_t meta = 0) {
        if (y < 0 || y >= CHUNK_H || x < 0 || x >= CHUNK_W || z < 0 || z >= CHUNK_D) return;
        int idx = index(x, y, z);
        blocks_[idx] = id;
        meta_[idx] = meta;
    }

    uint8_t getMeta(int x, int y, int z) const {
        if (y < 0 || y >= CHUNK_H || x < 0 || x >= CHUNK_W || z < 0 || z >= CHUNK_D) return 0;
        return meta_[index(x, y, z)];
    }

    void setMeta(int x, int y, int z, uint8_t m) {
        if (y < 0 || y >= CHUNK_H || x < 0 || x >= CHUNK_W || z < 0 || z >= CHUNK_D) return;
        meta_[index(x, y, z)] = m;
    }

    uint8_t getSkyLight(int x, int y, int z) const {
        if (y < 0) return 0;
        if (y >= CHUNK_H) return 15;
        if (x < 0 || x >= CHUNK_W || z < 0 || z >= CHUNK_D) return 15;
        return (light_[index(x, y, z)] >> 4) & 0x0F;
    }

    void setSkyLight(int x, int y, int z, uint8_t v) {
        if (y < 0 || y >= CHUNK_H || x < 0 || x >= CHUNK_W || z < 0 || z >= CHUNK_D) return;
        int idx = index(x, y, z);
        light_[idx] = static_cast<uint8_t>((light_[idx] & 0x0F) | ((v & 0x0F) << 4));
    }

    uint8_t getBlockLight(int x, int y, int z) const {
        if (y < 0 || y >= CHUNK_H || x < 0 || x >= CHUNK_W || z < 0 || z >= CHUNK_D) return 0;
        return light_[index(x, y, z)] & 0x0F;
    }

    void setBlockLight(int x, int y, int z, uint8_t v) {
        if (y < 0 || y >= CHUNK_H || x < 0 || x >= CHUNK_W || z < 0 || z >= CHUNK_D) return;
        int idx = index(x, y, z);
        light_[idx] = static_cast<uint8_t>((light_[idx] & 0xF0) | (v & 0x0F));
    }

    BiomeID getBiome(int x, int z) const {
        if (x < 0 || x >= CHUNK_W || z < 0 || z >= CHUNK_D) return BiomeID::Plains;
        return biomes_[z * CHUNK_W + x];
    }

    void setBiome(int x, int z, BiomeID b) {
        if (x < 0 || x >= CHUNK_W || z < 0 || z >= CHUNK_D) return;
        biomes_[z * CHUNK_W + x] = b;
    }

    int getHeight(int x, int z) const {
        if (x < 0 || x >= CHUNK_W || z < 0 || z >= CHUNK_D) return SEA_LEVEL;
        return heightMap_[z * CHUNK_W + x];
    }

    void setHeight(int x, int z, int y) {
        if (x < 0 || x >= CHUNK_W || z < 0 || z >= CHUNK_D) return;
        heightMap_[z * CHUNK_W + x] = static_cast<uint8_t>(std::clamp(y, 0, CHUNK_H - 1));
    }

    const ChunkCoord& coord() const { return coord_; }

    void recomputeLocalLighting(const BlockRegistry& reg);
    void uploadPendingMesh();

    ChunkCoord coord_;
    std::array<BlockID, CHUNK_VOLUME> blocks_{};
    std::array<uint8_t, CHUNK_VOLUME> meta_{};
    std::array<uint8_t, CHUNK_VOLUME> light_{};
    std::array<BiomeID, CHUNK_W * CHUNK_D> biomes_{};
    std::array<uint8_t, CHUNK_W * CHUNK_D> heightMap_{};

    std::atomic<ChunkState> state{ChunkState::Empty};
    std::atomic<bool> meshDirty{true};
    std::atomic<bool> lightDirty{true};
    std::atomic<bool> borderLightDone{false};
    std::atomic<bool> modifiedByPlayer{false};

    // Pending CPU mesh built by worker thread, uploaded on main GL thread
    std::vector<ChunkVertex> pendingOpaque;
    std::vector<ChunkVertex> pendingWater;
    std::vector<glm::ivec3> pendingEndPortals;
    std::atomic<bool> hasPendingMesh{false};

    ChunkMeshBuffer opaqueMesh;
    ChunkMeshBuffer waterMesh;
    std::vector<glm::ivec3> endPortalBlocks;
};

} // namespace mc
