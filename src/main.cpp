#include "Game.hpp"
#include "core/Logger.hpp"
#include "core/PathUtils.hpp"
#include <cstdlib>
#include <string>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

int main(int argc, char** argv) {
    bool smokeTest = false;
    std::string showcaseDir;
    mc::Game::LaunchOptions opts;
    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "--test") {
            smokeTest = true;
        } else if (arg == "--capture-showcase" && i + 1 < argc) {
            showcaseDir = argv[++i];
        } else if (arg == "--data-dir" && i + 1 < argc) {
            mc::PathUtils::setCustomDataRoot(argv[++i]);
        } else if (arg == "--resources-dir" && i + 1 < argc) {
            mc::PathUtils::setCustomResourcesDir(argv[++i]);
        } else if (arg == "--username" && i + 1 < argc) {
            opts.username = argv[++i];
        } else if (arg == "--world-type" && i + 1 < argc) {
            opts.worldType = std::atoi(argv[++i]);
        } else if (arg == "--server" && i + 1 < argc) {
            opts.autoServer = argv[++i];
        }
    }

    mc::Game game;
    game.setLaunchOptions(opts);
    if (!game.init()) {
        mc::Logger::error("MinecraftXtra failed to initialize.");
        return 1;
    }

    int exitCode = 0;
    if (smokeTest) {
        bool ok = game.runSmokeTest();
        exitCode = ok ? 0 : 2;
    } else if (!showcaseDir.empty()) {
        bool ok = game.captureShowcaseScreenshots(showcaseDir);
        exitCode = ok ? 0 : 2;
    } else {
        game.run();
    }

    game.shutdown();
    return exitCode;
}

#ifdef _WIN32
int WINAPI WinMain(HINSTANCE, HINSTANCE, LPSTR, int) {
    return main(__argc, __argv);
}
#endif
