// crystal++ — embedded GLSL sources generated at build time.
#pragma once

namespace cx::shaders {

struct EmbeddedShader {
    const char* name;    // file name, e.g. "gem.frag"
    const char* source;  // GLSL text
};

extern const EmbeddedShader kEmbeddedShaders[];
extern const int kEmbeddedShaderCount;

}  // namespace cx::shaders
