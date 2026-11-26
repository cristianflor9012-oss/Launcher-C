#pragma once

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace mc {

struct ExtractionProgress {
    bool running = false;
    bool done = false;
    bool success = false;
    int completedItems = 0;
    int totalItems = 0;
    uint64_t bytesWritten = 0;
    std::string phase;
    std::string detail;
    std::string error;
};

struct ResourceSummary {
    bool valid = false;
    std::string sourceVersion;
    int textureFiles = 0;
    int soundFiles = 0;
    int recipeFiles = 0;
};

class AssetExtractor {
public:
    static std::vector<std::string> listMinecraftVersions(const std::filesystem::path& mcDir);
    static ResourceSummary inspectResources(const std::filesystem::path& resDir);

    using ProgressCallback = std::function<void(const ExtractionProgress&)>;

    static bool extractFromMinecraftDir(const std::filesystem::path& mcDir,
                                        const std::string& requestedVersion,
                                        const std::filesystem::path& outResourcesDir,
                                        const ProgressCallback& cb,
                                        std::atomic<bool>* cancelFlag = nullptr);

    static bool importResourcesFolder(const std::filesystem::path& srcResourcesDir,
                                      const std::filesystem::path& dstResourcesDir,
                                      const ProgressCallback& cb,
                                      std::atomic<bool>* cancelFlag = nullptr);

    static bool runSelfTest();
};

} // namespace mc
