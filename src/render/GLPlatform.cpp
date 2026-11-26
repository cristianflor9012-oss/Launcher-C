#include "render/GLPlatform.hpp"

#ifndef __APPLE__
#include <GLFW/glfw3.h>

#define MC_GL_DEF(ret, name, args) PFN_##name##_mc mc_##name = nullptr;
MC_GL_PROC_LIST(MC_GL_DEF)
#undef MC_GL_DEF

namespace mc {

bool initGLFunctions() {
    bool ok = true;
#define MC_GL_LOAD(ret, name, args) \
    mc_##name = reinterpret_cast<PFN_##name##_mc>(glfwGetProcAddress(#name)); \
    if (!mc_##name) ok = false;
    MC_GL_PROC_LIST(MC_GL_LOAD)
#undef MC_GL_LOAD
    return ok;
}

} // namespace mc
#endif
