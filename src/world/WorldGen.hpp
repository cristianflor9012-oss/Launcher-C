#pragma once

#include "core/Math.hpp"
#include "world/Chunk.hpp"
#include "world/NbtStructure.hpp"
#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace mc {

enum class DimensionID : uint8_t {
    Overworld = 0,
    Nether = 1,
    End = 2
};

enum class WorldType : uint8_t {
    Normal = 0,
    Flat = 1,
    Debug = 2,
    Old = 3
};

inline const char* worldTypeName(WorldType t) {
    switch (t) {
        case WorldType::Flat: return "Plano";
        case WorldType::Debug: return "Debug";
        case WorldType::Old: return "Antiguo";
        default: return "Normal";
    }
}

inline const char* dimensionName(DimensionID d) {
    switch (d) {
        case DimensionID::Nether: return "the_nether";
        case DimensionID::End: return "the_end";
        default: return "overworld";
    }
}

enum class StructureType : uint8_t {
    DesertTemple = 0,
    Village,
    Stronghold,
    JungleTemple,
    Igloo,
    WitchHut,
    PillagerOutpost,
    RuinedPortal,
    WoodlandMansion,
    OceanMonument,
    NetherFortress,
    BastionRemnant,
    EndCity,
    AncientCity,
    TrialChambers,
    TrailRuins,
    Shipwreck,
    OceanRuin,
    Mineshaft,
    DesertWell,
    Count
};

struct StructureInfo {
    StructureType type = StructureType::Village;
    DimensionID dim = DimensionID::Overworld;
    int wx = 0;
    int wy = 64;
    int wz = 0;
    int radius = 16;
    uint32_t variantHash = 0;
    std::string id;
    std::string displayName;
};

const char* structureId(StructureType type);
const char* structureDisplayName(StructureType type);
DimensionID structureDefaultDimension(StructureType type);
bool parseStructureName(const std::string& input, StructureType& outType);

class WorldGen {
public:
    explicit WorldGen(uint64_t seed = 4219837ULL);

    void reseed(uint64_t seed);
    uint64_t seed() const { return seed_; }

    void setDimension(DimensionID d) { dimension_ = d; }
    DimensionID dimension() const { return dimension_; }

    void setWorldType(WorldType t) { worldType_ = t; }
    WorldType worldType() const { return worldType_; }

    BiomeID sampleBiome(int wx, int wz) const;
    BiomeID sampleBiome(int wx, int wz, DimensionID dim) const;
    int sampleSurfaceHeight(int wx, int wz, BiomeID* outBiome = nullptr) const;
    void generateChunk(Chunk& chunk, const BlockRegistry& reg) const;
    void generateChunk(Chunk& chunk, const BlockRegistry& reg, DimensionID dim) const;

    bool sampleStructureInCell(StructureType type, int gx, int gz, DimensionID dim, StructureInfo& outInfo) const;
    bool findNearestStructure(StructureType type, int originX, int originZ, DimensionID dim, StructureInfo& outInfo) const;

private:
    uint64_t seed_ = 4219837ULL;
    DimensionID dimension_ = DimensionID::Overworld;
    WorldType worldType_ = WorldType::Normal;
    PerlinNoise continentalNoise_;
    PerlinNoise erosionNoise_;
    PerlinNoise weirdnessNoise_;
    PerlinNoise detailNoise_;
    PerlinNoise jaggedNoise_;
    PerlinNoise tempNoise_;
    PerlinNoise humidNoise_;
    PerlinNoise terrain3DNoise_;
    PerlinNoise caveCheeseNoise_;
    PerlinNoise caveSpaghettiA_;
    PerlinNoise caveSpaghettiB_;
    PerlinNoise aquiferNoise_;
    PerlinNoise oreNoise_;

    struct ColumnParams {
        float cont = 0.0f;
        float erosion = 0.0f;
        float weird = 0.0f;
        float pv = 0.0f;
        float temp = 0.0f;
        float humid = 0.0f;
        float baseHeight = 64.0f;
        float squashFactor = 0.10f;
        float overhangAmp = 0.65f;
        float jaggedAmp = 0.0f;
        float riverMask = 0.0f;
        BiomeID biome = BiomeID::Plains;
    };

    struct ExtraGenBlocks {
        BlockID darkOakLeaves = Blocks::Air;
        BlockID azaleaLeaves = Blocks::Air;
        BlockID floweringAzaleaLeaves = Blocks::Air;
        BlockID azalea = Blocks::Air;
        BlockID floweringAzalea = Blocks::Air;
        BlockID mossBlock = Blocks::Air;
        BlockID mossCarpet = Blocks::Air;
        BlockID dripstoneBlock = Blocks::Air;
        BlockID pointedDripstone = Blocks::Air;
        BlockID tuff = Blocks::Air;
        BlockID calcite = Blocks::Air;
        BlockID smoothBasalt = Blocks::Air;
        BlockID amethystBlock = Blocks::Air;
        BlockID buddingAmethyst = Blocks::Air;
        BlockID amethystCluster = Blocks::Air;
        BlockID redMushroomBlock = Blocks::Air;
        BlockID brownMushroomBlock = Blocks::Air;
        BlockID mushroomStem = Blocks::Air;
        BlockID mud = Blocks::Air;
        BlockID blueIce = Blocks::Air;
        BlockID sculk = Blocks::Air;
        BlockID redTerracotta = Blocks::Air;
        BlockID yellowTerracotta = Blocks::Air;
        BlockID whiteTerracotta = Blocks::Air;
        BlockID brownTerracotta = Blocks::Air;
        BlockID lightGrayTerracotta = Blocks::Air;
        BlockID deepslateCoalOre = Blocks::Air;
        BlockID deepslateCopperOre = Blocks::Air;
        BlockID deepslateGoldOre = Blocks::Air;
        BlockID deepslateRedstoneOre = Blocks::Air;
        BlockID deepslateLapisOre = Blocks::Air;
        BlockID deepslateEmeraldOre = Blocks::Air;
        BlockID seagrass = Blocks::Air;
        BlockID tallSeagrass = Blocks::Air;
        BlockID kelp = Blocks::Air;
        BlockID kelpPlant = Blocks::Air;
        BlockID seaPickle = Blocks::Air;
        BlockID lilyPad = Blocks::Air;
        BlockID caveVines = Blocks::Air;
        BlockID caveVinesPlant = Blocks::Air;
        BlockID glowLichen = Blocks::Air;
        BlockID tallGrass = Blocks::Air;
        BlockID largeFern = Blocks::Air;
        BlockID sunflower = Blocks::Air;
        BlockID roseBush = Blocks::Air;
        BlockID lilac = Blocks::Air;
        BlockID peony = Blocks::Air;
        BlockID azureBluet = Blocks::Air;
        BlockID allium = Blocks::Air;
        BlockID redTulip = Blocks::Air;
        BlockID orangeTulip = Blocks::Air;
        BlockID whiteTulip = Blocks::Air;
        BlockID pinkTulip = Blocks::Air;
        BlockID lilyOfTheValley = Blocks::Air;
        BlockID pinkPetals = Blocks::Air;
        BlockID sweetBerryBush = Blocks::Air;
        BlockID cactusFlower = Blocks::Air;
        BlockID shortDryGrass = Blocks::Air;
        BlockID leafLitter = Blocks::Air;
    };

    ColumnParams sampleColumn(int wx, int wz) const;
    static ExtraGenBlocks resolveExtraGenBlocks(const BlockRegistry& reg);
    static float evalSpline(float x, const std::pair<float, float>* pts, int count);
    void placeTreeIfInside(Chunk& chunk, int rootWX, int rootY, int rootWZ, BiomeID biome, uint32_t treeRng,
                           const ExtraGenBlocks* extra = nullptr) const;
    void stampBlockInChunk(Chunk& chunk, int wx, int wy, int wz, BlockID bid, uint8_t meta = 0, bool replaceOnlyAir = false) const;
    void fillBoxInChunk(Chunk& chunk, int x0, int y0, int z0, int x1, int y1, int z1,
                        BlockID bid, uint8_t meta = 0, bool replaceOnlyAir = false) const;
    BiomeID sampleNetherBiome(int wx, int wz) const;
    void generateFlatChunk(Chunk& chunk, const BlockRegistry& reg) const;
    void generateDebugChunk(Chunk& chunk, const BlockRegistry& reg) const;
    void generateOldChunk(Chunk& chunk, const BlockRegistry& reg) const;
    void generateNetherChunk(Chunk& chunk, const BlockRegistry& reg) const;
    void generateEndChunk(Chunk& chunk, const BlockRegistry& reg) const;

    void applyStructuresToChunk(Chunk& chunk, DimensionID dim, const BlockRegistry& reg) const;
    std::shared_ptr<const AssembledStructure> getOrBuildStructure(const StructureInfo& info, int gx, int gz, const BlockRegistry& reg) const;

    // Assembly helpers (in WorldGenStructures.cpp & WorldGenMojangJava.cpp)
    void stampNbtPiece(AssembledStructure& out, const std::string& tplName, int wx, int wy, int wz, int rot,
                       const BlockRegistry& reg, uint32_t seedHash = 0, bool terrainMatch = false, int baseSurfY = 64,
                       bool mirrorAir = false, const std::string& processor = "") const;
    void assembleJigsawStructure(AssembledStructure& out, const StructureInfo& info,
                                 const std::string& startPool, int maxDepth, int maxPieces,
                                 bool surfaceSnap, const BlockRegistry& reg) const;

    void assembleDesertPyramid(AssembledStructure& out, const StructureInfo& info, const BlockRegistry& reg) const;
    void assembleJungleTemple(AssembledStructure& out, const StructureInfo& info, const BlockRegistry& reg) const;
    void assembleSwampHut(AssembledStructure& out, const StructureInfo& info, const BlockRegistry& reg) const;
    void assembleStronghold(AssembledStructure& out, const StructureInfo& info, const BlockRegistry& reg) const;
    void assembleNetherFortress(AssembledStructure& out, const StructureInfo& info, const BlockRegistry& reg) const;
    void assembleOceanMonument(AssembledStructure& out, const StructureInfo& info, const BlockRegistry& reg) const;
    void assembleMineshaft(AssembledStructure& out, const StructureInfo& info, const BlockRegistry& reg) const;
    void assembleIgloo(AssembledStructure& out, const StructureInfo& info, const BlockRegistry& reg) const;
    void assembleEndCity(AssembledStructure& out, const StructureInfo& info, const BlockRegistry& reg) const;
    void assembleWoodlandMansion(AssembledStructure& out, const StructureInfo& info, const BlockRegistry& reg) const;

    struct StructureCacheState {
        std::mutex mutex;
        std::unordered_map<uint64_t, std::shared_ptr<const AssembledStructure>> map;
        std::deque<uint64_t> lru;
    };
    std::shared_ptr<NbtStructureLibrary> nbtLib_;
    std::shared_ptr<StructureCacheState> structCache_;
};

} // namespace mc
