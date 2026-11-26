#pragma once

#include "world/Block.hpp"
#include "world/Chunk.hpp"
#include <array>
#include <cstdint>
#include <filesystem>
#include <mutex>
#include <shared_mutex>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace mc {

struct NbtPropertyKV {
    std::string key;
    std::string val;
};

struct NbtPaletteEntry {
    std::string blockName; // without "minecraft:"
    std::vector<NbtPropertyKV> props;

    std::string getProp(const std::string& k) const;
};

struct NbtJigsawInfo {
    std::string name;
    std::string target;
    std::string pool;
    std::string joint;
    std::string finalState;
};

struct NbtBlockEntry {
    int x = 0, y = 0, z = 0;
    int paletteIdx = 0;
    bool hasJigsaw = false;
    NbtJigsawInfo jigsaw;
};

struct NbtTemplate {
    int sizeX = 0, sizeY = 0, sizeZ = 0;
    std::vector<NbtPaletteEntry> palette;
    std::vector<std::vector<NbtPaletteEntry>> palettes;
    std::vector<NbtBlockEntry> blocks;
    std::vector<NbtBlockEntry> jigsaws;
    bool valid = false;
};

struct TemplatePoolSubElement {
    std::string location;
    std::string processors;
};

struct TemplatePoolElement {
    std::string location; // e.g. "village/plains/houses/plains_library_1"
    std::vector<TemplatePoolSubElement> extraLocations; // sub-elements for minecraft:list_pool_element
    std::string processors;
    bool terrainMatching = false;
    int weight = 1;
};

struct TemplatePool {
    std::string fallback;
    std::vector<TemplatePoolElement> elements;
    int totalWeight = 0;
    bool valid = false;
};

struct StructureVoxel {
    uint8_t lx = 0;
    uint8_t lz = 0;
    int16_t wy = 0;
    BlockID bid = Blocks::Air;
    uint8_t meta = 0;
    uint8_t flags = 0; // bit 0 = replaceOnlyAir
};

struct AssembledStructure {
    int minX = 0, maxX = 0;
    int minZ = 0, maxZ = 0;
    std::unordered_map<ChunkCoord, std::vector<StructureVoxel>, ChunkCoordHash> buckets;

    void addVoxel(int wx, int wy, int wz, BlockID bid, uint8_t meta = 0, bool replaceOnlyAir = false);
    void applyToChunk(Chunk& chunk) const;
};

class NbtStructureLibrary {
public:
    void init(const std::filesystem::path& mcDataDir);

    // Load and cache a .nbt file (resource id e.g. "village/plains/houses/plains_library_1" or "minecraft:igloo/top")
    const NbtTemplate* getTemplate(const std::string& resourceLoc);

    // Load and cache a template_pool JSON
    const TemplatePool* getPool(const std::string& poolLoc);

    // Rotate local coords (x, z) inside [0..sx-1] x [0..sz-1] by rot = 0..3 (CW 90 deg steps)
    static void rotatePos(int x, int z, int sx, int sz, int rot, int& outX, int& outZ);
    static void rotatedSize(int sx, int sz, int rot, int& outSX, int& outSZ);

    // Rotate direction vector or facing name
    static void facingToOffset(const std::string& dir, int& dx, int& dy, int& dz);
    static std::string rotateFacing(const std::string& facing, int rot);
    static std::string rotateOrientation(const std::string& orient, int rot);

    // Resolve palette entry (or blockstate string like "minecraft:oak_stairs[facing=east,half=bottom]") with rot 0..3
    static std::pair<BlockID, uint8_t> resolveBlockState(const NbtPaletteEntry& entry, int rot, const BlockRegistry& reg);
    static std::pair<BlockID, uint8_t> resolveLegacyBlock(uint16_t numericId, uint8_t data, const BlockRegistry& reg);
    static NbtPaletteEntry parseBlockStateString(const std::string& str);

private:
    std::filesystem::path dataDir_;
    mutable std::shared_mutex cacheMutex_;
    std::unordered_map<std::string, NbtTemplate> templates_;
    std::unordered_map<std::string, TemplatePool> pools_;

    static std::string stripNs(const std::string& s);
    bool loadNbtFromFile(const std::filesystem::path& p, NbtTemplate& out);
};

} // namespace mc
