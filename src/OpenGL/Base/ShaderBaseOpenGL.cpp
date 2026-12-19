/*
 * Brakeza3D - 3D/2D game engine
 * Author:  Eduardo Rodríguez Álvarez
 * GitHub:  https://github.com/rzeronte/brakeza3d
 * Web:     https://brakeza.com
 * Started: 2018-09-30
 * Copyright (C) 2018-2026 Eduardo Rodríguez Álvarez
 * License: GNU General Public License v3.0 (see LICENSE)
 */

#include <fstream>
#include <sstream>
#include <vector>
#include <glm/gtc/type_ptr.hpp>
#include "../../../include/OpenGL/Base/ShaderBaseOpenGL.h"
#include "../../../include/Misc/AssetPaths.h"
#include "../../../include/Misc/Logging.h"
#include "../../../include/Misc/Tools.h"
#include "../../../include/OpenGL/ShaderPreProcessor.h"
#include "../../../include/OpenGL/GLSLPlatform.h"
#include "../../../include/Render/Profiler.h"
#include "../../../include/3D/Mesh3DAnimation.h"

ShaderBaseOpenGL::ShaderBaseOpenGL(const FilePath::VertexShaderFile &vertexFilename, const FilePath::FragmentShaderFile &fragmentFilename, bool enableFeedback)
:
    vertexFilename(vertexFilename),
    fragmentFilename(fragmentFilename),
    enableFeedback(enableFeedback)
{
}

void ShaderBaseOpenGL::PrepareBackground()
{
    ReadShaderFiles(vertexFilename, fragmentFilename);
}

void ShaderBaseOpenGL::PrepareMainThread()
{
    CompileShaderToProgramID(enableFeedback);
}

void ShaderBaseOpenGL::PrepareSync()
{
    PrepareBackground();
    PrepareMainThread();
}

ShaderBaseOpenGL::ShaderBaseOpenGL(const FilePath::VertexShaderFile &vertexFilename, bool enableFeedback)
:
    vertexFilename(vertexFilename),
    enableFeedback(enableFeedback)
{
    GLuint VertexShaderID = glCreateShader(GL_VERTEX_SHADER);

    std::string VertexShaderCode;
    std::ifstream VertexShaderStream(AssetPaths::Resolve(vertexFilename.path), std::ios::in);
    if (VertexShaderStream.is_open()){
        std::stringstream sstr;
        sstr << VertexShaderStream.rdbuf();
        VertexShaderCode = sstr.str();
        VertexShaderStream.close();
    }

    if (VertexShaderCode.empty()) {
        LOG_ERROR("[ShaderBaseOpenGL] Cannot read vertex shader file: %s", vertexFilename.c_str());
        glDeleteShader(VertexShaderID);
        return;
    }

    GLint Result = GL_FALSE;
    int InfoLogLength;

    // Compile Vertex Shader
    LOG_MESSAGE("[OpenGL] Compiling vertex shader: %s", vertexFilename.c_str());
    VertexShaderCode = GLSLPlatform::Adapt(VertexShaderCode, GLSLPlatform::Stage::Vertex);
    const char* VertexSourcePointer = VertexShaderCode.c_str();
    glShaderSource(VertexShaderID, 1, &VertexSourcePointer, nullptr);
    glCompileShader(VertexShaderID);
    glGetShaderiv(VertexShaderID, GL_COMPILE_STATUS, &Result);
    glGetShaderiv(VertexShaderID, GL_INFO_LOG_LENGTH, &InfoLogLength);
    if (Result == GL_FALSE) {
        std::vector<char> msg(InfoLogLength > 0 ? InfoLogLength + 1 : 1, '\0');
        if (InfoLogLength > 0) glGetShaderInfoLog(VertexShaderID, InfoLogLength, nullptr, &msg[0]);
        LOG_ERROR("[OpenGL] VS compilation FAILED: %s\n%s", vertexFilename.c_str(), &msg[0]);
        glDeleteShader(VertexShaderID);
        return;
    }
    if (InfoLogLength > 0) {
        std::vector<char> msg(InfoLogLength + 1);
        glGetShaderInfoLog(VertexShaderID, InfoLogLength, nullptr, &msg[0]);
        LOG_MESSAGE("[OpenGL] VS warning: %s", &msg[0]);
    }

    // Link the program
    LOG_MESSAGE("[OpenGL] Linking program...");
    GLuint ProgramID = glCreateProgram();
    glAttachShader(ProgramID, VertexShaderID);
#ifdef __EMSCRIPTEN__
    // WebGL2 no enlaza un programa sin fragment shader, aunque solo se use con transform feedback
    GLuint emptyFS = glCreateShader(GL_FRAGMENT_SHADER);
    const char *emptyFSSource = "#version 300 es\nprecision mediump float;\nout vec4 bzUnused;\nvoid main() { bzUnused = vec4(0.0); }\n";
    glShaderSource(emptyFS, 1, &emptyFSSource, nullptr);
    glCompileShader(emptyFS);
    glAttachShader(ProgramID, emptyFS);
    glDeleteShader(emptyFS);    // queda marcado; se libera con el programa
#endif

    if (enableFeedback) {
        const char* feedbackVaryings[] = {"tf_Position", "tf_Normal"};
        glTransformFeedbackVaryings(ProgramID, 2, feedbackVaryings, GL_SEPARATE_ATTRIBS);
    }

    glLinkProgram(ProgramID);
    glGetProgramiv(ProgramID, GL_LINK_STATUS, &Result);
    glGetProgramiv(ProgramID, GL_INFO_LOG_LENGTH, &InfoLogLength);
    if (Result == GL_FALSE) {
        std::vector<char> msg(InfoLogLength > 0 ? InfoLogLength + 1 : 1, '\0');
        if (InfoLogLength > 0) glGetProgramInfoLog(ProgramID, InfoLogLength, nullptr, &msg[0]);
        LOG_ERROR("[OpenGL] Program linking FAILED: %s\n%s", vertexFilename.c_str(), &msg[0]);
        glDeleteProgram(ProgramID);
        glDeleteShader(VertexShaderID);
        return;
    }
    if (InfoLogLength > 0) {
        std::vector<char> msg(InfoLogLength + 1);
        glGetProgramInfoLog(ProgramID, InfoLogLength, nullptr, &msg[0]);
        LOG_MESSAGE("[OpenGL] Linker warning: %s", &msg[0]);
    }

    glDetachShader(ProgramID, VertexShaderID);
    glDeleteShader(VertexShaderID);

    if (this->programID != 0) {
        glDeleteProgram(this->programID);
    }
    programID = ProgramID;
}

void ShaderBaseOpenGL::CompileShaderToProgramID(bool enableFeedback)
{
    if (sourceVS.empty()) {
        LOG_ERROR("[ShaderBaseOpenGL] Empty vertex source for '%s'", vertexFilename.c_str());
        return;
    }
    if (sourceFS.empty()) {
        LOG_ERROR("[ShaderBaseOpenGL] Empty fragment source for '%s'", fragmentFilename.c_str());
        return;
    }

    GLuint VertexShaderID = glCreateShader(GL_VERTEX_SHADER);
    GLuint FragmentShaderID = glCreateShader(GL_FRAGMENT_SHADER);
    GLint Result = GL_FALSE;
    int InfoLogLength;

    // Compile Vertex Shader
    LOG_MESSAGE("[OpenGL] Compiling vertex shader: %s", vertexFilename.c_str());
    const std::string platformVS = GLSLPlatform::Adapt(sourceVS, GLSLPlatform::Stage::Vertex);
    const char* VertexSourcePointer = platformVS.c_str();
    glShaderSource(VertexShaderID, 1, &VertexSourcePointer, nullptr);
    glCompileShader(VertexShaderID);
    glGetShaderiv(VertexShaderID, GL_COMPILE_STATUS, &Result);
    glGetShaderiv(VertexShaderID, GL_INFO_LOG_LENGTH, &InfoLogLength);
    if (Result == GL_FALSE) {
        std::vector<char> msg(InfoLogLength > 0 ? InfoLogLength + 1 : 1, '\0');
        if (InfoLogLength > 0) glGetShaderInfoLog(VertexShaderID, InfoLogLength, nullptr, &msg[0]);
        LOG_ERROR("[OpenGL] VS compilation FAILED: %s\n%s", vertexFilename.c_str(), &msg[0]);
        glDeleteShader(VertexShaderID);
        glDeleteShader(FragmentShaderID);
        return;
    }
    if (InfoLogLength > 0) {
        std::vector<char> msg(InfoLogLength + 1);
        glGetShaderInfoLog(VertexShaderID, InfoLogLength, nullptr, &msg[0]);
        LOG_MESSAGE("[OpenGL] VS warning: %s", &msg[0]);
    }

    // Compile Fragment Shader
    LOG_MESSAGE("[OpenGL] Compiling fragment shader: %s", fragmentFilename.c_str());
    const std::string platformFS = GLSLPlatform::Adapt(sourceFS, GLSLPlatform::Stage::Fragment);
    const char* FragmentSourcePointer = platformFS.c_str();
    glShaderSource(FragmentShaderID, 1, &FragmentSourcePointer, nullptr);
    glCompileShader(FragmentShaderID);
    glGetShaderiv(FragmentShaderID, GL_COMPILE_STATUS, &Result);
    glGetShaderiv(FragmentShaderID, GL_INFO_LOG_LENGTH, &InfoLogLength);
    if (Result == GL_FALSE) {
        std::vector<char> msg(InfoLogLength > 0 ? InfoLogLength + 1 : 1, '\0');
        if (InfoLogLength > 0) glGetShaderInfoLog(FragmentShaderID, InfoLogLength, nullptr, &msg[0]);
        LOG_ERROR("[OpenGL] FS compilation FAILED: %s\n%s", fragmentFilename.c_str(), &msg[0]);
        glDeleteShader(VertexShaderID);
        glDeleteShader(FragmentShaderID);
        return;
    }
    if (InfoLogLength > 0) {
        std::vector<char> msg(InfoLogLength + 1);
        glGetShaderInfoLog(FragmentShaderID, InfoLogLength, nullptr, &msg[0]);
        LOG_MESSAGE("[OpenGL] FS warning: %s", &msg[0]);
    }

    // Link the program
    LOG_MESSAGE("[OpenGL] Linking program...");
    GLuint ProgramID = glCreateProgram();
    glAttachShader(ProgramID, VertexShaderID);
    glAttachShader(ProgramID, FragmentShaderID);

    if (enableFeedback) {
        const char* feedbackVaryings[] = {"tf_Position"};
        glTransformFeedbackVaryings(ProgramID, 1, feedbackVaryings, GL_INTERLEAVED_ATTRIBS);
    }

    glLinkProgram(ProgramID);
    glGetProgramiv(ProgramID, GL_LINK_STATUS, &Result);
    glGetProgramiv(ProgramID, GL_INFO_LOG_LENGTH, &InfoLogLength);
    if (Result == GL_FALSE) {
        std::vector<char> msg(InfoLogLength > 0 ? InfoLogLength + 1 : 1, '\0');
        if (InfoLogLength > 0) glGetProgramInfoLog(ProgramID, InfoLogLength, nullptr, &msg[0]);
        LOG_ERROR("[OpenGL] Program linking FAILED: %s + %s\n%s", vertexFilename.c_str(), fragmentFilename.c_str(), &msg[0]);
        glDeleteProgram(ProgramID);
        glDeleteShader(VertexShaderID);
        glDeleteShader(FragmentShaderID);
        return;
    }
    if (InfoLogLength > 0) {
        std::vector<char> msg(InfoLogLength + 1);
        glGetProgramInfoLog(ProgramID, InfoLogLength, nullptr, &msg[0]);
        LOG_MESSAGE("[OpenGL] Linker warning: %s", &msg[0]);
    }

    glDetachShader(ProgramID, VertexShaderID);
    glDetachShader(ProgramID, FragmentShaderID);
    glDeleteShader(VertexShaderID);
    glDeleteShader(FragmentShaderID);

    if (this->programID != 0) {
        glDeleteProgram(this->programID);
    }
    this->programID = ProgramID;
    uniformLocationCache.clear();
    LOG_MESSAGE("[OpenGL] Program compiled OK - programID=%d  (%s)", ProgramID, vertexFilename.c_str());
}

GLint ShaderBaseOpenGL::getUniformLocation(const std::string &name) const
{
    auto it = uniformLocationCache.find(name);
    if (it != uniformLocationCache.end()) {
        return it->second;
    }
    GLint loc = glGetUniformLocation(programID, name.c_str());
    if (loc == -1) {
        LOG_ERROR("[ShaderBaseOpenGL] Uniform '%s' not found in shader program %d (%s)", name.c_str(), programID, vertexFilename.c_str());
    }
    uniformLocationCache[name] = loc;
    return loc;
}

GLuint ShaderBaseOpenGL::getProgramID() const
{
    return programID;
}

void ShaderBaseOpenGL::setBool(const std::string &name, bool value) const
{
    glUniform1i(getUniformLocation(name), static_cast<int>(value));
}
void ShaderBaseOpenGL::setBoolUniform(GLuint uniform, bool value)
{
    glUniform1i(uniform, static_cast<int>(value));
}
// ------------------------------------------------------------------------
void ShaderBaseOpenGL::setInt(const std::string &name, int value) const
{
    glUniform1i(getUniformLocation(name), value);
}
void ShaderBaseOpenGL::setIntUniform(GLuint uniform, int value)
{
    glUniform1i(uniform, value);
}
// ------------------------------------------------------------------------
void ShaderBaseOpenGL::setFloat(const std::string &name, float value) const
{
    glUniform1f(getUniformLocation(name), value);
}
void ShaderBaseOpenGL::setFloatUniform(GLuint uniform, float value)
{
    glUniform1f(uniform, value);
}
// ------------------------------------------------------------------------
void ShaderBaseOpenGL::setVec2(const std::string &name, const glm::vec2 &value) const
{
    glUniform2fv(getUniformLocation(name), 1, &value[0]);
}
void ShaderBaseOpenGL::setVec2Uniform(GLuint uniform, const glm::vec2 &value)
{
    glUniform2fv(uniform, 1, &value[0]);
}
void ShaderBaseOpenGL::setVec2(const std::string &name, float x, float y) const
{
    glUniform2f(getUniformLocation(name), x, y);
}
void ShaderBaseOpenGL::setVec2Uniform(GLuint uniform, float x, float y)
{
    glUniform2f(uniform, x, y);
}

// ------------------------------------------------------------------------
void ShaderBaseOpenGL::setVec3(const std::string &name, const glm::vec3 &value) const
{
    glUniform3fv(getUniformLocation(name), 1, &value[0]);
}
void ShaderBaseOpenGL::setVec3Uniform(GLuint uniform, const glm::vec3 &value)
{
    glUniform3fv(uniform, 1, &value[0]);
}
void ShaderBaseOpenGL::setVec3(const std::string &name, float x, float y, float z) const
{
    glUniform3f(getUniformLocation(name), x, y, z);
}
void ShaderBaseOpenGL::setVec3Uniform(GLuint uniform, float x, float y, float z)
{
    glUniform3f(uniform, x, y, z);
}

// ------------------------------------------------------------------------
void ShaderBaseOpenGL::setVec4(const std::string &name, const glm::vec4 &value) const
{
    glUniform4fv(getUniformLocation(name), 1, &value[0]);
}
void ShaderBaseOpenGL::setVec4Array(const std::string &name, const glm::vec4 *values, int count) const
{
    if (count <= 0 || values == nullptr) return;
    glUniform4fv(getUniformLocation(name), count, &values[0][0]);
}
void ShaderBaseOpenGL::setVec4Uniform(GLuint uniform, const glm::vec4 &value)
{
    glUniform4fv(uniform, 1, &value[0]);
}

void ShaderBaseOpenGL::setVec4(const std::string &name, float x, float y, float z, float w) const
{
    glUniform4f(getUniformLocation(name), x, y, z, w);
}

void ShaderBaseOpenGL::setVec4Uniform(GLuint uniform, float x, float y, float z, float w)
{
    glUniform4f(uniform, x, y, z, w);
}
// ------------------------------------------------------------------------
void ShaderBaseOpenGL::setMat2(const std::string &name, const glm::mat2 &mat) const
{
    glUniformMatrix2fv(getUniformLocation(name), 1, GL_FALSE, &mat[0][0]);
}

void ShaderBaseOpenGL::setMat2Uniform(GLuint uniform, const glm::mat2 &mat)
{
    glUniformMatrix2fv(uniform, 1, GL_FALSE, &mat[0][0]);
}
// ------------------------------------------------------------------------
void ShaderBaseOpenGL::setMat3(const std::string &name, const glm::mat3 &mat) const
{
    glUniformMatrix3fv(getUniformLocation(name), 1, GL_FALSE, &mat[0][0]);
}
void ShaderBaseOpenGL::setMat3Uniform(GLuint uniform, const glm::mat3 &mat)
{
    glUniformMatrix3fv(uniform, 1, GL_FALSE, &mat[0][0]);
}
// ------------------------------------------------------------------------
void ShaderBaseOpenGL::setMat4(const std::string &name, const glm::mat4 &mat) const
{
    glUniformMatrix4fv(getUniformLocation(name), 1, GL_FALSE, &mat[0][0]);
}
void ShaderBaseOpenGL::setMat4Array(const std::string &name, std::vector<glm::mat4> &Transforms) const
{
    glUniformMatrix4fv(getUniformLocation(name), static_cast<GLsizei>(Transforms.size()), GL_FALSE, glm::value_ptr(Transforms[0]));
}
void ShaderBaseOpenGL::setMat4ArrayUniform(GLuint uniform, const std::vector<glm::mat4> &Transforms)
{
    glUniformMatrix4fv(uniform, static_cast<GLsizei>(Transforms.size()), GL_FALSE, glm::value_ptr(Transforms[0]));
}
// ------------------------------------------------------------------------

const FilePath::VertexShaderFile& ShaderBaseOpenGL::getVertexFilename() const
{
    return vertexFilename;
}

const FilePath::FragmentShaderFile& ShaderBaseOpenGL::getFragmentFilename() const
{
    return fragmentFilename;
}

void ShaderBaseOpenGL::setVAOAttributes(GLuint vertexBuffer, GLuint uvBuffer, GLuint normalBuffer)
{
    glEnableVertexAttribArray(0);
    glBindBuffer(GL_ARRAY_BUFFER, vertexBuffer);
    glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, 0, nullptr);

    glEnableVertexAttribArray(1);
    glBindBuffer(GL_ARRAY_BUFFER, normalBuffer);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 0, nullptr);

    glEnableVertexAttribArray(2);
    glBindBuffer(GL_ARRAY_BUFFER, uvBuffer);
    glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, 0, nullptr);
}

void ShaderBaseOpenGL::setVAOBoneAttributes(GLuint vertexBoneDataBuffer, int boneIdsLocation, int weightsLocation)
{
    glEnableVertexAttribArray(boneIdsLocation);
    glBindBuffer(GL_ARRAY_BUFFER, vertexBoneDataBuffer);
    glVertexAttribIPointer(boneIdsLocation, 4, GL_INT, sizeof(VertexBoneData), (const GLvoid*)offsetof(VertexBoneData, IDs));

    glEnableVertexAttribArray(weightsLocation);
    glBindBuffer(GL_ARRAY_BUFFER, vertexBoneDataBuffer);
    glVertexAttribPointer(weightsLocation, 4, GL_FLOAT, GL_FALSE, sizeof(VertexBoneData), (const GLvoid*)offsetof(VertexBoneData, Weights));
}

void ShaderBaseOpenGL::DrawMeshGeometry(GLenum mode, GLuint indexBuffer, GLsizei indexCount, GLsizei vertexCount, const char *site)
{
    if (indexBuffer != 0) {
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, indexBuffer);
        glDrawElements(mode, indexCount, GL_UNSIGNED_INT, nullptr);
        Profiler::get()->incrementDrawCall(mode, indexCount, 1, site);
        return;
    }

    glDrawArrays(mode, 0, vertexCount);
    Profiler::get()->incrementDrawCall(mode, vertexCount, 1, site);
}

// Fase 4: mismo criterio glDrawElements/glDrawArrays que DrawMeshGeometry, versión instanciada
// para runs de 2+ entradas idénticas de la cola de opacos (ver ComponentRender::FlushOpaqueQueue).
void ShaderBaseOpenGL::DrawMeshGeometryInstanced(GLenum mode, GLuint indexBuffer, GLsizei indexCount, GLsizei vertexCount, GLsizei instanceCount, const char *site)
{
    if (indexBuffer != 0) {
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, indexBuffer);
        glDrawElementsInstanced(mode, indexCount, GL_UNSIGNED_INT, nullptr, instanceCount);
        Profiler::get()->incrementDrawCall(mode, indexCount, instanceCount, site);
        return;
    }

    glDrawArraysInstanced(mode, 0, vertexCount, instanceCount);
    Profiler::get()->incrementDrawCall(mode, vertexCount, instanceCount, site);
}

void ShaderBaseOpenGL::setMat4Uniform(GLuint uniform, const glm::mat4 &mat)
{
    glUniformMatrix4fv(uniform, 1, GL_FALSE, &mat[0][0]);
}

void ShaderBaseOpenGL::setTextureUniform(GLuint uniform, GLuint texture, int index)
{
    // GL_TEXTURE0 + index para CUALQUIER unidad: antes era una cadena de if que solo cubría 0-5, y con
    // index>=6 no cambiaba de unidad -- enganchaba la textura sobre la unidad activa anterior (la 5 =
    // shadow map direccional en LightPass) en silencio.
    glActiveTexture(GL_TEXTURE0 + index);
    glBindTexture(GL_TEXTURE_2D, texture);
    glUniform1i(uniform, index);
}

void ShaderBaseOpenGL::setTextureArrayUniform(GLuint uniform, GLuint texture, int index)
{
    // GL_TEXTURE0 + index para CUALQUIER unidad: antes era una cadena de if que solo cubría 0-5, y con
    // index>=6 no cambiaba de unidad -- enganchaba la textura sobre la unidad activa anterior (la 5 =
    // shadow map direccional en LightPass) en silencio.
    glActiveTexture(GL_TEXTURE0 + index);

    glBindTexture(GL_TEXTURE_2D_ARRAY, texture);
    glUniform1i(uniform, index);
}

void ShaderBaseOpenGL::setTexture(const std::string &name, GLuint textureID, int index) const
{
    // GL_TEXTURE0 + index para CUALQUIER unidad: antes era una cadena de if que solo cubría 0-5, y con
    // index>=6 no cambiaba de unidad -- enganchaba la textura sobre la unidad activa anterior (la 5 =
    // shadow map direccional en LightPass) en silencio.
    glActiveTexture(GL_TEXTURE0 + index);
    glBindTexture(GL_TEXTURE_2D, textureID);
    glUniform1i(getUniformLocation(name), index);
}

void ShaderBaseOpenGL::ReadShaderFiles(const FilePath::VertexShaderFile &vertexFilename, const FilePath::FragmentShaderFile &fragmentFilename)
{
    if (!Tools::FileExists(vertexFilename.c_str()) || !Tools::FileExists(fragmentFilename.c_str())) {
        LOG_ERROR("[ShaderBaseOpenGL] Cannot open shader files (%s, %s)", vertexFilename.c_str(), fragmentFilename.c_str());
        return;
    }

    const char* vsCodeRaw = Tools::ReadFile(vertexFilename);
    const char* fsCodeRaw = Tools::ReadFile(fragmentFilename);

    if (!vsCodeRaw || !fsCodeRaw) {
        LOG_ERROR("[ShaderBaseOpenGL] Failed to read shader files");
        if (vsCodeRaw) free((void*)vsCodeRaw);
        if (fsCodeRaw) free((void*)fsCodeRaw);
        return;
    }

    // Procesar includes
    std::string includeDir = Config::get()->SHADERS_FOLDER;
    sourceVS = ShaderPreprocessor::Process(std::string(vsCodeRaw), includeDir);
    sourceFS = ShaderPreprocessor::Process(std::string(fsCodeRaw), includeDir);

    // Liberar memoria
    free((void*)vsCodeRaw);
    free((void*)fsCodeRaw);
}