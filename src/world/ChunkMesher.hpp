#pragma once

#include "world/Biome.hpp"
#include "world/Block.hpp"
#include "world/Chunk.hpp"
#include <array>

namespace mc {

struct ChunkNeighborView {
    // 3x3 grid centered at (1, 1)
    std::array<const Chunk*, 9> grid{};

    BlockID getBlock(int lx, int y, int lz) const;
    uint8_t getMeta(int lx, int y, int lz) const;
    bool isWaterAt(int lx, int y, int lz, const BlockRegistry& blocks) const;
    uint8_t getSkyLight(int lx, int y, int lz) const;
    uint8_t getBlockLight(int lx, int y, int lz) const;
    BiomeID getBiome(int lx, int lz) const;
};

class ChunkMesher {
public:
    static void buildMesh(Chunk& chunk, const ChunkNeighborView& neighbors,
                          const BlockRegistry& blocks, const BiomeRegistry& biomes,
                          bool smoothLighting);
};

} // namespace mc
