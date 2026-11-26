#include "launcher/LauncherApp.hpp"
#include "core/Logger.hpp"
#include <string>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

int main(int argc, char** argv) {
    bool smokeTest = false;
    std::string captureDir;
    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "--test") smokeTest = true;
        else if (arg == "--capture-ppm" && i + 1 < argc) captureDir = argv[++i];
    }

    mc::LauncherApp app;
    if (!app.init()) {
        mc::Logger::error("C Launcher failed to initialize.");
        return 1;
    }

    int exitCode = 0;
    if (smokeTest) {
        exitCode = app.runSmokeTest() ? 0 : 2;
    } else if (!captureDir.empty()) {
        exitCode = app.capturePreviewPpm(captureDir) ? 0 : 2;
    } else {
        app.run();
    }

    app.shutdown();
    return exitCode;
}

#ifdef _WIN32
int WINAPI WinMain(HINSTANCE, HINSTANCE, LPSTR, int) {
    return main(__argc, __argv);
}
#endif
