#version 460 core
// crystal++ — UI geometry (pixel space, top-left origin).

layout(location = 0) in vec2 aPosition;
layout(location = 1) in vec2 aLocal;
layout(location = 2) in vec2 aUV;
layout(location = 3) in vec4 aColor;
layout(location = 4) in vec4 aColor2;
layout(location = 5) in vec4 aBorder;
layout(location = 6) in vec4 aParams;   // halfWidth, halfHeight, radius, borderWidth
layout(location = 7) in vec4 aParams2;  // softness, mode, gradientMode, opacity

uniform vec2 uViewport;

out vec2 vLocal;
out vec2 vUV;
out vec4 vColor;
out vec4 vColor2;
out vec4 vBorder;
out vec4 vParams;
out vec4 vParams2;

void main() {
    vLocal = aLocal;
    vUV = aUV;
    vColor = aColor;
    vColor2 = aColor2;
    vBorder = aBorder;
    vParams = aParams;
    vParams2 = aParams2;
    vec2 ndc = aPosition / uViewport * 2.0 - 1.0;
    gl_Position = vec4(ndc.x, -ndc.y, 0.0, 1.0);
}
