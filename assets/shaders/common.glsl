// crystal++ — shared GLSL helpers (included by other shaders, no #version here).
// Studio environment, noise, colour management and material utilities.

const float PI = 3.14159265359;
const float INV_PI = 0.31830988618;

// ------------------------------------------------------------------ hashing
float hash11(float p) {
    p = fract(p * 0.1031);
    p *= p + 33.33;
    p *= p + p;
    return fract(p);
}

float hash12(vec2 p) {
    vec3 p3 = fract(vec3(p.xyx) * 0.1031);
    p3 += dot(p3, p3.yzx + 33.33);
    return fract((p3.x + p3.y) * p3.z);
}

float hash13(vec3 p3) {
    p3 = fract(p3 * 0.1031);
    p3 += dot(p3, p3.zyx + 31.32);
    return fract((p3.x + p3.y) * p3.z);
}

vec3 hash33(vec3 p3) {
    p3 = fract(p3 * vec3(0.1031, 0.1030, 0.0973));
    p3 += dot(p3, p3.yxz + 33.33);
    return fract((p3.xxy + p3.yxx) * p3.zyx);
}

// ------------------------------------------------------------------ noise
float valueNoise(vec3 p) {
    vec3 i = floor(p);
    vec3 f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    float n000 = hash13(i + vec3(0.0, 0.0, 0.0));
    float n100 = hash13(i + vec3(1.0, 0.0, 0.0));
    float n010 = hash13(i + vec3(0.0, 1.0, 0.0));
    float n110 = hash13(i + vec3(1.0, 1.0, 0.0));
    float n001 = hash13(i + vec3(0.0, 0.0, 1.0));
    float n101 = hash13(i + vec3(1.0, 0.0, 1.0));
    float n011 = hash13(i + vec3(0.0, 1.0, 1.0));
    float n111 = hash13(i + vec3(1.0, 1.0, 1.0));
    float nx00 = mix(n000, n100, f.x);
    float nx10 = mix(n010, n110, f.x);
    float nx01 = mix(n001, n101, f.x);
    float nx11 = mix(n011, n111, f.x);
    float nxy0 = mix(nx00, nx10, f.y);
    float nxy1 = mix(nx01, nx11, f.y);
    return mix(nxy0, nxy1, f.z);
}

float fbm3(vec3 p) {
    float total = 0.0;
    float amplitude = 0.5;
    for (int i = 0; i < 4; ++i) {
        total += valueNoise(p) * amplitude;
        p *= 2.02;
        amplitude *= 0.5;
    }
    return total;
}

// ------------------------------------------------------------------ colour
vec3 srgbToLinear(vec3 c) {
    return mix(c / 12.92, pow((c + 0.055) / 1.055, vec3(2.4)), step(0.04045, c));
}

vec3 linearToSrgb(vec3 c) {
    c = max(c, vec3(0.0));
    return mix(c * 12.92, 1.055 * pow(c, vec3(1.0 / 2.4)) - 0.055, step(0.0031308, c));
}

float luma(vec3 c) { return dot(c, vec3(0.2126, 0.7152, 0.0722)); }

// ACES filmic approximation (Narkowicz 2016) with a gentle contrast lift.
vec3 acesToneMap(vec3 x) {
    const float a = 2.51;
    const float b = 0.03;
    const float c = 2.43;
    const float d = 0.59;
    const float e = 0.14;
    return clamp((x * (a * x + b)) / (x * (c * x + d) + e), 0.0, 1.0);
}

// ------------------------------------------------------------------ BRDF
float distributionGGX(float ndh, float roughness) {
    float a = roughness * roughness;
    float a2 = a * a;
    float d = ndh * ndh * (a2 - 1.0) + 1.0;
    return a2 / max(PI * d * d, 1e-6);
}

float fresnelSchlick(float cosTheta, float f0) {
    return f0 + (1.0 - f0) * pow(clamp(1.0 - cosTheta, 0.0, 1.0), 5.0);
}

// ------------------------------------------------------------------ environment
uniform vec3 uEnvTop;
uniform vec3 uEnvHorizon;
uniform vec3 uEnvBottom;
uniform vec3 uEnvAccent;

// A near-rectangular area light projected onto the sphere of directions. This
// produces the crisp window-shaped reflections that make polished stones read
// as gems rather than as plastic balls.
float rectLight(vec3 dir, vec3 centerDir, vec3 upHint, vec2 halfAngles, float softness) {
    vec3 c = normalize(centerDir);
    float facing = dot(dir, c);
    if (facing <= 0.02) return 0.0;
    vec3 u = normalize(cross(normalize(upHint), c));
    vec3 v = cross(c, u);
    vec2 p = vec2(dot(dir, u), dot(dir, v)) / facing;
    float sx = 1.0 - smoothstep(halfAngles.x - softness, halfAngles.x + softness, abs(p.x));
    float sy = 1.0 - smoothstep(halfAngles.y - softness, halfAngles.y + softness, abs(p.y));
    return sx * sy;
}

// A very soft angular light: cosA is the dot product with the light direction.
float softbox(float cosA, float size, float roughness) {
    float softness = 1.0 + roughness * 3.2;
    float edge = 1.0 - size * softness;
    return smoothstep(edge, min(edge + 0.16 + 0.42 * roughness, 0.999), cosA);
}

vec3 studioEnvironment(vec3 dir, float roughness) {
    float y = dir.y;
    // Deep studio base: near-black with a cool slate horizon.
    vec3 col = mix(uEnvHorizon * 1.40, uEnvTop * 1.75, smoothstep(-0.10, 0.72, y));
    col = mix(col, uEnvBottom * 1.20, 1.0 - smoothstep(-0.65, 0.0, y));
    col += uEnvAccent * exp(-abs(y) * 15.0) * 0.16;

    const vec3 up = vec3(0.0, 1.0, 0.0);
    // Key softbox: large warm window upper-left.
    float key = rectLight(dir, vec3(-0.45, 0.74, 0.52), up, vec2(0.34, 0.24) + roughness * 0.35,
                         0.018 + roughness * 0.30);
    col += vec3(1.0, 0.955, 0.900) * key * 3.4;

    // Slim cool strip from the right/back: the signature gem highlight.
    float strip = rectLight(dir, vec3(0.88, 0.10, -0.46), up, vec2(0.022, 0.50) + roughness * 0.30,
                            0.010 + roughness * 0.22);
    col += uEnvAccent * strip * 7.5;

    // Thin warm strip behind-left.
    float strip2 = rectLight(dir, vec3(-0.55, 0.35, -0.76), up, vec2(0.020, 0.34) + roughness * 0.28,
                             0.010 + roughness * 0.20);
    col += vec3(1.0, 0.82, 0.62) * strip2 * 3.6;

    // Broad frontal fill so the camera-facing hemisphere is not black.
    float fill = softbox(dot(dir, normalize(vec3(0.10, -0.30, 0.95))), 0.70, roughness);
    col += vec3(0.95, 0.86, 0.78) * fill * 0.20;

    // Small warm bounce card low-left.
    float bounce = rectLight(dir, vec3(-0.62, -0.32, 0.72), up, vec2(0.18, 0.10) + roughness * 0.25,
                             0.02 + roughness * 0.25);
    col += vec3(1.0, 0.72, 0.48) * bounce * 2.0;

    // Dark cards: high-contrast bands make refraction through the stone readable.
    float card = softbox(dot(dir, normalize(vec3(0.58, -0.12, 0.80))), 0.50, roughness);
    col *= 1.0 - 0.62 * card;
    float card2 = softbox(dot(dir, normalize(vec3(-0.30, -0.55, -0.78))), 0.42, roughness);
    col *= 1.0 - 0.45 * card2;

    return max(col, vec3(0.0));
}
// Rough reflections are approximated by blending towards the environment's
// average radiance.
vec3 envReflection(vec3 dir, float roughness) {
    vec3 sharp = studioEnvironment(dir, roughness);
    vec3 average = (uEnvTop + uEnvHorizon + uEnvBottom) * 0.40 + uEnvAccent * 0.14 + vec3(0.075);
    return mix(sharp, average, clamp(roughness * 1.5, 0.0, 0.95));
}
// ------------------------------------------------------------------ misc
float bayer4(vec2 fragCoord) {
    int x = int(mod(fragCoord.x, 4.0));
    int y = int(mod(fragCoord.y, 4.0));
    const float matrix[16] = float[16](
        0.0, 8.0, 2.0, 10.0,
        12.0, 4.0, 14.0, 6.0,
        3.0, 11.0, 1.0, 9.0,
        15.0, 7.0, 13.0, 5.0);
    return matrix[y * 4 + x] / 16.0;
}

// Ray/sphere intersection; returns (nearT, farT) and whether it hit.
bool intersectSphere(vec3 rayOrigin, vec3 rayDir, vec3 center, float radius, out float tNear, out float tFar) {
    vec3 oc = rayOrigin - center;
    float b = dot(oc, rayDir);
    float c = dot(oc, oc) - radius * radius;
    float h = b * b - c;
    if (h < 0.0) {
        tNear = -1.0;
        tFar = -1.0;
        return false;
    }
    h = sqrt(h);
    tNear = -b - h;
    tFar = -b + h;
    return tFar > 0.0;
}

// Anti-aliased thin line coverage in pixel space.
float lineCoverage(float distanceToAxis, float halfWidthPx) {
    float aa = clamp(halfWidthPx + 0.5 - distanceToAxis, 0.0, 1.0);
    return aa;
}
