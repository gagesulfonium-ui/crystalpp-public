// crystal++ 鈥?minimal, complete OpenGL 4.6 core loader for Windows/WGL.
#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <GL/gl.h>

#include <cstddef>
#include <cstdint>
#include <string>

namespace cx::gl {

// ---------------------------------------------------------------- constants
#ifndef GL_ARRAY_BUFFER
#define GL_ARRAY_BUFFER 0x8892
#define GL_ELEMENT_ARRAY_BUFFER 0x8893
#define GL_STATIC_DRAW 0x88E4
#define GL_DYNAMIC_DRAW 0x88E8
#define GL_STREAM_DRAW 0x88E0
#define GL_VERTEX_SHADER 0x8B31
#define GL_FRAGMENT_SHADER 0x8B30
#define GL_GEOMETRY_SHADER 0x8DD9
#define GL_COMPUTE_SHADER 0x91B9
#define GL_COMPILE_STATUS 0x8B81
#define GL_LINK_STATUS 0x8B82
#define GL_INFO_LOG_LENGTH 0x8B84
#define GL_TEXTURE0 0x84C0
#define GL_CLAMP_TO_EDGE 0x812F
#define GL_MULTISAMPLE 0x809D
#define GL_MAJOR_VERSION 0x821B
#define GL_MINOR_VERSION 0x821C
#define GL_NUM_EXTENSIONS 0x821D
#endif
#ifndef GL_TEXTURE1
#define GL_TEXTURE1 0x84C1
#define GL_TEXTURE2 0x84C2
#define GL_TEXTURE3 0x84C3
#endif
#ifndef GL_UNIFORM_BUFFER
#define GL_UNIFORM_BUFFER 0x8A11
#define GL_UNIFORM_BUFFER_BINDING 0x8A28
#endif
#ifndef GL_R8
#define GL_R8 0x8229
#define GL_RED 0x1903
#define GL_RG 0x8227
#define GL_RG8 0x822B
#define GL_R16F 0x822D
#define GL_RG16F 0x822F
#define GL_RGBA16F 0x881A
#define GL_RGBA32F 0x8814
#define GL_RGB16F 0x881B
#define GL_R11F_G11F_B10F 0x8C3A
#define GL_HALF_FLOAT 0x140B
#endif
#ifndef GL_FRAMEBUFFER
#define GL_FRAMEBUFFER 0x8D40
#define GL_DRAW_FRAMEBUFFER 0x8CA9
#define GL_READ_FRAMEBUFFER 0x8CA8
#define GL_RENDERBUFFER 0x8D41
#define GL_COLOR_ATTACHMENT0 0x8CE0
#define GL_COLOR_ATTACHMENT1 0x8CE1
#define GL_DEPTH_ATTACHMENT 0x8D00
#define GL_DEPTH_STENCIL_ATTACHMENT 0x821A
#define GL_FRAMEBUFFER_COMPLETE 0x8CD5
#define GL_MAX_SAMPLES 0x8D57
#define GL_DEPTH_COMPONENT24 0x81A6
#define GL_DEPTH_COMPONENT32F 0x8CAC
#define GL_DEPTH24_STENCIL8 0x88F0
#define GL_DEPTH_COMPONENT 0x1902
#define GL_DEPTH_STENCIL 0x84F9
#define GL_UNSIGNED_INT_24_8 0x84FA
#endif
#ifndef GL_TEXTURE_MIN_FILTER
#define GL_TEXTURE_MIN_FILTER 0x2801
#define GL_TEXTURE_MAG_FILTER 0x2800
#define GL_TEXTURE_WRAP_S 0x2802
#define GL_TEXTURE_WRAP_T 0x2803
#define GL_TEXTURE_WRAP_R 0x8072
#define GL_LINEAR 0x2601
#define GL_NEAREST 0x2600
#define GL_LINEAR_MIPMAP_LINEAR 0x2703
#define GL_LINEAR_MIPMAP_NEAREST 0x2701
#define GL_REPEAT 0x2901
#define GL_MIRRORED_REPEAT 0x8370
#endif
#ifndef GL_FUNC_ADD
#define GL_FUNC_ADD 0x8006
#define GL_FUNC_REVERSE_SUBTRACT 0x800B
#define GL_MIN 0x8007
#define GL_MAX 0x8008
#endif
#ifndef GL_SAMPLE_ALPHA_TO_COVERAGE
#define GL_SAMPLE_ALPHA_TO_COVERAGE 0x809E
#define GL_SAMPLE_COVERAGE 0x80A0
#endif
#ifndef GL_QUERY_RESULT
#define GL_QUERY_RESULT 0x8866
#define GL_QUERY_RESULT_AVAILABLE 0x8867
#define GL_TIME_ELAPSED 0x88BF
#define GL_GPU_DISJOINT 0x8FBB
#endif
#ifndef GL_SYNC_GPU_COMMANDS_COMPLETE
#define GL_SYNC_GPU_COMMANDS_COMPLETE 0x9117
#define GL_ALREADY_SIGNALED 0x911A
#define GL_TIMEOUT_EXPIRED 0x911B
#define GL_CONDITION_SATISFIED 0x911C
#define GL_WAIT_FAILED 0x911D
#define GL_SYNC_FLUSH_COMMANDS_BIT 0x00000001
#endif
#ifndef GL_TEXTURE_CUBE_MAP
#define GL_TEXTURE_CUBE_MAP 0x8513
#define GL_TEXTURE_CUBE_MAP_POSITIVE_X 0x8515
#define GL_TEXTURE_CUBE_MAP_NEGATIVE_X 0x8516
#define GL_TEXTURE_CUBE_MAP_POSITIVE_Y 0x8517
#define GL_TEXTURE_CUBE_MAP_NEGATIVE_Y 0x8518
#define GL_TEXTURE_CUBE_MAP_POSITIVE_Z 0x8519
#define GL_TEXTURE_CUBE_MAP_NEGATIVE_Z 0x851A
#endif
#ifndef GL_FRAMEBUFFER_SRGB
#define GL_FRAMEBUFFER_SRGB 0x8DB9
#endif
#ifndef GL_RED_INTEGER
#define GL_RED_INTEGER 0x8D94
#define GL_RGBA_INTEGER 0x8D99
#define GL_RGBA8 0x8058
#define GL_RGBA 0x1908
#endif
#ifndef GL_QUERY_COUNTER_BITS
#define GL_QUERY_COUNTER_BITS 0x8864
#endif
#ifndef GL_UNPACK_ROW_LENGTH
#define GL_UNPACK_ROW_LENGTH 0x0CF2
#define GL_UNPACK_SKIP_ROWS 0x0CF3
#define GL_UNPACK_SKIP_PIXELS 0x0CF4
#endif
#ifndef GL_MAX_TEXTURE_SIZE
#define GL_MAX_TEXTURE_SIZE 0x0D33
#endif
#ifndef GL_CONTEXT_FLAGS
#define GL_CONTEXT_FLAGS 0x821E
#define GL_CONTEXT_FLAG_DEBUG_BIT 0x00000002
#endif
#ifndef GL_DEPTH_BUFFER_BIT
#define GL_DEPTH_BUFFER_BIT 0x00000100
#define GL_STENCIL_BUFFER_BIT 0x00000400
#define GL_COLOR_BUFFER_BIT 0x00004000
#endif
#ifndef GL_MAP_READ_BIT
#define GL_MAP_READ_BIT 0x0001
#define GL_MAP_WRITE_BIT 0x0002
#define GL_MAP_PERSISTENT_BIT 0x0040
#define GL_MAP_COHERENT_BIT 0x0080
#define GL_MAP_INVALIDATE_BUFFER_BIT 0x0008
#define GL_MAP_UNSYNCHRONIZED_BIT 0x0020
#define GL_MAP_FLUSH_EXPLICIT_BIT 0x0010
#endif
#ifndef GL_TEXTURE_MAX_LEVEL
#define GL_TEXTURE_MAX_LEVEL 0x813D
#endif
#ifndef GL_RGB
#define GL_RGB 0x1907
#endif
#ifndef GL_BGRA
#define GL_BGRA 0x80E1
#endif

// ---------------------------------------------------------------- typedefs
typedef char GLcharCX;
typedef ptrdiff_t GLsizeiptrCX;
typedef ptrdiff_t GLintptrCX;
typedef std::uint64_t GLuint64CX;
typedef std::int64_t GLint64CX;
struct GLsyncCX;

typedef void(APIENTRY* PFN_GenBuffers)(GLsizei, GLuint*);
typedef void(APIENTRY* PFN_DeleteBuffers)(GLsizei, const GLuint*);
typedef void(APIENTRY* PFN_BindBuffer)(GLenum, GLuint);
typedef void(APIENTRY* PFN_BindBufferBase)(GLenum, GLuint, GLuint);
typedef void(APIENTRY* PFN_BufferData)(GLenum, GLsizeiptrCX, const void*, GLenum);
typedef void(APIENTRY* PFN_BufferSubData)(GLenum, GLintptrCX, GLsizeiptrCX, const void*);
typedef void(APIENTRY* PFN_BufferStorage)(GLenum, GLsizeiptrCX, const void*, GLbitfield);
typedef void*(APIENTRY* PFN_MapBufferRange)(GLenum, GLintptrCX, GLsizeiptrCX, GLbitfield);
typedef GLboolean(APIENTRY* PFN_UnmapBuffer)(GLenum);
typedef void(APIENTRY* PFN_FlushMappedBufferRange)(GLenum, GLintptrCX, GLsizeiptrCX);
typedef void(APIENTRY* PFN_GenVertexArrays)(GLsizei, GLuint*);
typedef void(APIENTRY* PFN_DeleteVertexArrays)(GLsizei, const GLuint*);
typedef void(APIENTRY* PFN_BindVertexArray)(GLuint);
typedef void(APIENTRY* PFN_EnableVertexAttribArray)(GLuint);
typedef void(APIENTRY* PFN_DisableVertexAttribArray)(GLuint);
typedef void(APIENTRY* PFN_VertexAttribPointer)(GLuint, GLint, GLenum, GLboolean, GLsizei, const void*);
typedef void(APIENTRY* PFN_VertexAttribIPointer)(GLuint, GLint, GLenum, GLsizei, const void*);
typedef void(APIENTRY* PFN_VertexAttribDivisor)(GLuint, GLuint);
typedef GLuint(APIENTRY* PFN_CreateShader)(GLenum);
typedef void(APIENTRY* PFN_ShaderSource)(GLuint, GLsizei, const GLcharCX* const*, const GLint*);
typedef void(APIENTRY* PFN_CompileShader)(GLuint);
typedef void(APIENTRY* PFN_GetShaderiv)(GLuint, GLenum, GLint*);
typedef void(APIENTRY* PFN_GetShaderInfoLog)(GLuint, GLsizei, GLsizei*, GLcharCX*);
typedef void(APIENTRY* PFN_DeleteShader)(GLuint);
typedef GLuint(APIENTRY* PFN_CreateProgram)();
typedef void(APIENTRY* PFN_AttachShader)(GLuint, GLuint);
typedef void(APIENTRY* PFN_DetachShader)(GLuint, GLuint);
typedef void(APIENTRY* PFN_LinkProgram)(GLuint);
typedef void(APIENTRY* PFN_GetProgramiv)(GLuint, GLenum, GLint*);
typedef void(APIENTRY* PFN_GetProgramInfoLog)(GLuint, GLsizei, GLsizei*, GLcharCX*);
typedef void(APIENTRY* PFN_DeleteProgram)(GLuint);
typedef void(APIENTRY* PFN_UseProgram)(GLuint);
typedef GLint(APIENTRY* PFN_GetUniformLocation)(GLuint, const GLcharCX*);
typedef void(APIENTRY* PFN_Uniform1i)(GLint, GLint);
typedef void(APIENTRY* PFN_Uniform1ui)(GLint, GLuint);
typedef void(APIENTRY* PFN_Uniform1f)(GLint, GLfloat);
typedef void(APIENTRY* PFN_Uniform2f)(GLint, GLfloat, GLfloat);
typedef void(APIENTRY* PFN_Uniform3f)(GLint, GLfloat, GLfloat, GLfloat);
typedef void(APIENTRY* PFN_Uniform4f)(GLint, GLfloat, GLfloat, GLfloat, GLfloat);
typedef void(APIENTRY* PFN_Uniform1fv)(GLint, GLsizei, const GLfloat*);
typedef void(APIENTRY* PFN_Uniform2fv)(GLint, GLsizei, const GLfloat*);
typedef void(APIENTRY* PFN_Uniform3fv)(GLint, GLsizei, const GLfloat*);
typedef void(APIENTRY* PFN_Uniform4fv)(GLint, GLsizei, const GLfloat*);
typedef void(APIENTRY* PFN_UniformMatrix3fv)(GLint, GLsizei, GLboolean, const GLfloat*);
typedef void(APIENTRY* PFN_UniformMatrix4fv)(GLint, GLsizei, GLboolean, const GLfloat*);
typedef void(APIENTRY* PFN_DrawArrays)(GLenum, GLint, GLsizei);
typedef void(APIENTRY* PFN_DrawArraysInstanced)(GLenum, GLint, GLsizei, GLsizei);
typedef void(APIENTRY* PFN_DrawElements)(GLenum, GLsizei, GLenum, const void*);
typedef void(APIENTRY* PFN_DrawElementsInstanced)(GLenum, GLsizei, GLenum, const void*, GLsizei);
typedef void(APIENTRY* PFN_ActiveTexture)(GLenum);
typedef void(APIENTRY* PFN_GenerateMipmap)(GLenum);
typedef void(APIENTRY* PFN_GetTexImage)(GLenum, GLint, GLenum, GLenum, void*);
typedef void(APIENTRY* PFN_GenTextures)(GLsizei, GLuint*);
typedef void(APIENTRY* PFN_DeleteTextures)(GLsizei, const GLuint*);
typedef void(APIENTRY* PFN_BindTexture)(GLenum, GLuint);
typedef void(APIENTRY* PFN_TexImage2D)(GLenum, GLint, GLint, GLsizei, GLsizei, GLint, GLenum, GLenum, const void*);
typedef void(APIENTRY* PFN_TexSubImage2D)(GLenum, GLint, GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, const void*);
typedef void(APIENTRY* PFN_TexStorage2D)(GLenum, GLsizei, GLenum, GLsizei, GLsizei);
typedef void(APIENTRY* PFN_TexParameteri)(GLenum, GLenum, GLint);
typedef void(APIENTRY* PFN_TexParameterf)(GLenum, GLenum, GLfloat);
typedef void(APIENTRY* PFN_GenFramebuffers)(GLsizei, GLuint*);
typedef void(APIENTRY* PFN_DeleteFramebuffers)(GLsizei, const GLuint*);
typedef void(APIENTRY* PFN_BindFramebuffer)(GLenum, GLuint);
typedef void(APIENTRY* PFN_FramebufferTexture2D)(GLenum, GLenum, GLenum, GLuint, GLint);
typedef void(APIENTRY* PFN_FramebufferRenderbuffer)(GLenum, GLenum, GLenum, GLuint);
typedef GLenum(APIENTRY* PFN_CheckFramebufferStatus)(GLenum);
typedef void(APIENTRY* PFN_GenRenderbuffers)(GLsizei, GLuint*);
typedef void(APIENTRY* PFN_DeleteRenderbuffers)(GLsizei, const GLuint*);
typedef void(APIENTRY* PFN_BindRenderbuffer)(GLenum, GLuint);
typedef void(APIENTRY* PFN_RenderbufferStorage)(GLenum, GLenum, GLsizei, GLsizei);
typedef void(APIENTRY* PFN_RenderbufferStorageMultisample)(GLenum, GLsizei, GLenum, GLsizei, GLsizei);
typedef void(APIENTRY* PFN_BlitFramebuffer)(GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLbitfield, GLenum);
typedef void(APIENTRY* PFN_DrawBuffers)(GLsizei, const GLenum*);
typedef void(APIENTRY* PFN_ReadBuffer)(GLenum);
typedef void(APIENTRY* PFN_GenQueries)(GLsizei, GLuint*);
typedef void(APIENTRY* PFN_DeleteQueries)(GLsizei, const GLuint*);
typedef void(APIENTRY* PFN_BeginQuery)(GLenum, GLuint);
typedef void(APIENTRY* PFN_EndQuery)(GLenum);
typedef void(APIENTRY* PFN_GetQueryObjectuiv)(GLuint, GLenum, GLuint*);
typedef void(APIENTRY* PFN_GetQueryObjectui64v)(GLuint, GLenum, GLuint64CX*);
typedef void(APIENTRY* PFN_GetInteger64v)(GLenum, GLint64CX*);
typedef GLsyncCX*(APIENTRY* PFN_FenceSync)(GLenum, GLbitfield);
typedef GLenum(APIENTRY* PFN_ClientWaitSync)(GLsyncCX*, GLbitfield, GLuint64CX);
typedef void(APIENTRY* PFN_DeleteSync)(GLsyncCX*);
typedef void(APIENTRY* PFN_DebugMessageCallback)(void(APIENTRY*)(GLenum, GLenum, GLuint, GLenum, GLsizei, const GLcharCX*, const void*), const void*);
typedef void(APIENTRY* PFN_DebugMessageControl)(GLenum, GLenum, GLenum, GLsizei, const GLuint*, GLboolean);
typedef void(APIENTRY* PFN_BlendEquation)(GLenum);
typedef void(APIENTRY* PFN_BlendEquationSeparate)(GLenum, GLenum);
typedef void(APIENTRY* PFN_BlendFuncSeparate)(GLenum, GLenum, GLenum, GLenum);
typedef void(APIENTRY* PFN_BlendColor)(GLfloat, GLfloat, GLfloat, GLfloat);
typedef void(APIENTRY* PFN_ClearDepthf)(GLfloat);
typedef void(APIENTRY* PFN_PolygonMode)(GLenum, GLenum);
typedef void(APIENTRY* PFN_PointSize)(GLfloat);
typedef const GLubyte*(APIENTRY* PFN_GetStringi)(GLenum, GLuint);
typedef void(APIENTRY* PFN_ClipControl)(GLenum, GLenum);
typedef void(APIENTRY* PFN_LineWidth)(GLfloat);
typedef void(APIENTRY* PFN_Clear)(GLbitfield);
typedef void(APIENTRY* PFN_ClearColor)(GLfloat, GLfloat, GLfloat, GLfloat);
typedef void(APIENTRY* PFN_Enable)(GLenum);
typedef void(APIENTRY* PFN_Disable)(GLenum);
typedef void(APIENTRY* PFN_DepthFunc)(GLenum);
typedef void(APIENTRY* PFN_DepthMask)(GLboolean);
typedef void(APIENTRY* PFN_CullFace)(GLenum);
typedef void(APIENTRY* PFN_FrontFace)(GLenum);
typedef void(APIENTRY* PFN_Viewport)(GLint, GLint, GLsizei, GLsizei);
typedef void(APIENTRY* PFN_Scissor)(GLint, GLint, GLsizei, GLsizei);
typedef void(APIENTRY* PFN_PixelStorei)(GLenum, GLint);
typedef void(APIENTRY* PFN_ReadPixels)(GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, void*);
typedef void(APIENTRY* PFN_VertexAttrib1f)(GLuint, GLfloat);
typedef void(APIENTRY* PFN_VertexAttrib4f)(GLuint, GLfloat, GLfloat, GLfloat, GLfloat);

struct Api {
    PFN_GenBuffers GenBuffers = nullptr;
    PFN_DeleteBuffers DeleteBuffers = nullptr;
    PFN_BindBuffer BindBuffer = nullptr;
    PFN_BindBufferBase BindBufferBase = nullptr;
    PFN_BufferData BufferData = nullptr;
    PFN_BufferSubData BufferSubData = nullptr;
    PFN_BufferStorage BufferStorage = nullptr;
    PFN_MapBufferRange MapBufferRange = nullptr;
    PFN_UnmapBuffer UnmapBuffer = nullptr;
    PFN_FlushMappedBufferRange FlushMappedBufferRange = nullptr;
    PFN_GenVertexArrays GenVertexArrays = nullptr;
    PFN_DeleteVertexArrays DeleteVertexArrays = nullptr;
    PFN_BindVertexArray BindVertexArray = nullptr;
    PFN_EnableVertexAttribArray EnableVertexAttribArray = nullptr;
    PFN_DisableVertexAttribArray DisableVertexAttribArray = nullptr;
    PFN_VertexAttribPointer VertexAttribPointer = nullptr;
    PFN_VertexAttribIPointer VertexAttribIPointer = nullptr;
    PFN_VertexAttribDivisor VertexAttribDivisor = nullptr;
    PFN_CreateShader CreateShader = nullptr;
    PFN_ShaderSource ShaderSource = nullptr;
    PFN_CompileShader CompileShader = nullptr;
    PFN_GetShaderiv GetShaderiv = nullptr;
    PFN_GetShaderInfoLog GetShaderInfoLog = nullptr;
    PFN_DeleteShader DeleteShader = nullptr;
    PFN_CreateProgram CreateProgram = nullptr;
    PFN_AttachShader AttachShader = nullptr;
    PFN_DetachShader DetachShader = nullptr;
    PFN_LinkProgram LinkProgram = nullptr;
    PFN_GetProgramiv GetProgramiv = nullptr;
    PFN_GetProgramInfoLog GetProgramInfoLog = nullptr;
    PFN_DeleteProgram DeleteProgram = nullptr;
    PFN_UseProgram UseProgram = nullptr;
    PFN_GetUniformLocation GetUniformLocation = nullptr;
    PFN_Uniform1i Uniform1i = nullptr;
    PFN_Uniform1ui Uniform1ui = nullptr;
    PFN_Uniform1f Uniform1f = nullptr;
    PFN_Uniform2f Uniform2f = nullptr;
    PFN_Uniform3f Uniform3f = nullptr;
    PFN_Uniform4f Uniform4f = nullptr;
    PFN_Uniform1fv Uniform1fv = nullptr;
    PFN_Uniform2fv Uniform2fv = nullptr;
    PFN_Uniform3fv Uniform3fv = nullptr;
    PFN_Uniform4fv Uniform4fv = nullptr;
    PFN_UniformMatrix3fv UniformMatrix3fv = nullptr;
    PFN_UniformMatrix4fv UniformMatrix4fv = nullptr;
    PFN_DrawArrays DrawArrays = nullptr;
    PFN_DrawArraysInstanced DrawArraysInstanced = nullptr;
    PFN_DrawElements DrawElements = nullptr;
    PFN_DrawElementsInstanced DrawElementsInstanced = nullptr;
    PFN_ActiveTexture ActiveTexture = nullptr;
    PFN_GenerateMipmap GenerateMipmap = nullptr;
    PFN_GetTexImage GetTexImage = nullptr;
    PFN_GenTextures GenTextures = nullptr;
    PFN_DeleteTextures DeleteTextures = nullptr;
    PFN_BindTexture BindTexture = nullptr;
    PFN_TexImage2D TexImage2D = nullptr;
    PFN_TexSubImage2D TexSubImage2D = nullptr;
    PFN_TexStorage2D TexStorage2D = nullptr;
    PFN_TexParameteri TexParameteri = nullptr;
    PFN_TexParameterf TexParameterf = nullptr;
    PFN_GenFramebuffers GenFramebuffers = nullptr;
    PFN_DeleteFramebuffers DeleteFramebuffers = nullptr;
    PFN_BindFramebuffer BindFramebuffer = nullptr;
    PFN_FramebufferTexture2D FramebufferTexture2D = nullptr;
    PFN_FramebufferRenderbuffer FramebufferRenderbuffer = nullptr;
    PFN_CheckFramebufferStatus CheckFramebufferStatus = nullptr;
    PFN_GenRenderbuffers GenRenderbuffers = nullptr;
    PFN_DeleteRenderbuffers DeleteRenderbuffers = nullptr;
    PFN_BindRenderbuffer BindRenderbuffer = nullptr;
    PFN_RenderbufferStorage RenderbufferStorage = nullptr;
    PFN_RenderbufferStorageMultisample RenderbufferStorageMultisample = nullptr;
    PFN_BlitFramebuffer BlitFramebuffer = nullptr;
    PFN_DrawBuffers DrawBuffers = nullptr;
    PFN_ReadBuffer ReadBuffer = nullptr;
    PFN_GenQueries GenQueries = nullptr;
    PFN_DeleteQueries DeleteQueries = nullptr;
    PFN_BeginQuery BeginQuery = nullptr;
    PFN_EndQuery EndQuery = nullptr;
    PFN_GetQueryObjectuiv GetQueryObjectuiv = nullptr;
    PFN_GetQueryObjectui64v GetQueryObjectui64v = nullptr;
    PFN_GetInteger64v GetInteger64v = nullptr;
    PFN_FenceSync FenceSync = nullptr;
    PFN_ClientWaitSync ClientWaitSync = nullptr;
    PFN_DeleteSync DeleteSync = nullptr;
    PFN_DebugMessageCallback DebugMessageCallback = nullptr;
    PFN_DebugMessageControl DebugMessageControl = nullptr;
    PFN_BlendEquation BlendEquation = nullptr;
    PFN_BlendEquationSeparate BlendEquationSeparate = nullptr;
    PFN_BlendFuncSeparate BlendFuncSeparate = nullptr;
    PFN_BlendColor BlendColor = nullptr;
    PFN_ClearDepthf ClearDepthf = nullptr;
    PFN_PolygonMode PolygonMode = nullptr;
    PFN_PointSize PointSize = nullptr;
    PFN_GetStringi GetStringi = nullptr;
    PFN_ClipControl ClipControl = nullptr;
    PFN_LineWidth LineWidth = nullptr;

    bool Load();
    bool loaded = false;
    bool hasTimerQuery = false;
    bool hasDebug = false;
    bool hasPersistentMaps = false;
};

extern Api api;

// ---------------------------------------------------------------- context
typedef HGLRC(WINAPI* PFN_wglCreateContextAttribsARB)(HDC, HGLRC, const int*);
typedef BOOL(WINAPI* PFN_wglChoosePixelFormatARB)(HDC, const int*, const FLOAT*, UINT, int*, UINT*);
typedef BOOL(WINAPI* PFN_wglSwapIntervalEXT)(int);

struct ContextInfo {
    int major = 0, minor = 0;
    int sampleCount = 0;
    std::string version;
    std::string renderer;
    std::string vendor;
    std::string glslVersion;
    bool debugContext = false;
};

struct Context {
    HWND hwnd = nullptr;
    HDC hdc = nullptr;
    HGLRC hglrc = nullptr;
    PFN_wglSwapIntervalEXT swapInterval = nullptr;
    ContextInfo info;
    bool valid = false;
};

// Creates a core-profile context (4.6 preferred, 4.3 minimum). On failure the
// error string explains what the driver reported.
bool CreateContext(HWND hwnd, int requestedSamples, bool debugContext, Context& out, std::string* error);
void DestroyContext(Context& context);
void MakeCurrent(Context& context);
void SetSwapInterval(Context& context, int interval);
std::string ErrorString(unsigned int code);

// ---------------------------------------------------------------- RAII wrappers
class Buffer {
public:
    Buffer() = default;
    ~Buffer() { Destroy(); }
    Buffer(const Buffer&) = delete;
    Buffer& operator=(const Buffer&) = delete;
    Buffer(Buffer&& other) noexcept : id_(other.id_), target_(other.target_) {
        other.id_ = 0;
    }
    Buffer& operator=(Buffer&& other) noexcept {
        if (this != &other) {
            Destroy();
            id_ = other.id_;
            target_ = other.target_;
            other.id_ = 0;
        }
        return *this;
    }
    void Create(GLenum target = GL_ARRAY_BUFFER);
    void Destroy();
    void Upload(const void* data, size_t bytes, GLenum usage = GL_DYNAMIC_DRAW);
    void UploadSub(const void* data, size_t bytes, size_t offset = 0);
    void Bind() const { api.BindBuffer(target_, id_); }
    GLuint id() const { return id_; }
    GLenum target() const { return target_; }
    size_t capacity() const { return capacity_; }

private:
    GLuint id_ = 0;
    GLenum target_ = GL_ARRAY_BUFFER;
    size_t capacity_ = 0;
};

class VertexArray {
public:
    VertexArray() = default;
    ~VertexArray() { Destroy(); }
    VertexArray(const VertexArray&) = delete;
    VertexArray& operator=(const VertexArray&) = delete;
    void Create();
    void Destroy();
    void Bind() const { api.BindVertexArray(id_); }
    GLuint id() const { return id_; }

private:
    GLuint id_ = 0;
};

class Texture2D {
public:
    Texture2D() = default;
    ~Texture2D() { Destroy(); }
    Texture2D(const Texture2D&) = delete;
    Texture2D& operator=(const Texture2D&) = delete;
    void Create(int width, int height, GLenum internalFormat, GLenum format, GLenum type,
                const void* pixels, bool linear = true, bool mipmaps = false);
    void CreateStorage(int width, int height, GLenum internalFormat, bool linear = true);
    void Update(int x, int y, int width, int height, GLenum format, GLenum type, const void* pixels);
    void Destroy();
    void Bind(int unit = 0) const;
    GLuint id() const { return id_; }
    int width() const { return width_; }
    int height() const { return height_; }

private:
    GLuint id_ = 0;
    int width_ = 0;
    int height_ = 0;
};

// Multisampled colour/depth render buffers, resolved into textures.
class Framebuffer {
public:
    Framebuffer() = default;
    ~Framebuffer() { Destroy(); }
    Framebuffer(const Framebuffer&) = delete;
    Framebuffer& operator=(const Framebuffer&) = delete;
    bool Create(int width, int height, bool hdr, int samples, bool depth, std::string* error);
    bool CreateSimple(int width, int height, GLenum internalFormat, bool depth);
    // Resolves the multisampled attachment into the readable colour texture.
    void Resolve();
    void Destroy();
    void Bind() const { api.BindFramebuffer(GL_FRAMEBUFFER, fbo_); }
    static void BindDefault(int width, int height);
    GLuint colorTexture() const { return colorTex_; }
    GLuint depthTexture() const { return depthTex_; }
    GLuint colorRenderbuffer() const { return colorRbo_; }
    GLuint depthRenderbuffer() const { return depthRbo_; }
    int width() const { return width_; }
    int height() const { return height_; }
    int samples() const { return samples_; }
    bool valid() const { return fbo_ != 0; }

private:
    GLuint fbo_ = 0;
    GLuint colorTex_ = 0;
    GLuint depthTex_ = 0;
    GLuint colorRbo_ = 0;
    GLuint depthRbo_ = 0;
    GLuint resolveFbo_ = 0;
    int width_ = 0, height_ = 0, samples_ = 0;
    bool depth_ = true;
    bool multisampled_ = false;
};

class TimerQuery {
public:
    TimerQuery() = default;
    ~TimerQuery() { Destroy(); }
    void Create();
    void Destroy();
    void Begin();
    void End();
    bool Poll(double& milliseconds);  // non-blocking; true when a result was read
    void Reset();
    double lastMs() const { return lastMs_; }
    bool active() const { return active_; }

private:
    GLuint query_ = 0;
    bool inFlight_ = false;
    bool active_ = false;
    double lastMs_ = 0.0;
};

}  // namespace cx::gl

