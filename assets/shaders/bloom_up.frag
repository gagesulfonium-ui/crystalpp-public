#version 460 core
// crystal++ — bloom upsample (blended additively into the next larger mip).

uniform sampler2D uSource;
uniform vec2 uTexel;

in vec2 vUV;
out vec4 fragColor;

void main() {
    vec2 uv = vUV;
    vec3 result = texture(uSource, uv).rgb * 0.25;
    result += texture(uSource, uv + uTexel * vec2(-1.0, 0.0)).rgb * 0.125;
    result += texture(uSource, uv + uTexel * vec2(1.0, 0.0)).rgb * 0.125;
    result += texture(uSource, uv + uTexel * vec2(0.0, -1.0)).rgb * 0.125;
    result += texture(uSource, uv + uTexel * vec2(0.0, 1.0)).rgb * 0.125;
    result += texture(uSource, uv + uTexel * vec2(-1.0, -1.0)).rgb * 0.0625;
    result += texture(uSource, uv + uTexel * vec2(1.0, -1.0)).rgb * 0.0625;
    result += texture(uSource, uv + uTexel * vec2(-1.0, 1.0)).rgb * 0.0625;
    result += texture(uSource, uv + uTexel * vec2(1.0, 1.0)).rgb * 0.0625;
    fragColor = vec4(result, 1.0);
}
