#version 460 core
// crystal++ — HDR composite: AO, bloom, ACES, studio/publication grade, vignette, grain & alpha preservation.

#include "common.glsl"

uniform sampler2D uHdr;
uniform sampler2D uBloom;
uniform sampler2D uAo;
uniform vec2 uViewport;
uniform float uExposure;
uniform float uBloomStrength;
uniform float uAoStrength;
uniform float uVignette;
uniform float uGrain;
uniform float uSaturation;
uniform float uContrast;
uniform float uTime;
uniform vec3 uGradeShadow;
uniform vec3 uGradeHighlight;
uniform int uLightBg;
uniform int uTransparentBg;

in vec2 vUV;
out vec4 fragColor;

void main() {
    vec4 hdr4 = texture(uHdr, vUV);
    if (uTransparentBg != 0 && hdr4.a <= 0.001) {
        fragColor = vec4(0.0, 0.0, 0.0, 0.0);
        return;
    }

    vec3 hdr = uTransparentBg != 0 ? (hdr4.rgb / max(hdr4.a, 0.01)) : hdr4.rgb;
    float ao = texture(uAo, vUV).r;
    vec3 bloom = texture(uBloom, vUV).rgb;

    hdr *= mix(1.0, ao, uAoStrength);
    hdr += bloom * uBloomStrength;
    hdr *= uExposure;

    // ACES filmic tone mapping.
    vec3 mapped = acesToneMap(hdr);

    // Filmic grade: crisp neutral on publication white, subtle cool/warm split on dark studio.
    vec3 shadowTint = uLightBg != 0 ? vec3(0.995, 0.998, 1.002) : uGradeShadow;
    vec3 highlightTint = uLightBg != 0 ? vec3(1.000, 1.000, 1.000) : uGradeHighlight;
    float weight = smoothstep(0.05, 0.65, luma(mapped));
    mapped *= mix(shadowTint, highlightTint, weight);

    // Contrast and saturation.
    mapped = (mapped - 0.5) * uContrast + 0.5;
    float grey = luma(mapped);
    mapped = mix(vec3(grey), mapped, uSaturation);

    // Vignette (gentle on light backgrounds, skipped on transparent cutout export).
    if (uTransparentBg == 0) {
        vec2 vc = vUV - 0.5;
        vc.x *= uViewport.x / max(uViewport.y, 1.0);
        float vignette = smoothstep(0.34, 1.08, length(vc));
        float vigStrength = uLightBg != 0 ? (uVignette * 0.14) : uVignette;
        mapped *= 1.0 - vigStrength * vignette;
    }

    // Filmic grain (off on transparent cutout export).
    if (uGrain > 0.0001 && uTransparentBg == 0) {
        float grain = hash12(gl_FragCoord.xy + fract(uTime) * 431.0) - 0.5;
        mapped += grain * uGrain * (0.16 + 0.35 * (1.0 - luma(mapped)));
    }

    mapped = clamp(linearToSrgb(max(mapped, vec3(0.0))), 0.0, 1.0);
    float outAlpha = uTransparentBg != 0 ? clamp(hdr4.a, 0.0, 1.0) : 1.0;
    fragColor = vec4(mapped, outAlpha);
}
