#include "world/Chunk.hpp"

#include <algorithm>
#include <cstddef>
#include <queue>

namespace mc {

void ChunkMeshBuffer::upload(const std::vector<ChunkVertex>& verts) {
    vertexCount = static_cast<GLsizei>(verts.size());
    if (vertexCount == 0) {
        if (vao != 0) {
            glBindBuffer(GL_ARRAY_BUFFER, vbo);
            glBufferData(GL_ARRAY_BUFFER, 0, nullptr, GL_STATIC_DRAW);
        }
        return;
    }

    if (vao == 0) {
        glGenVertexArrays(1, &vao);
        glGenBuffers(1, &vbo);
        glBindVertexArray(vao);
        glBindBuffer(GL_ARRAY_BUFFER, vbo);

        // loc 0: pos (vec3)
        glEnableVertexAttribArray(0);
        glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(ChunkVertex), reinterpret_cast<void*>(offsetof(ChunkVertex, pos)));
        // loc 1: uv (vec2)
        glEnableVertexAttribArray(1);
        glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(ChunkVertex), reinterpret_cast<void*>(offsetof(ChunkVertex, uv)));
        // loc 2: texLayer (float)
        glEnableVertexAttribArray(2);
        glVertexAttribPointer(2, 1, GL_FLOAT, GL_FALSE, sizeof(ChunkVertex), reinterpret_cast<void*>(offsetof(ChunkVertex, texLayer)));
        // loc 3: colorRGBA (4 ubytes normalized)
        glEnableVertexAttribArray(3);
        glVertexAttribPointer(3, 4, GL_UNSIGNED_BYTE, GL_TRUE, sizeof(ChunkVertex), reinterpret_cast<void*>(offsetof(ChunkVertex, colorRGBA)));
        // loc 4: lightData (4 ubytes normalized)
        glEnableVertexAttribArray(4);
        glVertexAttribPointer(4, 4, GL_UNSIGNED_BYTE, GL_TRUE, sizeof(ChunkVertex), reinterpret_cast<void*>(offsetof(ChunkVertex, lightData)));
    } else {
        glBindVertexArray(vao);
        glBindBuffer(GL_ARRAY_BUFFER, vbo);
    }

    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(verts.size() * sizeof(ChunkVertex)), verts.data(), GL_STATIC_DRAW);
    glBindVertexArray(0);
}

void ChunkMeshBuffer::draw() const {
    if (vao == 0 || vertexCount <= 0) return;
    glBindVertexArray(vao);
    glDrawArrays(GL_TRIANGLES, 0, vertexCount);
}

void ChunkMeshBuffer::destroy() {
    if (vbo != 0) {
        glDeleteBuffers(1, &vbo);
        vbo = 0;
    }
    if (vao != 0) {
        glDeleteVertexArrays(1, &vao);
        vao = 0;
    }
    vertexCount = 0;
}

Chunk::Chunk(ChunkCoord coord) : coord_(coord) {
    blocks_.fill(Blocks::Air);
    meta_.fill(0);
    light_.fill(0);
    biomes_.fill(BiomeID::Plains);
    heightMap_.fill(SEA_LEVEL);
}

Chunk::~Chunk() {
    opaqueMesh.destroy();
    waterMesh.destroy();
}

void Chunk::recomputeLocalLighting(const BlockRegistry& reg) {
    light_.fill(0);

    struct LightNode {
        uint8_t x, y, z;
    };
    std::queue<LightNode> skyQ;
    std::queue<LightNode> blockQ;

    // 1. Top-down sunlight pass + seed emitters
    for (int z = 0; z < CHUNK_D; ++z) {
        for (int x = 0; x < CHUNK_W; ++x) {
            uint8_t sky = 15;
            int highest = 0;
            for (int y = CHUNK_H - 1; y >= 0; --y) {
                BlockID bid = blocks_[index(x, y, z)];
                const auto& bdef = reg.get(bid);

                if (bid != Blocks::Air && highest == 0) {
                    highest = y;
                }

                if (bdef.lightEmit > 0) {
                    setBlockLight(x, y, z, bdef.lightEmit);
                    blockQ.push({static_cast<uint8_t>(x), static_cast<uint8_t>(y), static_cast<uint8_t>(z)});
                }

                if (sky > 0) {
                    if (bdef.lightFilter > 0) {
                        int atten = std::max<int>(1, bdef.lightFilter);
                        sky = static_cast<uint8_t>(std::max(0, static_cast<int>(sky) - atten));
                    }
                    if (sky > 0) {
                        setSkyLight(x, y, z, sky);
                    }
                }
            }
            heightMap_[z * CHUNK_W + x] = static_cast<uint8_t>(highest);
        }
    }

    // Seed sky flood-fill from sunlit columns adjacent to darkened blocks (cave entrances & overhangs)
    constexpr int dx[6] = {1, -1, 0, 0, 0, 0};
    constexpr int dy[6] = {0, 0, 1, -1, 0, 0};
    constexpr int dz[6] = {0, 0, 0, 0, 1, -1};

    for (int z = 0; z < CHUNK_D; ++z) {
        for (int x = 0; x < CHUNK_W; ++x) {
            int h = heightMap_[z * CHUNK_W + x];
            for (int y = 1; y <= std::min(CHUNK_H - 1, h + 1); ++y) {
                uint8_t sl = getSkyLight(x, y, z);
                if (sl <= 1) continue;
                for (int d = 0; d < 6; ++d) {
                    int nx = x + dx[d], ny = y + dy[d], nz = z + dz[d];
                    if (nx < 0 || nx >= CHUNK_W || ny < 0 || ny >= CHUNK_H || nz < 0 || nz >= CHUNK_D) continue;
                    if (getSkyLight(nx, ny, nz) + 1 < sl && !reg.get(getBlock(nx, ny, nz)).opaque) {
                        skyQ.push({static_cast<uint8_t>(x), static_cast<uint8_t>(y), static_cast<uint8_t>(z)});
                        break;
                    }
                }
            }
        }
    }

    // 2. Flood-fill sky light
    while (!skyQ.empty()) {
        auto n = skyQ.front();
        skyQ.pop();
        uint8_t sl = getSkyLight(n.x, n.y, n.z);
        if (sl <= 1) continue;

        for (int d = 0; d < 6; ++d) {
            int nx = n.x + dx[d], ny = n.y + dy[d], nz = n.z + dz[d];
            if (nx < 0 || nx >= CHUNK_W || ny < 0 || ny >= CHUNK_H || nz < 0 || nz >= CHUNK_D) continue;
            const auto& nb = reg.get(getBlock(nx, ny, nz));
            if (nb.opaque) continue;
            int nextL = static_cast<int>(sl) - std::max<int>(1, nb.lightFilter);
            if (nextL > static_cast<int>(getSkyLight(nx, ny, nz))) {
                setSkyLight(nx, ny, nz, static_cast<uint8_t>(nextL));
                skyQ.push({static_cast<uint8_t>(nx), static_cast<uint8_t>(ny), static_cast<uint8_t>(nz)});
            }
        }
    }

    // 3. Flood-fill block light
    while (!blockQ.empty()) {
        auto n = blockQ.front();
        blockQ.pop();
        uint8_t bl = getBlockLight(n.x, n.y, n.z);
        if (bl <= 1) continue;

        for (int d = 0; d < 6; ++d) {
            int nx = n.x + dx[d], ny = n.y + dy[d], nz = n.z + dz[d];
            if (nx < 0 || nx >= CHUNK_W || ny < 0 || ny >= CHUNK_H || nz < 0 || nz >= CHUNK_D) continue;
            const auto& nb = reg.get(getBlock(nx, ny, nz));
            if (nb.opaque) continue;
            int nextL = static_cast<int>(bl) - 1;
            if (nextL > static_cast<int>(getBlockLight(nx, ny, nz))) {
                setBlockLight(nx, ny, nz, static_cast<uint8_t>(nextL));
                blockQ.push({static_cast<uint8_t>(nx), static_cast<uint8_t>(ny), static_cast<uint8_t>(nz)});
            }
        }
    }

    lightDirty.store(false);
    borderLightDone.store(false);
}

void Chunk::uploadPendingMesh() {
    if (!hasPendingMesh.load()) return;
    opaqueMesh.upload(pendingOpaque);
    waterMesh.upload(pendingWater);
    endPortalBlocks = std::move(pendingEndPortals);
    std::vector<ChunkVertex>().swap(pendingOpaque);
    std::vector<ChunkVertex>().swap(pendingWater);
    std::vector<glm::ivec3>().swap(pendingEndPortals);
    hasPendingMesh.store(false);
}

} // namespace mc
