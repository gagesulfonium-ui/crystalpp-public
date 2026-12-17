#version 460 core
// crystal++ — signed-distance UI shader: fills, gradients, borders, shadows,
// glass blur and glyph rendering, all in one pass.

uniform sampler2D uAtlas;
uniform sampler2D uBackdrop;
uniform vec2 uViewport;
uniform vec4 uBackdropRect;

in vec2 vLocal;
in vec2 vUV;
in vec4 vColor;
in vec4 vColor2;
in vec4 vBorder;
in vec4 vParams;
in vec4 vParams2;

layout(location = 0) out vec4 fragColor;

const int MODE_FILL = 0;
const int MODE_TEXT = 1;
const int MODE_SHADOW = 2;
const int MODE_GLASS = 3;
const int MODE_SOLID = 4;
const int MODE_DEBUG_ATLAS = 5;

float sdRoundBox(vec2 p, vec2 halfSize, float radius) {
    vec2 q = abs(p) - halfSize + vec2(radius);
    return length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - radius;
}

void main() {
    const int mode = int(vParams2.y + 0.5);
    const float opacity = vParams2.w;

    if (mode == MODE_TEXT) {
        float mask = texture(uAtlas, vUV).r;
        float alpha = mask * vColor.a * opacity;
        if (alpha < 0.002) discard;
        vec3 color = mix(vColor.rgb, vColor2.rgb, clamp(vUV.y, 0.0, 1.0));
        fragColor = vec4(color, alpha);
        return;
    }

    if (mode == MODE_SOLID) {
        fragColor = vec4(vColor.rgb, vColor.a * opacity);
        return;
    }

    if (mode == MODE_DEBUG_ATLAS) {
        float value = texture(uAtlas, vUV).r;
        fragColor = vec4(vec3(value), 1.0);
        return;
    }

    float d = sdRoundBox(vLocal, vParams.xy, max(vParams.z, 0.0));
    float softness = max(vParams2.x, 0.5);

    if (mode == MODE_SHADOW) {
        float alpha = 1.0 - smoothstep(-softness * 0.25, softness, d);
        alpha = alpha * alpha;
        fragColor = vec4(vBorder.rgb, alpha * vBorder.a * opacity);
        return;
    }

    if (mode == MODE_GLASS) {
        vec2 uv = (gl_FragCoord.xy - uBackdropRect.xy) / uBackdropRect.zw;
        uv = clamp(uv, 0.0, 1.0);
        vec2 texel = vParams2.x / uBackdropRect.zw;
        vec3 blurred = texture(uBackdrop, uv).rgb * 0.20;
        blurred += texture(uBackdrop, uv + vec2(texel.x, 0.0)).rgb * 0.10;
        blurred += texture(uBackdrop, uv - vec2(texel.x, 0.0)).rgb * 0.10;
        blurred += texture(uBackdrop, uv + vec2(0.0, texel.y)).rgb * 0.10;
        blurred += texture(uBackdrop, uv - vec2(0.0, texel.y)).rgb * 0.10;
        blurred += texture(uBackdrop, uv + texel * 0.7).rgb * 0.10;
        blurred += texture(uBackdrop, uv - texel * 0.7).rgb * 0.10;
        blurred += texture(uBackdrop, uv + vec2(texel.x, -texel.y) * 0.7).rgb * 0.10;
        blurred += texture(uBackdrop, uv + vec2(-texel.x, texel.y) * 0.7).rgb * 0.10;

        vec3 tinted = mix(blurred, vColor.rgb, vColor.a);
        float aa = 1.0;
        float inside = 1.0 - smoothstep(-aa, aa, d);
        if (inside < 0.002) discard;
        // Inner top highlight and bottom shade give the panel a subtle bevel.
        float ty = clamp((vLocal.y / max(vParams.y, 1.0)) * 0.5 + 0.5, 0.0, 1.0);
        tinted += vec3(0.018, 0.024, 0.032) * (1.0 - ty);
        float borderBand = smoothstep(-1.0, 1.0, d + max(vParams.w, 0.0)) * (1.0 - smoothstep(-1.0, 1.0, d));
        tinted = mix(tinted, vBorder.rgb, borderBand * 0.85);
        fragColor = vec4(tinted, inside * opacity);
        return;
    }

    // Fill with optional gradient and border.
    float aa = max(fwidth(d) * 0.9, 0.35);
    float inside = 1.0 - smoothstep(-aa, aa, d);
    if (inside < 0.002) discard;
    float ty = clamp((vLocal.y / max(vParams.y, 1.0)) * 0.5 + 0.5, 0.0, 1.0);
    vec3 fill = mix(vColor.rgb, vColor2.rgb, vParams2.z > 0.5 ? ty : 0.0);
    float fillAlpha = mix(vColor.a, vColor2.a, vParams2.z > 0.5 ? ty : 0.0);
    vec3 color = fill;
    float alpha = fillAlpha;
    if (vParams.w > 0.01) {
        float inner = 1.0 - smoothstep(-aa, aa, d + vParams.w);
        float band = clamp(inside - inner, 0.0, 1.0);
        color = mix(color, vBorder.rgb, band);
        alpha = mix(alpha, vBorder.a, band);
    }
    fragColor = vec4(color, alpha * inside * opacity);
}
