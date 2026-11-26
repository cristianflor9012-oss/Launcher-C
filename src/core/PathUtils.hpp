#pragma once

#include <ctime>
#include <filesystem>
#include <string>

namespace mc {

class PathUtils {
public:
    static void setCustomDataRoot(const std::filesystem::path& p);
    static void setCustomResourcesDir(const std::filesystem::path& p);

    static std::filesystem::path getExecutableDir();
    static std::filesystem::path defaultAppDataDir();
    static std::filesystem::path defaultMinecraftDir();

    static std::filesystem::path baseRoot();
    static std::filesystem::path findResourcesDir();
    static std::filesystem::path getSavesDir();
    static std::filesystem::path getConfigPath();
    static std::filesystem::path getServersPath();
    static std::filesystem::path getModsDir();

    static void safeLocaltime(std::time_t t, std::tm& outTm);
};

} // namespace mc
