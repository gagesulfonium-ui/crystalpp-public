#version 460 core
// crystal++ — translucent Miller lattice plane shading with subtle grid sheen.

#include "common.glsl"

uniform vec3 uCameraPos;
uniform int uLightBg;

in vec3 vWorldPos;
in vec3 vNormal;
in vec4 vColor;

layout(location = 0) out vec4 fragColor;

void main() {
    vec3 N = normalize(vNormal);
    vec3 V = normalize(uCameraPos - vWorldPos);
    if (dot(N, V) < 0.0) N = -N;
    float ndv = clamp(dot(N, V), 0.0, 1.0);
    float fresnel = pow(1.0 - ndv, 2.0);

    // Subtle plane-aligned hatch lines so plane tilt reads clearly in 3D.
    vec3 ref = abs(N.x) < 0.8 ? vec3(1.0, 0.0, 0.0) : vec3(0.0, 1.0, 0.0);
    vec3 u = normalize(cross(N, ref));
    vec3 v = cross(N, u);
    vec2 p2 = vec2(dot(vWorldPos, u), dot(vWorldPos, v)) * 0.65;
    vec2 g = abs(fract(p2) - 0.5);
    float hatch = 1.0 - smoothstep(0.0, 0.045, min(g.x, g.y));

    vec3 base = srgbToLinear(vColor.rgb);
    const vec3 keyDir = normalize(vec3(-0.42, 0.72, 0.52));
    float key = 0.55 + 0.45 * max(dot(N, keyDir), 0.0);
    vec3 col = base * key + (uLightBg != 0 ? -base * 0.12 : vec3(0.18, 0.28, 0.34)) * (hatch * 0.35 + fresnel * 0.45);
    float alpha = clamp(vColor.a * (0.85 + 0.35 * fresnel + 0.20 * hatch), 0.04, 0.85);
    fragColor = vec4(max(col, vec3(0.0)), alpha);
}
