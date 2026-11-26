#pragma once

#include "render/GLPlatform.hpp"
#include <glm/glm.hpp>
#include <string>
#include <unordered_map>

namespace mc {

class Shader {
public:
    Shader() = default;
    ~Shader() { destroy(); }

    Shader(const Shader&) = delete;
    Shader& operator=(const Shader&) = delete;

    bool compile(const std::string& vertSrc, const std::string& fragSrc, const std::string& debugName = "shader");
    void destroy();

    void use() const { glUseProgram(program_); }
    GLuint id() const { return program_; }

    void setInt(const std::string& name, int v) const;
    void setFloat(const std::string& name, float v) const;
    void setVec2(const std::string& name, const glm::vec2& v) const;
    void setVec3(const std::string& name, const glm::vec3& v) const;
    void setVec4(const std::string& name, const glm::vec4& v) const;
    void setMat4(const std::string& name, const glm::mat4& m) const;

private:
    GLuint program_ = 0;
    mutable std::unordered_map<std::string, GLint> locCache_;

    GLint getLoc(const std::string& name) const;
    static GLuint compileStage(GLenum type, const std::string& src, const std::string& debugName);
};

} // namespace mc
