#pragma once

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace mc {

enum class ExternalEdition : uint8_t {
    Unknown = 0,
    Java = 1,
    Bedrock = 2
};

struct DetectedExternalWorld {
    ExternalEdition edition = ExternalEdition::Unknown;
    std::string displayName;
    std::string folderName;
    std::filesystem::path sourcePath;
    uint64_t seed = 0;
    int worldType = 0;
    bool hasRegionsOrDb = false;
    bool valid = false;
};

struct RawBlockProp {
    std::string key;
    std::string val;
};

struct RawBlockPaletteEntry {
    std::string name; // without "minecraft:"
    std::vector<RawBlockProp> props;
};

struct RawImportedSlot {
    int slot = 0;
    std::string itemId;
    int count = 0;
};

struct RawImportedChest {
    int x = 0;
    int y = 0;
    int z = 0;
    int dim = 0;
    std::vector<RawImportedSlot> items;
};

struct RawImportedChunk {
    bool found = false;
    bool isLegacy = false;
    int chunkX = 0;
    int chunkZ = 0;
    int yOffset = 0;
    std::vector<RawBlockPaletteEntry> palette;
    // Per voxel in XZY/YZX? Stored in Chunk::index order: (y * 16 + z) * 16 + x, up to 16*256*16.
    std::vector<uint16_t> blockPaletteIndices;
    // For legacy Java <= 1.12.2 chunks (if isLegacy == true)
    std::vector<uint16_t> legacyNumericIds;
    std::vector<uint8_t> legacyDataNibbles;
    uint8_t biomes[256]{}; // BiomeID index per (z*16 + x)
    std::vector<RawImportedChest> chests;
};

struct WorldImportProgress {
    bool running = false;
    bool done = false;
    bool success = false;
    int completed = 0;
    int total = 0;
    std::string phase;
    std::string detail;
    std::string error;
};

struct WorldImportResult {
    bool success = false;
    ExternalEdition edition = ExternalEdition::Unknown;
    std::string folderName;
    std::string displayName;
    uint64_t seed = 0;
    int worldType = 0;
    int yOffset = 0;
    int itemsImported = 0;
    int chunksOrRegions = 0;
    int chestsImported = 0;
    std::string error;
};

class ExternalWorldImporter {
public:
    using ProgressCallback = std::function<void(const WorldImportProgress&)>;

    static std::vector<std::filesystem::path> detectJavaSavesDirs();
    static std::vector<std::filesystem::path> detectBedrockSavesDirs();

    static ExternalEdition detectWorldPathEdition(const std::filesystem::path& path);
    static std::vector<DetectedExternalWorld> scanJavaWorlds();
    static std::vector<DetectedExternalWorld> scanBedrockWorlds();

    // Ensures a Java or Bedrock world directory inside saves/ has valid world.json & inventory.json.
    static bool ensureWorldMetadataInitialized(const std::filesystem::path& saveWorldDir);

    static WorldImportResult importJavaWorld(const std::filesystem::path& srcPathOrZip,
                                             const std::filesystem::path& dstSavesDir,
                                             const ProgressCallback& cb = {},
                                             std::atomic<bool>* cancelFlag = nullptr);

    static WorldImportResult importBedrockWorld(const std::filesystem::path& srcPathOrMcworld,
                                                const std::filesystem::path& dstSavesDir,
                                                const ProgressCallback& cb = {},
                                                std::atomic<bool>* cancelFlag = nullptr);

    static bool loadJavaAnvilChunk(const std::filesystem::path& worldDir, int dim, int cx, int cz,
                                   int yOffset, uint64_t fallbackSeed, RawImportedChunk& out);

    static bool loadBedrockChunkFile(const std::filesystem::path& bchkPath, RawImportedChunk& out);

    static std::string normalizeItemId(const std::string& rawId, int damage = 0);
    static uint8_t mapBiomeName(const std::string& rawBiome);
    static bool runSelfTest();
};

} // namespace mc
