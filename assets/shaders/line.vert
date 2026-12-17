#version 460 core
// crystal++ — thick anti-aliased line impostors (cell edges, axes, measurements).

layout(location = 0) in vec2 aCorner;
layout(location = 1) in vec4 iA;    // xyz + width in pixels
layout(location = 2) in vec4 iB;    // xyz + unused
layout(location = 3) in vec4 iColA;
layout(location = 4) in vec4 iColB;
layout(location = 5) in uvec4 iMeta;  // flags, dashCount, dashDuty(0..1 as uint percent), spare

uniform mat4 uViewProj;
uniform vec2 uViewport;

out vec2 vPixA;
out vec2 vPixB;
out float vHalfWidth;
out float vDepthA;
out float vDepthB;
out vec4 vColA;
out vec4 vColB;
flat out uint vFlags;
flat out float vDashCount;
flat out float vDashDuty;

void main() {
    vec3 a = iA.xyz;
    vec3 b = iB.xyz;
    float widthPx = max(iA.w, 0.6);
    vec4 ca = uViewProj * vec4(a, 1.0);
    vec4 cb = uViewProj * vec4(b, 1.0);
    if (ca.w <= 1e-4 || cb.w <= 1e-4) {
        gl_Position = vec4(0.0, 0.0, 2.0, 1.0);
        vPixA = vPixB = vec2(0.0);
        vHalfWidth = 0.5;
        vDepthA = vDepthB = 1.0;
        vColA = iColA;
        vColB = iColB;
        vFlags = iMeta.x;
        vDashCount = float(iMeta.y);
        vDashDuty = float(iMeta.z) / 100.0;
        return;
    }
    vec2 pixA = (ca.xy / ca.w * 0.5 + 0.5) * uViewport;
    vec2 pixB = (cb.xy / cb.w * 0.5 + 0.5) * uViewport;
    vec2 delta = pixB - pixA;
    float len = length(delta);
    vec2 normal = len > 1e-4 ? vec2(-delta.y, delta.x) / len : vec2(0.0, 1.0);
    float halfWidth = widthPx * 0.5;
    float t = (aCorner.y + 1.0) * 0.5;
    vec2 pixel = mix(pixA, pixB, t) + normal * aCorner.x * (halfWidth + 0.75);
    vec2 ndc = pixel / uViewport * 2.0 - 1.0;
    float w = mix(ca.w, cb.w, t);
    gl_Position = vec4(ndc * w, mix(ca.z, cb.z, t), w);

    vPixA = pixA;
    vPixB = pixB;
    vHalfWidth = halfWidth;
    vDepthA = ca.z / ca.w;
    vDepthB = cb.z / cb.w;
    vColA = iColA;
    vColB = iColB;
    vFlags = iMeta.x;
    vDashCount = float(iMeta.y);
    vDashDuty = float(iMeta.z) / 100.0;
}
