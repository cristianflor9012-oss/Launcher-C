cmake_minimum_required(VERSION 3.20)
project(MinecraftXtra VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(APPLE AND EXISTS "/opt/homebrew")
    list(APPEND CMAKE_PREFIX_PATH "/opt/homebrew")
    set(ENV{PKG_CONFIG_PATH} "/opt/homebrew/lib/pkgconfig:/opt/homebrew/share/pkgconfig:$ENV{PKG_CONFIG_PATH}")
endif()

find_package(OpenGL REQUIRED)
find_package(ZLIB REQUIRED)

set(MCX_COMMON_LIBS OpenGL::GL ZLIB::ZLIB)
set(MCX_GAME_EXTRA_LIBS "")

# Support both vcpkg/CMake CONFIG packages (Windows MSVC) and pkg-config (macOS Homebrew / Linux / MinGW)
find_package(glfw3 CONFIG QUIET)
find_package(glm CONFIG QUIET)
find_package(nlohmann_json CONFIG QUIET)
find_package(PNG QUIET)
find_package(Vorbis CONFIG QUIET)
find_package(SDL3 CONFIG QUIET)

if(TARGET glfw AND TARGET glm::glm AND TARGET nlohmann_json::nlohmann_json AND TARGET PNG::PNG AND TARGET Vorbis::vorbisfile AND TARGET SDL3::SDL3)
    list(APPEND MCX_COMMON_LIBS glfw glm::glm nlohmann_json::nlohmann_json)
    list(APPEND MCX_GAME_EXTRA_LIBS PNG::PNG Vorbis::vorbisfile SDL3::SDL3)
else()
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(GLFW3 REQUIRED IMPORTED_TARGET glfw3)
    pkg_check_modules(GLM REQUIRED IMPORTED_TARGET glm)
    pkg_check_modules(NLOHMANN_JSON REQUIRED IMPORTED_TARGET nlohmann_json)
    pkg_check_modules(LIBPNG REQUIRED IMPORTED_TARGET libpng)
    pkg_check_modules(VORBISFILE REQUIRED IMPORTED_TARGET vorbisfile)
    pkg_check_modules(SDL3 REQUIRED IMPORTED_TARGET sdl3)
    list(APPEND MCX_COMMON_LIBS PkgConfig::GLFW3 PkgConfig::GLM PkgConfig::NLOHMANN_JSON)
    list(APPEND MCX_GAME_EXTRA_LIBS PkgConfig::LIBPNG PkgConfig::VORBISFILE PkgConfig::SDL3)
endif()

# Shared engine sources (excludes entry points and C Launcher)
file(GLOB_RECURSE ALL_SRC CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp"
)
set(ENGINE_SOURCES "")
foreach(f ${ALL_SRC})
    if(NOT f MATCHES ".*/launcher/.*" AND NOT f MATCHES ".*/main\\.cpp$")
        list(APPEND ENGINE_SOURCES "${f}")
    endif()
endforeach()

set(LAUNCHER_SOURCES
    "${CMAKE_CURRENT_SOURCE_DIR}/src/launcher/launcher_main.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/launcher/LauncherApp.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/launcher/AssetExtractor.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/world/ExternalWorldImporter.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/core/PathUtils.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/render/Shader.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/render/GLPlatform.cpp"
)

if(WIN32)
    enable_language(RC)
    list(APPEND ENGINE_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/tools/windows/c_launcher.rc")
    list(APPEND LAUNCHER_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/tools/windows/c_launcher.rc")
endif()

add_executable(MinecraftXtra WIN32 ${ENGINE_SOURCES} "${CMAKE_CURRENT_SOURCE_DIR}/src/main.cpp")
add_executable(CLauncher WIN32 ${LAUNCHER_SOURCES})
set_target_properties(CLauncher PROPERTIES OUTPUT_NAME "C Launcher")

foreach(tgt MinecraftXtra CLauncher)
    target_include_directories(${tgt} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
    target_compile_definitions(${tgt} PRIVATE
        GL_SILENCE_DEPRECATION
        GLFW_INCLUDE_NONE
        MINECRAFTXTRA_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}"
    )
    if(MSVC)
        target_compile_options(${tgt} PRIVATE /O2 /W3 /utf-8 /EHsc)
    else()
        target_compile_options(${tgt} PRIVATE -O2 -Wall -Wextra -Wno-unused-parameter -Wno-sign-conversion)
    endif()
    target_link_libraries(${tgt} PRIVATE ${MCX_COMMON_LIBS})
    if(WIN32)
        target_link_libraries(${tgt} PRIVATE ws2_32 shell32)
    endif()
endforeach()

target_link_libraries(MinecraftXtra PRIVATE ${MCX_GAME_EXTRA_LIBS})
if(APPLE OR UNIX)
    if(NOT WIN32)
        target_link_libraries(MinecraftXtra PRIVATE resolv)
    endif()
endif()
