#version 460 core
// crystal++ — satin-finished bonds rendered as screen-space capsules with slab clipping & depth cueing.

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
uniform vec3 uCameraRight;
uniform vec3 uCameraUp;
uniform float uBondSaturation;
uniform float uBoundaryAlpha;
uniform float uTime;
uniform vec3 uNeutralColor;
uniform int uColorByElement;
uniform int uClipEnabled;
uniform vec4 uClipPlane;
uniform float uClipThickness;
uniform float uDepthCue;
uniform vec3 uFogColor;
uniform float uDepthRef;
uniform float uDepthSpan;
uniform int uLightBg;

in vec2 vPixA;
in vec2 vPixB;
in float vRadiusPx;
in float vDepthA;
in float vDepthB;
flat in uint vZa;
flat in uint vZb;
flat in uint vFlags;
flat in vec3 vWorldA;
flat in vec3 vWorldB;

layout(location = 0) out vec4 fragColor;

const uint FLAG_DASH = 1u;
const uint FLAG_BOUNDARY = 2u;
const uint FLAG_HIGHLIGHT = 4u;

void main() {
    vec2 p = gl_FragCoord.xy;
    vec2 ab = vPixB - vPixA;
    float abLenSq = dot(ab, ab);
    float t = abLenSq > 1e-6 ? clamp(dot(p - vPixA, ab) / abLenSq, 0.0, 1.0) : 0.0;
    vec2 closest = vPixA + ab * t;
    float d = length(p - closest);
    float radius = max(vRadiusPx, 0.5);
    if (d > radius + 1.0) discard;

    vec3 P = mix(vWorldA, vWorldB, t);
    if (uClipEnabled != 0) {
        float sd = dot(P, uClipPlane.xyz) - uClipPlane.w;
        bool clipped = uClipThickness > 0.001 ? (abs(sd) > uClipThickness * 0.5) : (sd > 0.0);
        if (clipped) discard;
    }

    if ((vFlags & FLAG_DASH) != 0u) {
        float dash = fract(t * 7.0);
        if (dash > 0.58) discard;
    }

    float coverage = clamp(radius + 0.5 - d, 0.0, 1.0);
    float nd = clamp(d / radius, 0.0, 1.0);
    vec2 dir2 = (p - closest) / max(d, 1e-4);

    vec3 axis = normalize(vWorldB - vWorldA + vec3(0.0, 1e-6, 0.0));
    vec3 toEye = normalize(uCameraPos - P);
    vec3 screenRight = normalize(uCameraRight - axis * dot(uCameraRight, axis) + vec3(1e-5));
    vec3 screenUp = normalize(cross(axis, screenRight));
    float facing = sqrt(max(0.0, 1.0 - nd * nd));
    vec3 N = normalize(screenRight * dir2.x + screenUp * dir2.y + toEye * facing);
    vec3 V = toEye;

    vec3 colorA = uNeutralColor;
    vec3 colorB = uNeutralColor;
    if (uColorByElement != 0) {
        colorA = srgbToLinear(uMats.mats[clamp(int(vZa), 0, 118)].color.rgb);
        colorB = srgbToLinear(uMats.mats[clamp(int(vZb), 0, 118)].color.rgb);
    }
    // Crisp half-bond split like CrystalMaker (sharp smooth transition at midpoint).
    vec3 base = mix(colorA, colorB, smoothstep(0.42, 0.58, t));
    base = mix(vec3(luma(base)), base, clamp(uBondSaturation, 0.0, 1.0)) * (uLightBg != 0 ? 0.85 : 0.80);
    if ((vFlags & FLAG_HIGHLIGHT) != 0u) base = mix(base, vec3(0.95, 0.78, 0.42), 0.55);

    const vec3 keyDir = normalize(vec3(-0.42, 0.58, 0.70));
    const vec3 fillDir = normalize(vec3(0.74, 0.10, 0.38));
    float ndl = max(dot(N, keyDir), 0.0);
    float ndf = max(dot(N, fillDir), 0.0);
    float ndv = clamp(dot(N, V), 0.0, 1.0);
    vec3 halfDir = normalize(keyDir + V);
    float spec = pow(max(dot(N, halfDir), 0.0), 42.0) * 0.18;
    float fres = pow(1.0 - ndv, 3.6);

    float contact = smoothstep(0.0, 0.035, t) * smoothstep(0.0, 0.035, 1.0 - t);
    float baseAmb = uLightBg != 0 ? 0.52 : 0.44;
    vec3 color = base * (baseAmb + 0.62 * ndl + 0.18 * ndf) * mix(0.86, 1.0, contact);
    color += vec3(0.94, 0.96, 1.0) * spec * contact;
    if (uLightBg == 0) {
        color += vec3(0.10, 0.13, 0.18) * fres * 0.14;
    }

    if (uDepthCue > 0.001) {
        float camDist = length(uCameraPos - P);
        float depthNorm = clamp((camDist - uDepthRef) / max(uDepthSpan, 1.0), 0.0, 1.0);
        float cue = smoothstep(0.0, 1.0, depthNorm) * clamp(uDepthCue, 0.0, 1.0) * 0.62;
        color = mix(color, uFogColor, cue);
    }

    float alpha = coverage;
    if ((vFlags & FLAG_BOUNDARY) != 0u) {
        color *= 0.78;
        alpha *= uBoundaryAlpha;
    }
    fragColor = vec4(max(color, vec3(0.0)), alpha);
}
