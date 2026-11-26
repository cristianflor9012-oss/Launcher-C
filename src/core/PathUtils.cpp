#include "core/PathUtils.hpp"

#include <cstdlib>
#include <fstream>
#include <vector>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#elif defined(__APPLE__)
#include <mach-o/dyld.h>
#else
#include <unistd.h>
#endif

namespace mc {

namespace {
std::filesystem::path g_customDataRoot;
std::filesystem::path g_customResourcesDir;

bool isDirWritable(const std::filesystem::path& dir) {
    std::error_code ec;
    if (!std::filesystem::is_directory(dir, ec)) return false;
    auto probe = dir / ".mcx_write_probe";
    {
        std::ofstream f(probe, std::ios::binary | std::ios::trunc);
        if (!f.is_open()) return false;
        f << '1';
    }
    std::filesystem::remove(probe, ec);
    return true;
}
} // namespace

void PathUtils::setCustomDataRoot(const std::filesystem::path& p) {
    std::error_code ec;
    g_customDataRoot = p.empty() ? std::filesystem::path{} : std::filesystem::weakly_canonical(p, ec);
    if (g_customDataRoot.empty() && !p.empty()) g_customDataRoot = p;
}

void PathUtils::setCustomResourcesDir(const std::filesystem::path& p) {
    std::error_code ec;
    g_customResourcesDir = p.empty() ? std::filesystem::path{} : std::filesystem::weakly_canonical(p, ec);
    if (g_customResourcesDir.empty() && !p.empty()) g_customResourcesDir = p;
}

std::filesystem::path PathUtils::getExecutableDir() {
    namespace fs = std::filesystem;
    std::error_code ec;
#ifdef _WIN32
    std::vector<wchar_t> buf(32768, 0);
    DWORD len = GetModuleFileNameW(nullptr, buf.data(), static_cast<DWORD>(buf.size()));
    if (len > 0) {
        return fs::path(std::wstring(buf.data(), len)).parent_path();
    }
#elif defined(__APPLE__)
    uint32_t sz = 0;
    _NSGetExecutablePath(nullptr, &sz);
    if (sz > 0) {
        std::string buf(sz, '\0');
        if (_NSGetExecutablePath(buf.data(), &sz) == 0) {
            fs::path p = fs::weakly_canonical(fs::path(buf.c_str()), ec);
            if (!p.empty()) return p.parent_path();
        }
    }
#else
    std::vector<char> buf(4096, '\0');
    ssize_t len = ::readlink("/proc/self/exe", buf.data(), buf.size() - 1);
    if (len > 0) {
        buf[static_cast<size_t>(len)] = '\0';
        return fs::path(buf.data()).parent_path();
    }
#endif
    return fs::current_path(ec);
}

std::filesystem::path PathUtils::defaultAppDataDir() {
    namespace fs = std::filesystem;
    std::error_code ec;
#ifdef _WIN32
    const char* appdata = std::getenv("APPDATA");
    fs::path base = (appdata && *appdata) ? fs::path(appdata) : fs::current_path(ec);
    fs::path dir = base / "C Launcher";
#elif defined(__APPLE__)
    const char* home = std::getenv("HOME");
    fs::path base = (home && *home) ? fs::path(home) : fs::current_path(ec);
    fs::path dir = base / "Library" / "Application Support" / "C Launcher";
#else
    const char* xdg = std::getenv("XDG_DATA_HOME");
    const char* home = std::getenv("HOME");
    fs::path base = (xdg && *xdg) ? fs::path(xdg) : ((home && *home) ? fs::path(home) / ".local" / "share" : fs::current_path(ec));
    fs::path dir = base / "C Launcher";
#endif
    fs::create_directories(dir, ec);
    return dir;
}

std::filesystem::path PathUtils::defaultMinecraftDir() {
    namespace fs = std::filesystem;
#ifdef _WIN32
    const char* appdata = std::getenv("APPDATA");
    if (appdata && *appdata) return fs::path(appdata) / ".minecraft";
    return fs::path(".minecraft");
#elif defined(__APPLE__)
    const char* home = std::getenv("HOME");
    if (home && *home) return fs::path(home) / "Library" / "Application Support" / "minecraft";
    return fs::path("minecraft");
#else
    const char* home = std::getenv("HOME");
    if (home && *home) return fs::path(home) / ".minecraft";
    return fs::path(".minecraft");
#endif
}

std::filesystem::path PathUtils::baseRoot() {
    namespace fs = std::filesystem;
    std::error_code ec;
    if (!g_customDataRoot.empty()) {
        fs::create_directories(g_customDataRoot, ec);
        return g_customDataRoot;
    }

    fs::path exeDir = getExecutableDir();
    // Portable mode when launched inside project workspace or unpacked zip with writable directory
    if (fs::is_directory(exeDir / "resources", ec) && isDirWritable(exeDir)) {
        return exeDir;
    }
    fs::path cwd = fs::current_path(ec);
    if (fs::is_directory(cwd / "resources", ec) && isDirWritable(cwd)) {
        return cwd;
    }
#ifdef MINECRAFTXTRA_SOURCE_DIR
    fs::path srcDir(MINECRAFTXTRA_SOURCE_DIR);
    if (fs::is_directory(srcDir / "resources", ec) && isDirWritable(srcDir)) {
        return srcDir;
    }
#endif
    return defaultAppDataDir();
}

std::filesystem::path PathUtils::findResourcesDir() {
    namespace fs = std::filesystem;
    std::error_code ec;
    fs::path exeDir = getExecutableDir();
    fs::path cwd = fs::current_path(ec);

    std::vector<fs::path> candidates;
    if (!g_customResourcesDir.empty()) candidates.push_back(g_customResourcesDir);
    if (!g_customDataRoot.empty()) candidates.push_back(g_customDataRoot / "resources");
    candidates.push_back(exeDir / "resources");
    candidates.push_back(exeDir.parent_path() / "Resources" / "resources");
    candidates.push_back(defaultAppDataDir() / "resources");
    candidates.push_back(cwd / "resources");
    candidates.push_back(cwd.parent_path() / "resources");
#ifdef MINECRAFTXTRA_SOURCE_DIR
    candidates.push_back(fs::path(MINECRAFTXTRA_SOURCE_DIR) / "resources");
#endif

    for (const auto& c : candidates) {
        if (!c.empty() && fs::is_directory(c / "assets" / "minecraft", ec) &&
            fs::is_directory(c / "data" / "minecraft", ec)) {
            fs::path canon = fs::weakly_canonical(c, ec);
            return canon.empty() ? c : canon;
        }
    }
    return defaultAppDataDir() / "resources";
}

std::filesystem::path PathUtils::getSavesDir() {
    std::error_code ec;
    auto root = baseRoot() / "saves";
    std::filesystem::create_directories(root, ec);
    return root;
}

std::filesystem::path PathUtils::getConfigPath() {
    return baseRoot() / "options.json";
}

std::filesystem::path PathUtils::getServersPath() {
    return baseRoot() / "servers.json";
}

std::filesystem::path PathUtils::getModsDir() {
    std::error_code ec;
    auto root = baseRoot() / "mods";
    std::filesystem::create_directories(root, ec);
    return root;
}

void PathUtils::safeLocaltime(std::time_t t, std::tm& outTm) {
#ifdef _WIN32
    localtime_s(&outTm, &t);
#else
    localtime_r(&t, &outTm);
#endif
}

} // namespace mc
