#version 460 core
// crystal++ — studio & publication backdrops with analytical crystal contact shadow,
// softbox cyclorama illumination, optional reflective floor and perspective grid.

#include "common.glsl"

uniform mat4 uInvViewProj;
uniform vec3 uCameraPos;
uniform vec2 uViewport;
uniform float uTime;
uniform float uFloorY;
uniform float uFloorRadius;
uniform vec3 uSceneCenter;
uniform float uSceneRadius;
uniform float uBgIntensity;
uniform float uVignette;
uniform float uFloorGrid;
uniform float uFloorShadow;
uniform float uHazeStrength;
uniform int uGemBackground;
uniform int uBgPreset;       // 0=Obsidian, 1=PubWhite, 2=Sapphire, 3=WarmGallery, 4=Parchment
uniform int uTransparentBg;  // 1 during transparent-background PNG export

out vec4 fragColor;

void main() {
    if (uTransparentBg != 0) {
        fragColor = vec4(0.0, 0.0, 0.0, 0.0);
        return;
    }

    vec2 uv = gl_FragCoord.xy / uViewport;
    vec2 ndc = uv * 2.0 - 1.0;
    vec4 nearH = uInvViewProj * vec4(ndc, -1.0, 1.0);
    vec4 farH = uInvViewProj * vec4(ndc, 1.0, 1.0);
    vec3 nearP = nearH.xyz / nearH.w;
    vec3 farP = farH.xyz / farH.w;
    vec3 dir = normalize(farP - nearP);
    vec3 ro = uCameraPos;

    float aspect = uViewport.x / max(uViewport.y, 1.0);
    float y = dir.y;
    bool lightTheme = (uBgPreset == 1 || uBgPreset == 4);

    vec3 top, horizon, bottom, keyGlow, floorTint, gridCol, hazeTint;
    float keyStrength = 1.0;
    if (uBgPreset == 1) {
        // Publication White (Nature / Science / CrystalMaker journal cyclorama).
        // Linear HDR values ~3.2..4.4 map through ACES to clean sRGB #F5F7FA..#FFFFFF.
        top = vec3(3.10, 3.22, 3.40);
        horizon = vec3(4.35, 4.42, 4.52);
        bottom = vec3(2.85, 2.95, 3.12);
        keyGlow = vec3(0.55, 0.58, 0.62);
        floorTint = vec3(3.25, 3.35, 3.50);
        gridCol = vec3(0.56, 0.62, 0.70);
        hazeTint = vec3(0.35, 0.38, 0.42);
        keyStrength = 0.55;
    } else if (uBgPreset == 2) {
        // Sapphire Studio: deep midnight cobalt with cool teal zenith softbox.
        top = vec3(0.008, 0.017, 0.042);
        horizon = vec3(0.022, 0.048, 0.088);
        bottom = vec3(0.005, 0.010, 0.024);
        keyGlow = vec3(0.024, 0.068, 0.115);
        floorTint = vec3(0.012, 0.025, 0.048);
        gridCol = vec3(0.14, 0.34, 0.48);
        hazeTint = vec3(0.04, 0.11, 0.18);
    } else if (uBgPreset == 3) {
        // Warm Gallery: museum charcoal-bronze studio for metals & minerals.
        top = vec3(0.020, 0.018, 0.017);
        horizon = vec3(0.048, 0.043, 0.039);
        bottom = vec3(0.012, 0.011, 0.010);
        keyGlow = vec3(0.048, 0.038, 0.028);
        floorTint = vec3(0.024, 0.021, 0.019);
        gridCol = vec3(0.24, 0.20, 0.16);
        hazeTint = vec3(0.085, 0.070, 0.052);
    } else if (uBgPreset == 4) {
        // Lab Parchment: warm editorial ivory paper backdrop.
        top = vec3(2.95, 2.82, 2.58);
        horizon = vec3(3.90, 3.76, 3.46);
        bottom = vec3(2.55, 2.40, 2.16);
        keyGlow = vec3(0.50, 0.45, 0.36);
        floorTint = vec3(2.85, 2.70, 2.42);
        gridCol = vec3(0.55, 0.49, 0.40);
        hazeTint = vec3(0.32, 0.28, 0.22);
        keyStrength = 0.45;
    } else {
        // 0: Obsidian Studio (enhanced default) — deep twilight slate with subtle key dome.
        top = vec3(0.0125, 0.0175, 0.0260);
        horizon = vec3(0.0340, 0.0455, 0.0620);
        bottom = vec3(0.0085, 0.0115, 0.0165);
        keyGlow = vec3(0.028, 0.042, 0.058);
        floorTint = vec3(0.016, 0.022, 0.030);
        gridCol = vec3(0.11, 0.16, 0.21);
        hazeTint = vec3(0.048, 0.064, 0.086);
    }

    vec3 col = mix(horizon, top, smoothstep(-0.08, 0.82, y));
    col = mix(col, bottom, 1.0 - smoothstep(-0.72, 0.02, y));

    // Studio overhead key dome + subtle centred cyclorama backlight.
    vec2 centred = uv - vec2(0.5, 0.50);
    centred.x *= aspect;
    float radial = length(centred * vec2(0.95, 1.15));
    col += keyGlow * exp(-radial * radial * 2.6) * keyStrength * uBgIntensity;

    vec2 keyOff = uv - vec2(0.32, 0.72);
    keyOff.x *= aspect;
    float keySpot = exp(-dot(keyOff, keyOff) * 3.8);
    if (!lightTheme) {
        col += mix(keyGlow, vec3(0.030, 0.040, 0.052), 0.5) * keySpot * 0.65 * uBgIntensity;
    } else {
        col += vec3(0.35, 0.36, 0.38) * keySpot * 0.45;
    }

    if (uGemBackground != 0 && !lightTheme) {
        // Soft studio coloured bokeh in gemstone showcase mode.
        vec2 gp = uv - 0.5;
        gp.x *= aspect;
        col += vec3(0.11, 0.025, 0.20) * exp(-length(gp - vec2(-0.28, 0.16)) * 3.4);
        col += vec3(0.015, 0.11, 0.18) * exp(-length(gp - vec2(0.30, -0.08)) * 3.8);
        col += vec3(0.16, 0.03, 0.11) * exp(-length(gp - vec2(0.06, 0.34)) * 4.2);
        const vec2 bokehCenters[6] = vec2[6](
            vec2(-0.38, 0.28), vec2(-0.18, -0.30), vec2(0.05, 0.36),
            vec2(0.26, 0.20), vec2(0.42, -0.16), vec2(-0.34, -0.04));
        const vec3 bokehColors[6] = vec3[6](
            vec3(0.95, 0.35, 1.25), vec3(0.18, 0.72, 1.25), vec3(1.25, 0.52, 0.25),
            vec3(0.55, 0.28, 1.30), vec3(0.20, 1.05, 1.20), vec3(1.20, 0.28, 0.72));
        for (int i = 0; i < 6; ++i) {
            vec2 d = gp - bokehCenters[i];
            float radius = 0.055 + 0.018 * float(i);
            float disk = smoothstep(radius, radius * 0.72, length(d));
            float glow = exp(-length(d) * 9.0);
            col += bokehColors[i] * (disk * 0.055 + glow * 0.020);
        }
        col += vec3(0.018, 0.024, 0.038);
    }

    // Studio floor with analytical crystal contact shadow, Fresnel sheen & optional grid.
    if (dir.y < -1e-4) {
        float tFloor = (uFloorY - ro.y) / dir.y;
        if (tFloor > 0.0 && tFloor < 4000.0) {
            vec3 P = ro + dir * tFloor;
            vec2 rel = P.xz - uSceneCenter.xz;
            float dist = length(rel);
            float mask = 1.0 - smoothstep(uFloorRadius * 0.12, uFloorRadius * 2.5, dist);
            mask *= 1.0 - smoothstep(80.0, 4200.0, tFloor);

            // Fresnel reflection sheen across the studio floor.
            float floorNdv = clamp(-dir.y, 0.0, 1.0);
            float floorFresnel = pow(1.0 - floorNdv, 3.0);
            vec3 floorCol = mix(floorTint, horizon, floorFresnel * (lightTheme ? 0.50 : 0.42));
            if (!lightTheme) {
                floorCol += keyGlow * 0.45 * exp(-dist / max(uSceneRadius * 1.4, 2.0));
            }

            // Analytical soft contact shadow cast beneath the crystal by the overhead key light.
            if (uFloorShadow > 0.001) {
                float rShadow = max(uSceneRadius * 0.92, 1.0);
                // Slight offset opposite the upper-left key light (-0.42, 0.56, 0.72).
                vec2 shadowOff = rel - vec2(0.18, -0.22) * rShadow;
                float sd = length(shadowOff) / rShadow;
                float umbra = exp(-sd * sd * 2.4);
                float penumbra = exp(-sd * sd * 0.72);
                float shadowAmt = clamp(umbra * 0.55 + penumbra * 0.35, 0.0, 0.85) * uFloorShadow;
                if (lightTheme) {
                    // Crisp gallery floor shadow on white/parchment cyclorama.
                    floorCol *= mix(1.0, 0.36, shadowAmt * 0.72);
                } else {
                    floorCol *= mix(1.0, 0.25, shadowAmt * 0.75);
                }
            }

            if (uFloorGrid > 0.001) {
                vec2 cell = P.xz * 0.75;
                vec2 grid = abs(fract(cell) - 0.5);
                float line = 1.0 - smoothstep(0.0, 0.032, min(grid.x, grid.y));
                vec2 majorCoord = cell * 0.2;
                vec2 majorGrid = abs(fract(majorCoord) - 0.5);
                float major = 1.0 - smoothstep(0.0, 0.013, min(majorGrid.x, majorGrid.y));
                float gridFade = exp(-dist * 0.085) * uFloorGrid;
                if (lightTheme) {
                    floorCol = mix(floorCol, floorCol * 0.55, clamp((line * 0.12 + major * 0.24) * gridFade, 0.0, 0.5));
                } else {
                    floorCol += gridCol * (line * 0.14 + major * 0.26) * gridFade;
                }
            }

            float blendStrength = lightTheme ? 0.82 : 0.76;
            col = mix(col, floorCol, mask * blendStrength);
        }
    }

    // Subtle atmospheric horizon band.
    if (!lightTheme) {
        col += hazeTint * exp(-abs(y) * 9.0) * 0.28 * uHazeStrength;
    }

    vec2 vc = uv - 0.5;
    vc.x *= aspect;
    float vigScale = lightTheme ? (uVignette * 0.16) : uVignette;
    col *= 1.0 - vigScale * smoothstep(0.32, 1.12, length(vc));

    // Tiny ordered dither removes 8-bit gradient banding.
    float dither = (hash12(gl_FragCoord.xy) - 0.5) * (lightTheme ? (0.4 / 255.0) : (0.9 / 255.0));
    col += dither;

    float intensityScale = lightTheme ? mix(0.65, 1.25, clamp(uBgIntensity / 1.4, 0.0, 1.0))
                                      : max(uBgIntensity, 0.0);
    col = max(col * intensityScale, vec3(0.0));
    fragColor = vec4(col, 1.0);
}
