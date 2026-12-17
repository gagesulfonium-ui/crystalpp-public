#include "gfx/GL.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <vector>

namespace cx::gl {

Api api;
static HMODULE g_opengl32 = nullptr;

namespace {

template <typename T>
void LoadProc(T& out, const char* name) {
    out = nullptr;
    if (!g_opengl32) g_opengl32 = LoadLibraryA("opengl32.dll");
    // wglGetProcAddress is authoritative for everything above GL 1.1.
    PROC proc = wglGetProcAddress(name);
    // Some drivers return small sentinel values for missing entries.
    if (proc == nullptr || proc == reinterpret_cast<PROC>(1) || proc == reinterpret_cast<PROC>(2) ||
        proc == reinterpret_cast<PROC>(3) || proc == reinterpret_cast<PROC>(-1)) {
        if (g_opengl32) proc = GetProcAddress(g_opengl32, name);
    }
    out = reinterpret_cast<T>(proc);
}

std::once_flag g_loadOnce;
bool g_loadResult = false;

bool HasExtension(const char* name) {
    if (!name || !name[0]) return false;
    if (api.GetStringi) {
        GLint count = 0;
        glGetIntegerv(0x821D /* GL_NUM_EXTENSIONS */, &count);
        for (GLint i = 0; i < count; ++i) {
            const char* ext = reinterpret_cast<const char*>(api.GetStringi(GL_EXTENSIONS, static_cast<GLuint>(i)));
            if (ext && std::strcmp(ext, name) == 0) return true;
        }
        return false;
    }
    const char* ext = reinterpret_cast<const char*>(glGetString(GL_EXTENSIONS));
    if (!ext) return false;
    const size_t len = std::strlen(name);
    const char* p = ext;
    while ((p = std::strstr(p, name)) != nullptr) {
        const bool startOk = (p == ext) || (p[-1] == ' ');
        const bool endOk = (p[len] == ' ' || p[len] == '\0');
        if (startOk && endOk) return true;
        p += len;
    }
    return false;
}

void APIENTRY DebugCallback(GLenum source, GLenum type, GLuint id, GLenum severity, GLsizei length,
                            const GLcharCX* message, const void*) {
    (void)source;
    (void)type;
    (void)id;
    (void)length;
    if (severity == 0x826B) return;  // notification
    char out[2048];
    _snprintf_s(out, sizeof(out), _TRUNCATE, "[GL] %s\n", message ? message : "");
    OutputDebugStringA(out);
}

}  // namespace

bool Api::Load() {
    std::call_once(g_loadOnce, [] {
        LoadProc(api.GenBuffers, "glGenBuffers");
        LoadProc(api.DeleteBuffers, "glDeleteBuffers");
        LoadProc(api.BindBuffer, "glBindBuffer");
        LoadProc(api.BindBufferBase, "glBindBufferBase");
        LoadProc(api.BufferData, "glBufferData");
        LoadProc(api.BufferSubData, "glBufferSubData");
        LoadProc(api.BufferStorage, "glBufferStorage");
        LoadProc(api.MapBufferRange, "glMapBufferRange");
        LoadProc(api.UnmapBuffer, "glUnmapBuffer");
        LoadProc(api.FlushMappedBufferRange, "glFlushMappedBufferRange");
        LoadProc(api.GenVertexArrays, "glGenVertexArrays");
        LoadProc(api.DeleteVertexArrays, "glDeleteVertexArrays");
        LoadProc(api.BindVertexArray, "glBindVertexArray");
        LoadProc(api.EnableVertexAttribArray, "glEnableVertexAttribArray");
        LoadProc(api.DisableVertexAttribArray, "glDisableVertexAttribArray");
        LoadProc(api.VertexAttribPointer, "glVertexAttribPointer");
        LoadProc(api.VertexAttribIPointer, "glVertexAttribIPointer");
        LoadProc(api.VertexAttribDivisor, "glVertexAttribDivisor");
        LoadProc(api.CreateShader, "glCreateShader");
        LoadProc(api.ShaderSource, "glShaderSource");
        LoadProc(api.CompileShader, "glCompileShader");
        LoadProc(api.GetShaderiv, "glGetShaderiv");
        LoadProc(api.GetShaderInfoLog, "glGetShaderInfoLog");
        LoadProc(api.DeleteShader, "glDeleteShader");
        LoadProc(api.CreateProgram, "glCreateProgram");
        LoadProc(api.AttachShader, "glAttachShader");
        LoadProc(api.DetachShader, "glDetachShader");
        LoadProc(api.LinkProgram, "glLinkProgram");
        LoadProc(api.GetProgramiv, "glGetProgramiv");
        LoadProc(api.GetProgramInfoLog, "glGetProgramInfoLog");
        LoadProc(api.DeleteProgram, "glDeleteProgram");
        LoadProc(api.UseProgram, "glUseProgram");
        LoadProc(api.GetUniformLocation, "glGetUniformLocation");
        LoadProc(api.Uniform1i, "glUniform1i");
        LoadProc(api.Uniform1ui, "glUniform1ui");
        LoadProc(api.Uniform1f, "glUniform1f");
        LoadProc(api.Uniform2f, "glUniform2f");
        LoadProc(api.Uniform3f, "glUniform3f");
        LoadProc(api.Uniform4f, "glUniform4f");
        LoadProc(api.Uniform1fv, "glUniform1fv");
        LoadProc(api.Uniform2fv, "glUniform2fv");
        LoadProc(api.Uniform3fv, "glUniform3fv");
        LoadProc(api.Uniform4fv, "glUniform4fv");
        LoadProc(api.UniformMatrix3fv, "glUniformMatrix3fv");
        LoadProc(api.UniformMatrix4fv, "glUniformMatrix4fv");
        LoadProc(api.DrawArrays, "glDrawArrays");
        LoadProc(api.DrawArraysInstanced, "glDrawArraysInstanced");
        LoadProc(api.DrawElements, "glDrawElements");
        LoadProc(api.DrawElementsInstanced, "glDrawElementsInstanced");
        LoadProc(api.ActiveTexture, "glActiveTexture");
        LoadProc(api.GenerateMipmap, "glGenerateMipmap");
        LoadProc(api.GetTexImage, "glGetTexImage");
        LoadProc(api.GenTextures, "glGenTextures");
        LoadProc(api.DeleteTextures, "glDeleteTextures");
        LoadProc(api.BindTexture, "glBindTexture");
        LoadProc(api.TexImage2D, "glTexImage2D");
        LoadProc(api.TexSubImage2D, "glTexSubImage2D");
        LoadProc(api.TexStorage2D, "glTexStorage2D");
        LoadProc(api.TexParameteri, "glTexParameteri");
        LoadProc(api.TexParameterf, "glTexParameterf");
        LoadProc(api.GenFramebuffers, "glGenFramebuffers");
        LoadProc(api.DeleteFramebuffers, "glDeleteFramebuffers");
        LoadProc(api.BindFramebuffer, "glBindFramebuffer");
        LoadProc(api.FramebufferTexture2D, "glFramebufferTexture2D");
        LoadProc(api.FramebufferRenderbuffer, "glFramebufferRenderbuffer");
        LoadProc(api.CheckFramebufferStatus, "glCheckFramebufferStatus");
        LoadProc(api.GenRenderbuffers, "glGenRenderbuffers");
        LoadProc(api.DeleteRenderbuffers, "glDeleteRenderbuffers");
        LoadProc(api.BindRenderbuffer, "glBindRenderbuffer");
        LoadProc(api.RenderbufferStorage, "glRenderbufferStorage");
        LoadProc(api.RenderbufferStorageMultisample, "glRenderbufferStorageMultisample");
        LoadProc(api.BlitFramebuffer, "glBlitFramebuffer");
        LoadProc(api.DrawBuffers, "glDrawBuffers");
        LoadProc(api.ReadBuffer, "glReadBuffer");
        LoadProc(api.GenQueries, "glGenQueries");
        LoadProc(api.DeleteQueries, "glDeleteQueries");
        LoadProc(api.BeginQuery, "glBeginQuery");
        LoadProc(api.EndQuery, "glEndQuery");
        LoadProc(api.GetQueryObjectuiv, "glGetQueryObjectuiv");
        LoadProc(api.GetQueryObjectui64v, "glGetQueryObjectui64v");
        LoadProc(api.GetInteger64v, "glGetInteger64v");
        LoadProc(api.FenceSync, "glFenceSync");
        LoadProc(api.ClientWaitSync, "glClientWaitSync");
        LoadProc(api.DeleteSync, "glDeleteSync");
        LoadProc(api.DebugMessageCallback, "glDebugMessageCallback");
        LoadProc(api.DebugMessageControl, "glDebugMessageControl");
        LoadProc(api.BlendEquation, "glBlendEquation");
        LoadProc(api.BlendEquationSeparate, "glBlendEquationSeparate");
        LoadProc(api.BlendFuncSeparate, "glBlendFuncSeparate");
        LoadProc(api.BlendColor, "glBlendColor");
        LoadProc(api.ClearDepthf, "glClearDepthf");
        LoadProc(api.PolygonMode, "glPolygonMode");
        LoadProc(api.PointSize, "glPointSize");
        LoadProc(api.GetStringi, "glGetStringi");
        LoadProc(api.ClipControl, "glClipControl");
        LoadProc(api.LineWidth, "glLineWidth");
        api.loaded = true;
    });

    api.hasTimerQuery = api.GenQueries != nullptr && api.BeginQuery != nullptr;
    if (!api.hasTimerQuery) {
        api.hasTimerQuery = HasExtension("GL_ARB_timer_query");
    }
    api.hasDebug = api.DebugMessageCallback != nullptr;
    api.hasPersistentMaps = api.BufferStorage != nullptr && api.MapBufferRange != nullptr;
    g_loadResult = api.GenBuffers != nullptr && api.CreateProgram != nullptr && api.GenVertexArrays != nullptr;
    return g_loadResult;
}

std::string ErrorString(unsigned int code) {
    switch (code) {
        case 0x0500: return "GL_INVALID_ENUM";
        case 0x0501: return "GL_INVALID_VALUE";
        case 0x0502: return "GL_INVALID_OPERATION";
        case 0x0503: return "GL_STACK_OVERFLOW";
        case 0x0504: return "GL_STACK_UNDERFLOW";
        case 0x0505: return "GL_OUT_OF_MEMORY";
        case 0x0506: return "GL_INVALID_FRAMEBUFFER_OPERATION";
        default: {
            char buffer[32];
            _snprintf_s(buffer, sizeof(buffer), _TRUNCATE, "GL error 0x%04X", code);
            return buffer;
        }
    }
}

bool CreateContext(HWND hwnd, int requestedSamples, bool debugContext, Context& out, std::string* error) {
    out = Context{};
    out.hwnd = hwnd;
    out.hdc = GetDC(hwnd);
    if (!out.hdc) {
        if (error) *error = "GetDC failed";
        return false;
    }

    PIXELFORMATDESCRIPTOR pfd{};
    pfd.nSize = sizeof(pfd);
    pfd.nVersion = 1;
    pfd.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
    pfd.iPixelType = PFD_TYPE_RGBA;
    pfd.cColorBits = 32;
    pfd.cAlphaBits = 8;
    pfd.cDepthBits = 24;
    pfd.cStencilBits = 8;
    pfd.iLayerType = PFD_MAIN_PLANE;
    auto cleanupDc = [&]() {
        if (out.hdc && hwnd) {
            ReleaseDC(hwnd, out.hdc);
            out.hdc = nullptr;
        }
    };
    const int format = ChoosePixelFormat(out.hdc, &pfd);
    if (format == 0) {
        cleanupDc();
        if (error) *error = "ChoosePixelFormat failed";
        return false;
    }
    PIXELFORMATDESCRIPTOR chosen{};
    DescribePixelFormat(out.hdc, format, sizeof(chosen), &chosen);
    if (!SetPixelFormat(out.hdc, format, &chosen)) {
        cleanupDc();
        if (error) *error = "SetPixelFormat failed";
        return false;
    }

    HGLRC legacy = wglCreateContext(out.hdc);
    if (!legacy) {
        cleanupDc();
        if (error) *error = "wglCreateContext failed";
        return false;
    }
    if (!wglMakeCurrent(out.hdc, legacy)) {
        wglDeleteContext(legacy);
        cleanupDc();
        if (error) *error = "wglMakeCurrent failed";
        return false;
    }

    auto createAttribs = reinterpret_cast<PFN_wglCreateContextAttribsARB>(wglGetProcAddress("wglCreateContextAttribsARB"));
    HGLRC core = nullptr;
    int actualSamples = 0;
    if (createAttribs) {
        // Last error left over from wglGetProcAddress probing would confuse a
        // legitimate context failure, so clear it first.
        SetLastError(0);
        int attribs[] = {
            0x2091, 4, 0x2092, 6,  // major/minor 4.6, driver may downgrade
            0x9126, 0x00000001,    // core profile
            0x2094, debugContext ? 0x00000001 : 0,  // WGL_CONTEXT_DEBUG_BIT_ARB
            0,
        };
        if (!debugContext) {
            attribs[6] = 0;
            attribs[7] = 0;
        }
        core = createAttribs(out.hdc, nullptr, attribs);
        if (!core) {
            int fallback[] = {0x2091, 4, 0x2092, 3, 0x9126, 0x00000001, 0};
            core = createAttribs(out.hdc, nullptr, fallback);
        }
        if (!core) {
            int fallback2[] = {0x2091, 3, 0x2092, 3, 0x9126, 0x00000001, 0};
            core = createAttribs(out.hdc, nullptr, fallback2);
        }
    }

    wglMakeCurrent(nullptr, nullptr);
    wglDeleteContext(legacy);
    if (!core) {
        cleanupDc();
        if (error) *error = "Could not create an OpenGL 3.3+ core context. Update the graphics driver.";
        return false;
    }
    if (!wglMakeCurrent(out.hdc, core)) {
        wglDeleteContext(core);
        cleanupDc();
        if (error) *error = "wglMakeCurrent failed for the core context";
        return false;
    }
    out.hglrc = core;
    out.valid = true;
    out.info.sampleCount = actualSamples;
    out.info.debugContext = debugContext;

    if (!api.Load()) {
        DestroyContext(out);
        if (error) *error = "Required OpenGL 4.x entry points are missing";
        return false;
    }

    auto versionString = reinterpret_cast<const char*>(glGetString(GL_VERSION));
    auto rendererString = reinterpret_cast<const char*>(glGetString(GL_RENDERER));
    auto vendorString = reinterpret_cast<const char*>(glGetString(GL_VENDOR));
    auto glslString = reinterpret_cast<const char*>(glGetString(0x8B8C));
    out.info.version = versionString ? versionString : "";
    out.info.renderer = rendererString ? rendererString : "";
    out.info.vendor = vendorString ? vendorString : "";
    out.info.glslVersion = glslString ? glslString : "";

    GLint major = 0, minor = 0;
    glGetIntegerv(0x821B, &major);
    glGetIntegerv(0x821C, &minor);
    out.info.major = major;
    out.info.minor = minor;

    out.swapInterval = reinterpret_cast<PFN_wglSwapIntervalEXT>(wglGetProcAddress("wglSwapIntervalEXT"));

    if (debugContext && out.info.debugContext && api.DebugMessageCallback) {
        api.DebugMessageCallback(DebugCallback, nullptr);
        GLenum ignoredNone = 0;
        (void)ignoredNone;
        glEnable(0x8242);  // GL_DEBUG_OUTPUT
        glEnable(0x92E0);  // GL_DEBUG_OUTPUT_SYNCHRONOUS
    }
    return true;
}

void DestroyContext(Context& context) {
    if (context.hglrc) {
        wglMakeCurrent(nullptr, nullptr);
        wglDeleteContext(context.hglrc);
        context.hglrc = nullptr;
    }
    if (context.hdc && context.hwnd) {
        ReleaseDC(context.hwnd, context.hdc);
        context.hdc = nullptr;
    }
    context.valid = false;
}

void MakeCurrent(Context& context) {
    if (context.valid && context.hdc && context.hglrc) wglMakeCurrent(context.hdc, context.hglrc);
}

void SetSwapInterval(Context& context, int interval) {
    if (context.swapInterval) context.swapInterval(interval);
}

// ---------------------------------------------------------------------- Buffer
void Buffer::Create(GLenum target) {
    Destroy();
    target_ = target;
    api.GenBuffers(1, &id_);
}

void Buffer::Destroy() {
    if (id_) {
        api.DeleteBuffers(1, &id_);
        id_ = 0;
    }
    capacity_ = 0;
}

void Buffer::Upload(const void* data, size_t bytes, GLenum usage) {
    if (!id_) Create(target_);
    Bind();
    if (bytes > 0 && bytes <= capacity_ && (usage == GL_DYNAMIC_DRAW || usage == GL_STREAM_DRAW)) {
        // Orphan the previous buffer storage so the GPU can finish reading the
        // in-flight frame without stalling the CPU on BufferSubData.
        api.BufferData(target_, static_cast<GLsizeiptrCX>(capacity_), nullptr, usage);
        if (data) {
            api.BufferSubData(target_, 0, static_cast<GLsizeiptrCX>(bytes), data);
        }
    } else {
        api.BufferData(target_, static_cast<GLsizeiptrCX>(bytes), data, usage);
        capacity_ = bytes;
    }
    api.BindBuffer(target_, 0);
}

void Buffer::UploadSub(const void* data, size_t bytes, size_t offset) {
    if (!id_ || offset + bytes > capacity_) {
        Upload(data, bytes);
        return;
    }
    Bind();
    api.BufferSubData(target_, static_cast<GLintptrCX>(offset), static_cast<GLsizeiptrCX>(bytes), data);
    api.BindBuffer(target_, 0);
}

// ------------------------------------------------------------------ VertexArray
void VertexArray::Create() {
    Destroy();
    api.GenVertexArrays(1, &id_);
}

void VertexArray::Destroy() {
    if (id_) {
        api.DeleteVertexArrays(1, &id_);
        id_ = 0;
    }
}

// -------------------------------------------------------------------- Texture2D
void Texture2D::Create(int width, int height, GLenum internalFormat, GLenum format, GLenum type,
                       const void* pixels, bool linear, bool mipmaps) {
    Destroy();
    width_ = width;
    height_ = height;
    api.GenTextures(1, &id_);
    api.BindTexture(GL_TEXTURE_2D, id_);
    api.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER,
                      mipmaps ? GL_LINEAR_MIPMAP_LINEAR : (linear ? GL_LINEAR : GL_NEAREST));
    api.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, linear ? GL_LINEAR : GL_NEAREST);
    api.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    api.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    api.TexImage2D(GL_TEXTURE_2D, 0, static_cast<GLint>(internalFormat), width, height, 0, format, type, pixels);
    if (mipmaps) api.GenerateMipmap(GL_TEXTURE_2D);
    api.BindTexture(GL_TEXTURE_2D, 0);
}

void Texture2D::CreateStorage(int width, int height, GLenum internalFormat, bool linear) {
    Destroy();
    width_ = width;
    height_ = height;
    api.GenTextures(1, &id_);
    api.BindTexture(GL_TEXTURE_2D, id_);
    api.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, linear ? GL_LINEAR : GL_NEAREST);
    api.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, linear ? GL_LINEAR : GL_NEAREST);
    api.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    api.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    api.TexStorage2D(GL_TEXTURE_2D, 1, internalFormat, width, height);
    api.BindTexture(GL_TEXTURE_2D, 0);
}

void Texture2D::Update(int x, int y, int width, int height, GLenum format, GLenum type, const void* pixels) {
    if (!id_) return;
    api.BindTexture(GL_TEXTURE_2D, id_);
    api.TexSubImage2D(GL_TEXTURE_2D, 0, x, y, width, height, format, type, pixels);
    api.BindTexture(GL_TEXTURE_2D, 0);
}

void Texture2D::Destroy() {
    if (id_) {
        api.DeleteTextures(1, &id_);
        id_ = 0;
    }
    width_ = height_ = 0;
}

void Texture2D::Bind(int unit) const {
    api.ActiveTexture(static_cast<GLenum>(GL_TEXTURE0 + unit));
    api.BindTexture(GL_TEXTURE_2D, id_);
}

// ------------------------------------------------------------------ Framebuffer
bool Framebuffer::Create(int width, int height, bool hdr, int samples, bool depth, std::string* error) {
    Destroy();
    width_ = std::max(1, width);
    height_ = std::max(1, height);
    depth_ = depth;
    samples_ = std::max(1, samples);
    multisampled_ = samples_ > 1;

    const GLenum colorFormat = hdr ? GL_RGBA16F : GL_RGBA8;

    // Resolve target: always a sampleable colour texture (+ depth texture).
    api.GenTextures(1, &colorTex_);
    api.BindTexture(GL_TEXTURE_2D, colorTex_);
    api.TexImage2D(GL_TEXTURE_2D, 0, static_cast<GLint>(colorFormat), width_, height_, 0,
                   hdr ? GL_RGBA : GL_RGBA, hdr ? GL_FLOAT : GL_UNSIGNED_BYTE, nullptr);
    api.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    api.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    api.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    api.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    api.BindTexture(GL_TEXTURE_2D, 0);

    api.GenFramebuffers(1, &resolveFbo_);
    api.BindFramebuffer(GL_FRAMEBUFFER, resolveFbo_);
    api.FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, colorTex_, 0);
    if (depth_) {
        api.GenTextures(1, &depthTex_);
        api.BindTexture(GL_TEXTURE_2D, depthTex_);
        api.TexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, width_, height_, 0, GL_DEPTH_COMPONENT,
                       GL_UNSIGNED_INT, nullptr);
        api.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        api.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        api.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        api.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        api.BindTexture(GL_TEXTURE_2D, 0);
        api.FramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, depthTex_, 0);
    }
    if (api.CheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
        if (error) *error = "resolve framebuffer incomplete";
        Destroy();
        return false;
    }

    if (multisampled_) {
        api.GenFramebuffers(1, &fbo_);
        api.BindFramebuffer(GL_FRAMEBUFFER, fbo_);
        api.GenRenderbuffers(1, &colorRbo_);
        api.BindRenderbuffer(GL_RENDERBUFFER, colorRbo_);
        api.RenderbufferStorageMultisample(GL_RENDERBUFFER, samples_, colorFormat, width_, height_);
        api.FramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, colorRbo_);
        if (depth_) {
            api.GenRenderbuffers(1, &depthRbo_);
            api.BindRenderbuffer(GL_RENDERBUFFER, depthRbo_);
            api.RenderbufferStorageMultisample(GL_RENDERBUFFER, samples_, GL_DEPTH_COMPONENT24, width_, height_);
            api.FramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, depthRbo_);
        }
        if (api.CheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
            if (error) *error = "multisample framebuffer incomplete";
            Destroy();
            return false;
        }
    } else {
        fbo_ = resolveFbo_;
    }
    api.BindFramebuffer(GL_FRAMEBUFFER, 0);
    return true;
}

bool Framebuffer::CreateSimple(int width, int height, GLenum internalFormat, bool depth) {
    Destroy();
    width_ = std::max(1, width);
    height_ = std::max(1, height);
    samples_ = 1;
    depth_ = depth;
    api.GenTextures(1, &colorTex_);
    api.BindTexture(GL_TEXTURE_2D, colorTex_);
    api.TexImage2D(GL_TEXTURE_2D, 0, static_cast<GLint>(internalFormat), width_, height_, 0, GL_RGBA,
                   internalFormat == GL_RGBA8 ? GL_UNSIGNED_BYTE : GL_FLOAT, nullptr);
    api.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    api.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    api.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    api.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    api.BindTexture(GL_TEXTURE_2D, 0);
    api.GenFramebuffers(1, &resolveFbo_);
    api.BindFramebuffer(GL_FRAMEBUFFER, resolveFbo_);
    api.FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, colorTex_, 0);
    if (depth_) {
        api.GenRenderbuffers(1, &depthRbo_);
        api.BindRenderbuffer(GL_RENDERBUFFER, depthRbo_);
        api.RenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, width_, height_);
        api.FramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, depthRbo_);
    }
    if (api.CheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
        Destroy();
        return false;
    }
    fbo_ = resolveFbo_;
    api.BindFramebuffer(GL_FRAMEBUFFER, 0);
    return true;
}

void Framebuffer::Resolve() {
    if (!multisampled_ || !fbo_ || !resolveFbo_) return;
    api.BindFramebuffer(GL_READ_FRAMEBUFFER, fbo_);
    api.BindFramebuffer(GL_DRAW_FRAMEBUFFER, resolveFbo_);
    api.BlitFramebuffer(0, 0, width_, height_, 0, 0, width_, height_, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    if (depth_ && depthTex_) {
        api.BlitFramebuffer(0, 0, width_, height_, 0, 0, width_, height_, GL_DEPTH_BUFFER_BIT, GL_NEAREST);
    }
    api.BindFramebuffer(GL_FRAMEBUFFER, 0);
}

void Framebuffer::Destroy() {
    if (colorTex_) api.DeleteTextures(1, &colorTex_);
    if (depthTex_) api.DeleteTextures(1, &depthTex_);
    if (colorRbo_) api.DeleteRenderbuffers(1, &colorRbo_);
    if (depthRbo_) api.DeleteRenderbuffers(1, &depthRbo_);
    if (fbo_ && fbo_ != resolveFbo_) api.DeleteFramebuffers(1, &fbo_);
    if (resolveFbo_) api.DeleteFramebuffers(1, &resolveFbo_);
    fbo_ = resolveFbo_ = 0;
    colorTex_ = depthTex_ = colorRbo_ = depthRbo_ = 0;
    multisampled_ = false;
}

void Framebuffer::BindDefault(int width, int height) {
    api.BindFramebuffer(GL_FRAMEBUFFER, 0);
    glViewport(0, 0, width, height);
}

// ------------------------------------------------------------------ TimerQuery
void TimerQuery::Create() {
    Destroy();
    if (!api.hasTimerQuery) return;
    api.GenQueries(1, &query_);
}

void TimerQuery::Destroy() {
    if (query_) {
        api.DeleteQueries(1, &query_);
        query_ = 0;
    }
    inFlight_ = false;
    active_ = false;
}

void TimerQuery::Begin() {
    if (!query_ || inFlight_ || active_) return;
    api.BeginQuery(GL_TIME_ELAPSED, query_);
    active_ = true;
}

void TimerQuery::End() {
    if (!active_) return;
    api.EndQuery(GL_TIME_ELAPSED);
    active_ = false;
    inFlight_ = true;
}

bool TimerQuery::Poll(double& milliseconds) {
    if (!inFlight_ || !query_) return false;
    GLuint available = 0;
    api.GetQueryObjectuiv(query_, GL_QUERY_RESULT_AVAILABLE, &available);
    if (!available) return false;
    GLuint64CX nanoseconds = 0;
    api.GetQueryObjectui64v(query_, GL_QUERY_RESULT, &nanoseconds);
    lastMs_ = static_cast<double>(nanoseconds) / 1.0e6;
    milliseconds = lastMs_;
    inFlight_ = false;
    return true;
}

void TimerQuery::Reset() {
    lastMs_ = 0.0;
    inFlight_ = false;
    active_ = false;
}

}  // namespace cx::gl
