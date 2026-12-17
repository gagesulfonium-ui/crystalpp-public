#version 460 core
// crystal++ — screen-space capsule impostors for bonds and thin rods.

layout(location = 0) in vec2 aCorner;
layout(location = 1) in vec4 iA;      // xyz + radius (world)
layout(location = 2) in vec4 iBZa;    // xyz + atomic number of A
layout(location = 3) in uvec4 iMeta;  // za, zb, flags, reserved

uniform mat4 uViewProj;
uniform vec3 uCameraRight;
uniform vec3 uCameraUp;
uniform vec2 uViewport;
uniform float uBondScale;
uniform float uMinPixels;

out vec2 vPixA;
out vec2 vPixB;
out float vRadiusPx;
out float vDepthA;
out float vDepthB;
flat out uint vZa;
flat out uint vZb;
flat out uint vFlags;
flat out vec3 vWorldA;
flat out vec3 vWorldB;

void main() {
    vec3 a = iA.xyz;
    vec3 b = iBZa.xyz;
    float radius = max(iA.w * uBondScale, 1e-4);
    vec4 ca = uViewProj * vec4(a, 1.0);
    vec4 cb = uViewProj * vec4(b, 1.0);
    if (ca.w <= 1e-4 || cb.w <= 1e-4) {
        gl_Position = vec4(0.0, 0.0, 2.0, 1.0);
        vPixA = vPixB = vec2(0.0);
        vRadiusPx = 1.0;
        vDepthA = vDepthB = 1.0;
        vZa = iMeta.x;
        vZb = iMeta.y;
        vFlags = iMeta.z;
        vWorldA = a;
        vWorldB = b;
        return;
    }
    vec2 ndcA = ca.xy / ca.w;
    vec2 ndcB = cb.xy / cb.w;
    vec2 pixA = (ndcA * 0.5 + 0.5) * uViewport;
    vec2 pixB = (ndcB * 0.5 + 0.5) * uViewport;

    vec3 mid = (a + b) * 0.5;
    vec4 cm = uViewProj * vec4(mid, 1.0);
    vec4 cmr = uViewProj * vec4(mid + uCameraRight * radius, 1.0);
    float radiusPx = abs(cmr.x / max(cmr.w, 1e-4) - cm.x / max(cm.w, 1e-4)) * 0.5 * uViewport.x;
    radiusPx = max(radiusPx, uMinPixels);

    vec2 delta = pixB - pixA;
    float lengthPx = length(delta);
    vec2 normal = lengthPx > 1e-4 ? vec2(-delta.y, delta.x) / lengthPx : vec2(0.0, 1.0);
    float t = (aCorner.y + 1.0) * 0.5;
    vec2 pixel = mix(pixA, pixB, t) + normal * aCorner.x * (radiusPx + 1.0);
    vec2 ndc = pixel / uViewport * 2.0 - 1.0;
    float w = mix(ca.w, cb.w, t);
    gl_Position = vec4(ndc * w, mix(ca.z, cb.z, t), w);

    vPixA = pixA;
    vPixB = pixB;
    vRadiusPx = radiusPx;
    vDepthA = ca.z / ca.w;
    vDepthB = cb.z / cb.w;
    vZa = iMeta.x;
    vZb = iMeta.y;
    vFlags = iMeta.z;
    vWorldA = a;
    vWorldB = b;
}
