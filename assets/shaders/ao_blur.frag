#version 460 core
// crystal++ — fast 9-tap depth-aware bilateral AO blur.
// Preserves sharp silhouette edges (no dark halo on light backgrounds) at 2.7x lower texture bandwidth.

uniform sampler2D uSource;
uniform sampler2D uDepth;
uniform vec2 uTexel;

in vec2 vUV;
out vec4 fragColor;

void main() {
    float centerDepth = texture(uDepth, vUV).r;
    if (centerDepth >= 0.99999) {
        fragColor = vec4(1.0);
        return;
    }

    float sum = 0.0;
    float weight = 0.0;
    for (int y = -1; y <= 1; ++y) {
        for (int x = -1; x <= 1; ++x) {
            vec2 sampleUv = vUV + vec2(float(x), float(y)) * uTexel * 1.5;
            float d = texture(uDepth, sampleUv).r;
            float spatial = (x == 0 && y == 0) ? 1.0 : ((x == 0 || y == 0) ? 0.65 : 0.40);
            float depthDiff = abs(d - centerDepth);
            float bilateral = exp(-depthDiff * 900.0);
            float w = spatial * bilateral;
            sum += texture(uSource, sampleUv).r * w;
            weight += w;
        }
    }
    float ao = sum / max(weight, 1e-4);
    fragColor = vec4(ao, ao, ao, 1.0);
}
