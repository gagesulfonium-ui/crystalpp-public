#include "gfx/Shader.h"

#include "gfx/ShaderEmbed.h"

#include <algorithm>
#include <cstring>
#include <fstream>
#include <sstream>

namespace cx::gfx {

namespace {

std::string ReadWholeFile(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return {};
    std::ostringstream buffer;
    buffer << in.rdbuf();
    std::string text = buffer.str();
    // Strip a UTF-8 BOM so the first line remains "#version ...".
    if (text.size() >= 3 && static_cast<unsigned char>(text[0]) == 0xEF &&
        static_cast<unsigned char>(text[1]) == 0xBB && static_cast<unsigned char>(text[2]) == 0xBF) {
        text.erase(0, 3);
    }
    return text;
}

GLuint CompileStage(GLenum stage, const std::string& source, const std::string& label, std::string* error) {
    GLuint shader = gl::api.CreateShader(stage);
    const char* sourcePtr = source.c_str();
    gl::api.ShaderSource(shader, 1, &sourcePtr, nullptr);
    gl::api.CompileShader(shader);
    GLint status = 0;
    gl::api.GetShaderiv(shader, GL_COMPILE_STATUS, &status);
    if (!status) {
        GLint length = 0;
        gl::api.GetShaderiv(shader, GL_INFO_LOG_LENGTH, &length);
        std::string log(static_cast<size_t>(std::max(1, length)), '\0');
        gl::api.GetShaderInfoLog(shader, length, nullptr, log.data());
        if (error) {
            *error = label + " failed to compile:\n" + log;
        }
        gl::api.DeleteShader(shader);
        return 0;
    }
    return shader;
}

}  // namespace

Shader::~Shader() { Destroy(); }

bool Shader::Build(const std::string& displayName, const std::string& vertexSource,
                   const std::string& fragmentSource, const std::string& geometrySource, std::string* error) {
    Destroy();
    name_ = displayName;
    const GLuint vs = CompileStage(GL_VERTEX_SHADER, vertexSource, displayName + ".vert", error);
    if (!vs) return false;
    const GLuint fs = CompileStage(GL_FRAGMENT_SHADER, fragmentSource, displayName + ".frag", error);
    if (!fs) {
        gl::api.DeleteShader(vs);
        return false;
    }
    GLuint gs = 0;
    if (!geometrySource.empty()) {
        gs = CompileStage(GL_GEOMETRY_SHADER, geometrySource, displayName + ".geom", error);
        if (!gs) {
            gl::api.DeleteShader(vs);
            gl::api.DeleteShader(fs);
            return false;
        }
    }
    program_ = gl::api.CreateProgram();
    gl::api.AttachShader(program_, vs);
    gl::api.AttachShader(program_, fs);
    if (gs) gl::api.AttachShader(program_, gs);
    gl::api.LinkProgram(program_);
    GLint status = 0;
    gl::api.GetProgramiv(program_, GL_LINK_STATUS, &status);
    if (!status) {
        GLint length = 0;
        gl::api.GetProgramiv(program_, GL_INFO_LOG_LENGTH, &length);
        std::string log(static_cast<size_t>(std::max(1, length)), '\0');
        gl::api.GetProgramInfoLog(program_, length, nullptr, log.data());
        if (error) *error = displayName + " failed to link:\n" + log;
        gl::api.DeleteProgram(program_);
        program_ = 0;
    }
    if (program_) {
        gl::api.DetachShader(program_, vs);
        gl::api.DetachShader(program_, fs);
        if (gs) gl::api.DetachShader(program_, gs);
    }
    gl::api.DeleteShader(vs);
    gl::api.DeleteShader(fs);
    if (gs) gl::api.DeleteShader(gs);
    uniforms_.clear();
    return program_ != 0;
}

void Shader::Destroy() {
    if (program_) {
        gl::api.DeleteProgram(program_);
        program_ = 0;
    }
    uniforms_.clear();
}

void Shader::Bind() const {
    if (program_) gl::api.UseProgram(program_);
}

GLint Shader::Uniform(const char* name) {
    if (!program_) return -1;
    auto it = uniforms_.find(name);
    if (it != uniforms_.end()) return it->second;
    const GLint location = gl::api.GetUniformLocation(program_, name);
    uniforms_.emplace(name, location);
    return location;
}

void Shader::Set(const char* name, int value) {
    const GLint loc = Uniform(name);
    if (loc >= 0) gl::api.Uniform1i(loc, value);
}
void Shader::Set(const char* name, unsigned int value) {
    const GLint loc = Uniform(name);
    if (loc >= 0) gl::api.Uniform1ui(loc, value);
}
void Shader::Set(const char* name, float value) {
    const GLint loc = Uniform(name);
    if (loc >= 0) gl::api.Uniform1f(loc, value);
}
void Shader::Set(const char* name, const Vec2& value) {
    const GLint loc = Uniform(name);
    if (loc >= 0) gl::api.Uniform2f(loc, value.x, value.y);
}
void Shader::Set(const char* name, const Vec3& value) {
    const GLint loc = Uniform(name);
    if (loc >= 0) gl::api.Uniform3f(loc, value.x, value.y, value.z);
}
void Shader::Set(const char* name, const Vec4& value) {
    const GLint loc = Uniform(name);
    if (loc >= 0) gl::api.Uniform4f(loc, value.x, value.y, value.z, value.w);
}
void Shader::Set(const char* name, const Color& value) {
    const GLint loc = Uniform(name);
    if (loc >= 0) gl::api.Uniform4f(loc, value.r, value.g, value.b, value.a);
}
void Shader::Set(const char* name, const Mat4& value) {
    const GLint loc = Uniform(name);
    if (loc >= 0) gl::api.UniformMatrix4fv(loc, 1, GL_FALSE, value.m);
}
void Shader::SetMat3(const char* name, const float* columnMajor9) {
    const GLint loc = Uniform(name);
    if (loc >= 0) gl::api.UniformMatrix3fv(loc, 1, GL_FALSE, columnMajor9);
}

void Shader::SetArray(const char* name, const float* values, int count) {
    const GLint loc = Uniform(name);
    if (loc >= 0 && count > 0) gl::api.Uniform1fv(loc, count, values);
}
void Shader::SetArray(const char* name, const Vec3* values, int count) {
    const GLint loc = Uniform(name);
    if (loc >= 0 && count > 0) gl::api.Uniform3fv(loc, count, &values[0].x);
}

// ---------------------------------------------------------------------- library
void ShaderLibrary::SetAssetDirectory(const std::filesystem::path& directory) { assets_ = directory; }

std::string ShaderLibrary::ReadSource(const std::string& fileName) {
    if (!embeddedOnly_) {
        std::filesystem::path path = assets_ / fileName;
        if (std::filesystem::exists(path)) {
            std::string text = ReadWholeFile(path);
            if (!text.empty()) return text;
        }
    }
    for (int i = 0; i < shaders::kEmbeddedShaderCount; ++i) {
        if (fileName == shaders::kEmbeddedShaders[i].name) return shaders::kEmbeddedShaders[i].source;
    }
    return {};
}

std::string ShaderLibrary::ExpandIncludes(const std::string& fileName, int depth) {
    if (depth > 8) return {};
    std::string source = ReadSource(fileName);
    if (source.empty() || source.find("#include") == std::string::npos) return source;
    std::string out;
    out.reserve(source.size() + 512);
    size_t cursor = 0;
    while (cursor < source.size()) {
        size_t lineEnd = source.find('\n', cursor);
        if (lineEnd == std::string::npos) lineEnd = source.size();
        std::string line = source.substr(cursor, lineEnd - cursor);
        const size_t includePos = line.find("#include");
        if (includePos != std::string::npos && line.find('"', includePos) != std::string::npos) {
            const size_t firstQuote = line.find('"', includePos);
            const size_t secondQuote = line.find('"', firstQuote + 1);
            if (secondQuote != std::string::npos) {
                const std::string included = line.substr(firstQuote + 1, secondQuote - firstQuote - 1);
                out += ExpandIncludes(included, depth + 1);
                out += '\n';
            }
        } else {
            out += line;
            out += '\n';
        }
        cursor = lineEnd + 1;
    }
    return out;
}

bool ShaderLibrary::Load(const std::string& programName, const std::string& vertexFile,
                         const std::string& fragmentFile, const std::string& geometryFile, std::string* error) {
    Entry entry;
    entry.vertexFile = vertexFile;
    entry.fragmentFile = fragmentFile;
    entry.geometryFile = geometryFile;
    entry.shader = std::make_unique<Shader>();
    std::string buildError;
    const bool ok = entry.shader->Build(programName, ExpandIncludes(vertexFile, 0), ExpandIncludes(fragmentFile, 0),
                                        geometryFile.empty() ? std::string() : ExpandIncludes(geometryFile, 0),
                                        &buildError);
    if (!ok) {
        if (error) *error = buildError;
        lastError_ = buildError;
        entries_[programName] = std::move(entry);
        return false;
    }
    entries_[programName] = std::move(entry);
    return true;
}

Shader* ShaderLibrary::Get(const std::string& programName) {
    auto it = entries_.find(programName);
    return it == entries_.end() ? nullptr : it->second.shader.get();
}

const Shader* ShaderLibrary::Get(const std::string& programName) const {
    auto it = entries_.find(programName);
    return it == entries_.end() ? nullptr : it->second.shader.get();
}

bool ShaderLibrary::ReloadAll(std::string* error) {
    bool allOk = true;
    std::string firstError;
    for (auto& [name, entry] : entries_) {
        auto candidate = std::make_unique<Shader>();
        std::string buildError;
        const bool ok = candidate->Build(name, ExpandIncludes(entry.vertexFile, 0),
                                         ExpandIncludes(entry.fragmentFile, 0),
                                         entry.geometryFile.empty() ? std::string()
                                                                    : ExpandIncludes(entry.geometryFile, 0),
                                         &buildError);
        if (ok) {
            entry.shader = std::move(candidate);
        } else {
            allOk = false;
            if (firstError.empty()) firstError = buildError;
        }
    }
    lastError_ = firstError;
    if (error) *error = firstError;
    return allOk;
}

}  // namespace cx::gfx

