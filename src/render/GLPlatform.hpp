#pragma once

#ifdef __APPLE__
#ifndef GL_SILENCE_DEPRECATION
#define GL_SILENCE_DEPRECATION
#endif
#include <OpenGL/gl3.h>
namespace mc {
inline bool initGLFunctions() { return true; }
} // namespace mc
#else

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

#include <GL/gl.h>
#include <cstddef>
#include <cstdint>

#ifndef APIENTRY
#define APIENTRY
#endif

using GLchar = char;
using GLsizeiptr = std::ptrdiff_t;
using GLintptr = std::ptrdiff_t;

#ifndef GL_ARRAY_BUFFER
#define GL_ARRAY_BUFFER 0x8892
#endif
#ifndef GL_STATIC_DRAW
#define GL_STATIC_DRAW 0x88E4
#endif
#ifndef GL_DYNAMIC_DRAW
#define GL_DYNAMIC_DRAW 0x88E8
#endif
#ifndef GL_STREAM_DRAW
#define GL_STREAM_DRAW 0x88E0
#endif
#ifndef GL_FRAGMENT_SHADER
#define GL_FRAGMENT_SHADER 0x8B30
#endif
#ifndef GL_VERTEX_SHADER
#define GL_VERTEX_SHADER 0x8B31
#endif
#ifndef GL_COMPILE_STATUS
#define GL_COMPILE_STATUS 0x8B81
#endif
#ifndef GL_LINK_STATUS
#define GL_LINK_STATUS 0x8B82
#endif
#ifndef GL_INFO_LOG_LENGTH
#define GL_INFO_LOG_LENGTH 0x8B84
#endif
#ifndef GL_TEXTURE0
#define GL_TEXTURE0 0x84C0
#endif
#ifndef GL_CLAMP_TO_EDGE
#define GL_CLAMP_TO_EDGE 0x812F
#endif
#ifndef GL_TEXTURE_2D_ARRAY
#define GL_TEXTURE_2D_ARRAY 0x8C1A
#endif
#ifndef GL_MAX_ARRAY_TEXTURE_LAYERS
#define GL_MAX_ARRAY_TEXTURE_LAYERS 0x88FF
#endif
#ifndef GL_TEXTURE_MAX_LEVEL
#define GL_TEXTURE_MAX_LEVEL 0x813D
#endif
#ifndef GL_RGBA8
#define GL_RGBA8 0x8058
#endif

#define MC_GL_PROC_LIST(X) \
    X(void, glActiveTexture, (GLenum texture)) \
    X(void, glTexImage3D, (GLenum target, GLint level, GLint internalformat, GLsizei width, GLsizei height, GLsizei depth, GLint border, GLenum format, GLenum type, const void* pixels)) \
    X(void, glTexSubImage3D, (GLenum target, GLint level, GLint xoffset, GLint yoffset, GLint zoffset, GLsizei width, GLsizei height, GLsizei depth, GLenum format, GLenum type, const void* pixels)) \
    X(void, glGenBuffers, (GLsizei n, GLuint* buffers)) \
    X(void, glDeleteBuffers, (GLsizei n, const GLuint* buffers)) \
    X(void, glBindBuffer, (GLenum target, GLuint buffer)) \
    X(void, glBufferData, (GLenum target, GLsizeiptr size, const void* data, GLenum usage)) \
    X(GLuint, glCreateShader, (GLenum type)) \
    X(void, glShaderSource, (GLuint shader, GLsizei count, const GLchar* const* string, const GLint* length)) \
    X(void, glCompileShader, (GLuint shader)) \
    X(void, glGetShaderiv, (GLuint shader, GLenum pname, GLint* params)) \
    X(void, glGetShaderInfoLog, (GLuint shader, GLsizei bufSize, GLsizei* length, GLchar* infoLog)) \
    X(void, glDeleteShader, (GLuint shader)) \
    X(GLuint, glCreateProgram, (void)) \
    X(void, glAttachShader, (GLuint program, GLuint shader)) \
    X(void, glLinkProgram, (GLuint program)) \
    X(void, glGetProgramiv, (GLuint program, GLenum pname, GLint* params)) \
    X(void, glGetProgramInfoLog, (GLuint program, GLsizei bufSize, GLsizei* length, GLchar* infoLog)) \
    X(void, glDeleteProgram, (GLuint program)) \
    X(void, glUseProgram, (GLuint program)) \
    X(GLint, glGetUniformLocation, (GLuint program, const GLchar* name)) \
    X(void, glUniform1f, (GLint location, GLfloat v0)) \
    X(void, glUniform1i, (GLint location, GLint v0)) \
    X(void, glUniform2fv, (GLint location, GLsizei count, const GLfloat* value)) \
    X(void, glUniform3fv, (GLint location, GLsizei count, const GLfloat* value)) \
    X(void, glUniform4fv, (GLint location, GLsizei count, const GLfloat* value)) \
    X(void, glUniformMatrix4fv, (GLint location, GLsizei count, GLboolean transpose, const GLfloat* value)) \
    X(void, glEnableVertexAttribArray, (GLuint index)) \
    X(void, glVertexAttribPointer, (GLuint index, GLint size, GLenum type, GLboolean normalized, GLsizei stride, const void* pointer)) \
    X(void, glGenVertexArrays, (GLsizei n, GLuint* arrays)) \
    X(void, glBindVertexArray, (GLuint array)) \
    X(void, glDeleteVertexArrays, (GLsizei n, const GLuint* arrays))

#define MC_GL_DECL(ret, name, args) \
    using PFN_##name##_mc = ret (APIENTRY*) args; \
    extern PFN_##name##_mc mc_##name;

MC_GL_PROC_LIST(MC_GL_DECL)
#undef MC_GL_DECL

#define glActiveTexture           mc_glActiveTexture
#define glTexImage3D              mc_glTexImage3D
#define glTexSubImage3D           mc_glTexSubImage3D
#define glGenBuffers              mc_glGenBuffers
#define glDeleteBuffers           mc_glDeleteBuffers
#define glBindBuffer              mc_glBindBuffer
#define glBufferData              mc_glBufferData
#define glCreateShader            mc_glCreateShader
#define glShaderSource            mc_glShaderSource
#define glCompileShader           mc_glCompileShader
#define glGetShaderiv             mc_glGetShaderiv
#define glGetShaderInfoLog        mc_glGetShaderInfoLog
#define glDeleteShader            mc_glDeleteShader
#define glCreateProgram           mc_glCreateProgram
#define glAttachShader            mc_glAttachShader
#define glLinkProgram             mc_glLinkProgram
#define glGetProgramiv            mc_glGetProgramiv
#define glGetProgramInfoLog       mc_glGetProgramInfoLog
#define glDeleteProgram           mc_glDeleteProgram
#define glUseProgram              mc_glUseProgram
#define glGetUniformLocation      mc_glGetUniformLocation
#define glUniform1f               mc_glUniform1f
#define glUniform1i               mc_glUniform1i
#define glUniform2fv              mc_glUniform2fv
#define glUniform3fv              mc_glUniform3fv
#define glUniform4fv              mc_glUniform4fv
#define glUniformMatrix4fv        mc_glUniformMatrix4fv
#define glEnableVertexAttribArray mc_glEnableVertexAttribArray
#define glVertexAttribPointer     mc_glVertexAttribPointer
#define glGenVertexArrays         mc_glGenVertexArrays
#define glBindVertexArray         mc_glBindVertexArray
#define glDeleteVertexArrays      mc_glDeleteVertexArrays

namespace mc {
bool initGLFunctions();
} // namespace mc

#endif
