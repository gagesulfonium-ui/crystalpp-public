#version 460 core
// crystal++ — analytic-sphere atom impostors with vertex-stage slab clipping.

layout(location = 0) in vec2 aCorner;   // [-1,1] billboard corner
layout(location = 1) in vec3 iCenter;
layout(location = 2) in float iRadius;
layout(location = 3) in uint iZ;
layout(location = 4) in uint iFlags;
layout(location = 5) in float iAo;
layout(location = 6) in float iSeed;

uniform mat4 uViewProj;
uniform vec3 uCameraRight;
uniform vec3 uCameraUp;
uniform vec2 uViewport;
uniform float uAtomScale;
uniform float uMinPixelRadius;
uniform int uClipEnabled;
uniform vec4 uClipPlane;      // (nx, ny, nz, d) where dot(n, P) = d
uniform float uClipThickness; // > 0 => slab |sd| <= thickness*0.5; <= 0 => half-space sd <= 0

flat out vec3 vCenter;
flat out float vRadius;
flat out uint vZ;
flat out uint vFlags;
out float vAo;
flat out float vSeed;

void main() {
    vec3 center = iCenter;
    float radius = iRadius * uAtomScale;
    float guardRadius = max(radius, 1e-4);

    // Vertex-stage crystal slab clipping: rejected atoms cost zero fragment work.
    if (uClipEnabled != 0) {
        float sd = dot(center, uClipPlane.xyz) - uClipPlane.w;
        bool clipped = uClipThickness > 0.001 ? (abs(sd) > uClipThickness * 0.5) : (sd > 0.0);
        if (clipped) {
            gl_Position = vec4(0.0, 0.0, 2.0, 1.0);
            vCenter = center;
            vRadius = guardRadius;
            vZ = iZ;
            vFlags = iFlags;
            vAo = iAo;
            vSeed = iSeed;
            return;
        }
    }

    vec4 clipCenter = uViewProj * vec4(center, 1.0);
    if (clipCenter.w <= 0.0) {
        gl_Position = vec4(0.0, 0.0, 2.0, 1.0);
        vCenter = center;
        vRadius = guardRadius;
        vZ = iZ;
        vFlags = iFlags;
        vAo = iAo;
        vSeed = iSeed;
        return;
    }

    vec4 clipRight = uViewProj * vec4(center + uCameraRight * radius, 1.0);
    vec4 clipUp = uViewProj * vec4(center + uCameraUp * radius, 1.0);
    vec2 ndcCenter = clipCenter.xy / clipCenter.w;
    vec2 ndcRight = clipRight.xy / max(clipRight.w, 1e-5);
    vec2 ndcUp = clipUp.xy / max(clipUp.w, 1e-5);
    vec2 halfSize = abs(ndcRight - ndcCenter) + abs(ndcUp - ndcCenter);
    halfSize *= 1.08;

    vec2 minHalf = vec2(uMinPixelRadius) / uViewport * 2.0;
    halfSize = max(halfSize, minHalf);

    vec2 ndc = ndcCenter + aCorner * halfSize;
    gl_Position = vec4(ndc * clipCenter.w, clipCenter.z, clipCenter.w);

    vCenter = center;
    vRadius = guardRadius;
    vZ = iZ;
    vFlags = iFlags;
    vAo = iAo;
    vSeed = iSeed;
}
