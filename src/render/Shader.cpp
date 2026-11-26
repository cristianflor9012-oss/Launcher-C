#include "render/Shader.hpp"
#include "core/Logger.hpp"

#include <glm/gtc/type_ptr.hpp>
#include <vector>

namespace mc {

GLuint Shader::compileStage(GLenum type, const std::string& src, const std::string& debugName) {
    GLuint s = glCreateShader(type);
    const char* c = src.c_str();
    glShaderSource(s, 1, &c, nullptr);
    glCompileShader(s);

    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        GLint len = 0;
        glGetShaderiv(s, GL_INFO_LOG_LENGTH, &len);
        std::vector<char> log(static_cast<size_t>(std::max(1, len)));
        glGetShaderInfoLog(s, len, nullptr, log.data());
        Logger::error("Shader compile error (" + debugName + "): " + std::string(log.data()));
        glDeleteShader(s);
        return 0;
    }
    return s;
}

bool Shader::compile(const std::string& vertSrc, const std::string& fragSrc, const std::string& debugName) {
    destroy();
    GLuint vs = compileStage(GL_VERTEX_SHADER, vertSrc, debugName + ".vert");
    GLuint fs = compileStage(GL_FRAGMENT_SHADER, fragSrc, debugName + ".frag");
    if (!vs || !fs) {
        if (vs) glDeleteShader(vs);
        if (fs) glDeleteShader(fs);
        return false;
    }

    program_ = glCreateProgram();
    glAttachShader(program_, vs);
    glAttachShader(program_, fs);
    glLinkProgram(program_);
    glDeleteShader(vs);
    glDeleteShader(fs);

    GLint ok = 0;
    glGetProgramiv(program_, GL_LINK_STATUS, &ok);
    if (!ok) {
        GLint len = 0;
        glGetProgramiv(program_, GL_INFO_LOG_LENGTH, &len);
        std::vector<char> log(static_cast<size_t>(std::max(1, len)));
        glGetProgramInfoLog(program_, len, nullptr, log.data());
        Logger::error("Shader link error (" + debugName + "): " + std::string(log.data()));
        glDeleteProgram(program_);
        program_ = 0;
        return false;
    }
    return true;
}

void Shader::destroy() {
    if (program_ != 0) {
        glDeleteProgram(program_);
        program_ = 0;
    }
    locCache_.clear();
}

GLint Shader::getLoc(const std::string& name) const {
    auto it = locCache_.find(name);
    if (it != locCache_.end()) return it->second;
    GLint loc = glGetUniformLocation(program_, name.c_str());
    locCache_[name] = loc;
    return loc;
}

void Shader::setInt(const std::string& name, int v) const { glUniform1i(getLoc(name), v); }
void Shader::setFloat(const std::string& name, float v) const { glUniform1f(getLoc(name), v); }
void Shader::setVec2(const std::string& name, const glm::vec2& v) const { glUniform2fv(getLoc(name), 1, glm::value_ptr(v)); }
void Shader::setVec3(const std::string& name, const glm::vec3& v) const { glUniform3fv(getLoc(name), 1, glm::value_ptr(v)); }
void Shader::setVec4(const std::string& name, const glm::vec4& v) const { glUniform4fv(getLoc(name), 1, glm::value_ptr(v)); }
void Shader::setMat4(const std::string& name, const glm::mat4& m) const { glUniformMatrix4fv(getLoc(name), 1, GL_FALSE, glm::value_ptr(m)); }

} // namespace mc
