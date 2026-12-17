#version 460 core
// crystal++ — crystalline coordination polyhedra with facet specular & slab clipping.

#include "common.glsl"

struct ElementMaterial {
    vec4 color;
    vec4 gem0;
    vec4 gem1;
    vec4 misc;
};

layout(std140, binding = 0) uniform Materials {
    ElementMaterial mats[119];
} uMats;

uniform vec3 uCameraPos;
uniform float uPolyAlpha;
uniform float uTime;
uniform int uClipEnabled;
uniform vec4 uClipPlane;
uniform float uClipThickness;
uniform float uDepthCue;
uniform vec3 uFogColor;
uniform float uDepthRef;
uniform float uDepthSpan;
uniform int uLightBg;

in vec3 vWorldPos;
in vec3 vNormal;
flat in float vCenterZ;
flat in float vContact;

layout(location = 0) out vec4 fragColor;

void main() {
    if (uClipEnabled != 0) {
        float sd = dot(vWorldPos, uClipPlane.xyz) - uClipPlane.w;
        bool clipped = uClipThickness > 0.001 ? (abs(sd) > uClipThickness * 0.5) : (sd > 0.0);
        if (clipped) discard;
    }

    vec3 N = normalize(vNormal);
    vec3 V = normalize(uCameraPos - vWorldPos);
    if (dot(N, V) < 0.0) N = -N;
    float ndv = clamp(dot(N, V), 0.0, 1.0);

    int z = clamp(int(vCenterZ), 0, 118);
    vec3 base = srgbToLinear(uMats.mats[z].color.rgb);
    base = mix(base, vec3(dot(base, vec3(0.2126, 0.7152, 0.0722))), 0.20) * (uLightBg != 0 ? 0.96 : 0.92);

    const vec3 keyDir = normalize(vec3(-0.42, 0.72, 0.52));
    const vec3 fillDir = normalize(vec3(0.76, 0.14, -0.44));
    float key = max(dot(N, keyDir), 0.0);
    float fill = max(dot(N, fillDir), 0.0);
    vec3 H = normalize(keyDir + V);
    float spec = pow(max(dot(N, H), 0.0), 48.0) * 0.22;
    float rim = pow(1.0 - ndv, 2.2);

    vec3 color = base * (0.40 + 0.46 * key + 0.14 * fill) + vec3(0.95, 0.97, 1.0) * spec;
    if (uLightBg != 0) {
        color = mix(color, base * 0.65, rim * 0.25);
    } else {
        color += mix(uEnvAccent, base, 0.40) * rim * 0.34;
    }

    if (uDepthCue > 0.001) {
        float camDist = length(uCameraPos - vWorldPos);
        float depthNorm = clamp((camDist - uDepthRef) / max(uDepthSpan, 1.0), 0.0, 1.0);
        float cue = smoothstep(0.0, 1.0, depthNorm) * clamp(uDepthCue, 0.0, 1.0) * 0.55;
        color = mix(color, uFogColor, cue);
    }

    float alpha = uPolyAlpha * (0.72 + 0.42 * rim);
    fragColor = vec4(max(color, vec3(0.0)), clamp(alpha, 0.0, 1.0));
}
