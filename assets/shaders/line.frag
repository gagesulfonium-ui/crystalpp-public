#version 460 core
// crystal++ — anti-aliased line fragments with dash support and depth bias.

uniform float uDepthBias;
uniform float uGlowStrength;

in vec2 vPixA;
in vec2 vPixB;
in float vHalfWidth;
in float vDepthA;
in float vDepthB;
in vec4 vColA;
in vec4 vColB;
flat in uint vFlags;
flat in float vDashCount;
flat in float vDashDuty;

layout(location = 0) out vec4 fragColor;

const uint FLAG_DASH = 1u;

void main() {
    vec2 p = gl_FragCoord.xy;
    vec2 ab = vPixB - vPixA;
    float abLenSq = dot(ab, ab);
    float t = abLenSq > 1e-6 ? clamp(dot(p - vPixA, ab) / abLenSq, 0.0, 1.0) : 0.0;
    vec2 closest = vPixA + ab * t;
    float d = length(p - closest);
    if (d > vHalfWidth + 1.0) discard;

    if ((vFlags & FLAG_DASH) != 0u && vDashCount > 0.5) {
        float dash = fract(t * vDashCount);
        if (dash > max(0.12, vDashDuty)) discard;
    }

    float coverage = clamp(vHalfWidth + 0.5 - d, 0.0, 1.0);
    float edge = 1.0 - clamp(d / max(vHalfWidth, 0.5), 0.0, 1.0);
    vec4 color = mix(vColA, vColB, t);
    float glow = pow(edge, 2.2) * 0.06 * uGlowStrength;
    color.rgb *= (0.88 + 0.12 * edge + glow);
    color.a *= coverage;

    gl_FragDepth = clamp(mix(vDepthA, vDepthB, t) * 0.5 + 0.5 + uDepthBias, 0.0, 1.0);
    fragColor = color;
}
