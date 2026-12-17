// crystal++ — GLSL programs with #include support and hot reload.
#pragma once

#include "core/Math.h"
#include "gfx/GL.h"

#include <filesystem>
#include <map>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace cx::gfx {

class Shader {
public:
    Shader() = default;
    ~Shader();
    Shader(const Shader&) = delete;
    Shader& operator=(const Shader&) = delete;

    bool Build(const std::string& displayName, const std::string& vertexSource, const std::string& fragmentSource,
               const std::string& geometrySource, std::string* error);
    void Destroy();
    void Bind() const;
    bool valid() const { return program_ != 0; }
    GLuint id() const { return program_; }
    const std::string& name() const { return name_; }

    GLint Uniform(const char* name);
    void Set(const char* name, int value);
    void Set(const char* name, unsigned int value);
    void Set(const char* name, float value);
    void Set(const char* name, const Vec2& value);
    void Set(const char* name, const Vec3& value);
    void Set(const char* name, const Vec4& value);
    void Set(const char* name, const Color& value);
    void Set(const char* name, const Mat4& value);
    void SetMat3(const char* name, const float* columnMajor9);
    void SetArray(const char* name, const float* values, int count);
    void SetArray(const char* name, const Vec3* values, int count);

private:
    GLuint program_ = 0;
    std::string name_;
    std::unordered_map<std::string, GLint> uniforms_;
};

// Owns every program used by the renderer. Sources are read from
// <exe>/shaders when available (enabling live editing) and otherwise from the
// build-embedded table.
class ShaderLibrary {
public:
    void SetAssetDirectory(const std::filesystem::path& directory);
    void UseEmbeddedOnly(bool embeddedOnly) { embeddedOnly_ = embeddedOnly; }

    bool Load(const std::string& programName, const std::string& vertexFile, const std::string& fragmentFile,
              const std::string& geometryFile = std::string(), std::string* error = nullptr);
    Shader* Get(const std::string& programName);
    const Shader* Get(const std::string& programName) const;

    bool ReloadAll(std::string* error = nullptr);
    const std::string& LastReloadError() const { return lastError_; }
    bool ReloadPending() const { return reloadPending_; }
    void RequestReload() { reloadPending_ = true; }
    void ClearReloadRequest() { reloadPending_ = false; }

    std::string ReadSource(const std::string& fileName);

private:
    struct Entry {
        std::string vertexFile;
        std::string fragmentFile;
        std::string geometryFile;
        std::unique_ptr<Shader> shader;
    };
    std::string ExpandIncludes(const std::string& fileName, int depth);
    std::filesystem::path assets_;
    std::map<std::string, Entry> entries_;
    std::string lastError_;
    bool embeddedOnly_ = false;
    bool reloadPending_ = false;
};

}  // namespace cx::gfx
