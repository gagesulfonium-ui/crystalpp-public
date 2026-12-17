#version 460 core
// crystal++ — HDR bloom prefilter + downsample.

#include "common.glsl"

uniform sampler2D uSource;
uniform vec2 uTexel;        // 1 / source resolution
uniform float uThreshold;
uniform float uKnee;

in vec2 vUV;
out vec4 fragColor;

vec3 prefilter(vec3 c) {
    float brightness = max(c.r, max(c.g, c.b));
    float knee = max(uKnee, 1e-4);
    float soft = clamp(brightness - uThreshold + knee, 0.0, 2.0 * knee);
    soft = soft * soft / (4.0 * knee);
    float contribution = max(soft, brightness - uThreshold) / max(brightness, 1e-4);
    return c * contribution;
}

void main() {
    vec2 uv = vUV;
    // 9-tap tent for a stable downsample.
    vec3 result = texture(uSource, uv).rgb * 0.25;
    result += texture(uSource, uv + uTexel * vec2(-1.0, -1.0)).rgb * 0.125;
    result += texture(uSource, uv + uTexel * vec2(1.0, -1.0)).rgb * 0.125;
    result += texture(uSource, uv + uTexel * vec2(-1.0, 1.0)).rgb * 0.125;
    result += texture(uSource, uv + uTexel * vec2(1.0, 1.0)).rgb * 0.125;
    result += texture(uSource, uv + uTexel * vec2(-2.0, 0.0)).rgb * 0.0625;
    result += texture(uSource, uv + uTexel * vec2(2.0, 0.0)).rgb * 0.0625;
    result += texture(uSource, uv + uTexel * vec2(0.0, -2.0)).rgb * 0.0625;
    result += texture(uSource, uv + uTexel * vec2(0.0, 2.0)).rgb * 0.0625;
    fragColor = vec4(prefilter(max(result, vec3(0.0))), 1.0);
}
