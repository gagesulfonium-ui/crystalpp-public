#version 460 core
// crystal++ — final present pass with optional subtle sharpening.

uniform sampler2D uSource;
uniform vec2 uTexel;
uniform float uSharpen;

in vec2 vUV;
out vec4 fragColor;

void main() {
    vec3 color = texture(uSource, vUV).rgb;
    if (uSharpen > 0.001) {
        vec3 north = texture(uSource, vUV + vec2(0.0, uTexel.y)).rgb;
        vec3 south = texture(uSource, vUV - vec2(0.0, uTexel.y)).rgb;
        vec3 east = texture(uSource, vUV + vec2(uTexel.x, 0.0)).rgb;
        vec3 west = texture(uSource, vUV - vec2(uTexel.x, 0.0)).rgb;
        vec3 blur = (north + south + east + west) * 0.25;
        color = mix(color, color * 2.0 - blur, uSharpen);
    }
    fragColor = vec4(clamp(color, 0.0, 1.0), 1.0);
}
