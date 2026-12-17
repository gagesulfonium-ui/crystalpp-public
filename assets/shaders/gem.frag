#version 460 core
// crystal++ — analytic-sphere atom shading.
//
// Two studio materials share the analytic sphere intersection:
//  * scientific (default): calibrated PBR with GGX microfacet specular, dual
//    studio softbox reflections, adaptive light/dark bounce, baked AO & depth cueing;
//  * gemstone (optional): precomputed 32-facet chromatic refraction & dispersion.

#include "common.glsl"

struct ElementMaterial {
    vec4 color;  // sRGB + alpha
    vec4 gem0;   // ior, dispersion, roughness, metallic
    vec4 gem1;   // transmission, absorption, sparkle, emissive
    vec4 misc;   // radius scale, unused, unused, unused
};

layout(std140, binding = 0) uniform Materials {
    ElementMaterial mats[119];
} uMats;

uniform vec3 uCameraPos;
uniform mat4 uInvViewProj;
uniform mat4 uViewProj;
uniform vec2 uViewport;
uniform float uPixelAngle;
uniform float uTime;
uniform float uGemPolish;
uniform float uRefractionStrength;
uniform int uGemShading;
uniform int uGemTransparent;
uniform float uBoundaryAlpha;
uniform vec3 uSelectionColor;
uniform vec3 uHoverColor;
uniform vec3 uAnchorColor;
uniform float uAtmosphere;
uniform float uDepthCue;
uniform vec3 uFogColor;
uniform float uDepthRef;
uniform float uDepthSpan;
uniform int uLightBg;

flat in vec3 vCenter;
flat in float vRadius;
flat in uint vZ;
flat in uint vFlags;
in float vAo;
flat in float vSeed;

layout(location = 0) out vec4 fragColor;

const uint FLAG_BOUNDARY = 1u;
const uint FLAG_SELECTED = 2u;
const uint FLAG_HOVER = 4u;
const uint FLAG_ANCHOR = 8u;

// Precomputed 32-direction Fibonacci golden-spiral unit vectors for brilliant facets
// (eliminates 32 cos/sin/sqrt evaluations per fragment in gemstone mode).
const vec3 kFacetDirs[32] = vec3[32](
    vec3( 0.248039,  0.968750,  0.000000), vec3(-0.312598,  0.906250,  0.285386),
    vec3( 0.047218,  0.843750, -0.534655), vec3( 0.422253,  0.781250,  0.459730),
    vec3(-0.688995,  0.718750, -0.093204), vec3( 0.625878,  0.656250, -0.421441),
    vec3(-0.219498,  0.593750,  0.774132), vec3(-0.351975,  0.531250, -0.770641),
    vec3( 0.774017,  0.468750,  0.425641), vec3(-0.869853,  0.406250,  0.280036),
    vec3( 0.566510,  0.343750, -0.748935), vec3( 0.017792,  0.281250,  0.959469),
    vec3(-0.614331,  0.218750, -0.758120), vec3( 0.946245,  0.156250,  0.283207),
    vec3(-0.858881,  0.093750,  0.503523), vec3( 0.371216,  0.031250, -0.928020),
    vec3( 0.295249, -0.031250,  0.954910), vec3(-0.822650, -0.093750, -0.560765),
    vec3( 0.969331, -0.156250, -0.189715), vec3(-0.677474, -0.218750,  0.702266),
    vec3( 0.098229, -0.281250, -0.954594), vec3( 0.500856, -0.343750,  0.794343),
    vec3(-0.844260, -0.406250, -0.349552), vec3( 0.808764, -0.468750, -0.355210),
    vec3(-0.422746, -0.531250,  0.734207), vec3(-0.144929, -0.593750, -0.791490),
    vec3( 0.587781, -0.656250,  0.473131), vec3(-0.695271, -0.718750,  0.002081),
    vec3( 0.462848, -0.781250, -0.418832), vec3(-0.008072, -0.843750,  0.536675),
    vec3(-0.280464, -0.906250, -0.317025), vec3( 0.233544, -0.968750, -0.083553)
);

float DistributionGGX(float NoH, float roughness) {
    float a = roughness * roughness;
    float a2 = a * a;
    float d = NoH * NoH * (a2 - 1.0) + 1.0;
    return a2 / max(3.14159265 * d * d, 1e-5);
}

vec3 scientificShade(vec3 baseColor, float roughness, float metallic, vec3 N, vec3 V, float ndv, float ao) {
    // Calibrate CPK element colours for crisp studio legibility without garish clipping.
    float luminance = dot(baseColor, vec3(0.2126, 0.7152, 0.0722));
    baseColor = mix(baseColor, vec3(luminance), 0.08) * (uLightBg != 0 ? 0.88 : 0.84);
    float specMetal = clamp(metallic * 0.35, 0.0, 0.45);
    float rough = clamp(roughness * 0.75 + 0.22, 0.24, 0.58);

    const vec3 keyDir = normalize(vec3(-0.42, 0.58, 0.70));
    const vec3 fillDir = normalize(vec3(0.74, 0.10, 0.38));
    const vec3 rimDir = normalize(vec3(0.20, 0.52, -0.83));

    float key = clamp(dot(N, keyDir), 0.0, 1.0);
    float fill = clamp(dot(N, fillDir), 0.0, 1.0);
    float rimLight = clamp(dot(N, rimDir), 0.0, 1.0);

    // Hemispheric studio bounce: bright & airy on publication white, deep & rich on dark studio.
    float hemi = 0.5 + 0.5 * N.y;
    vec3 ambLo = uLightBg != 0 ? vec3(0.11, 0.12, 0.14) : vec3(0.022, 0.028, 0.038);
    vec3 ambHi = uLightBg != 0 ? vec3(0.22, 0.23, 0.25) : vec3(0.056, 0.068, 0.086);
    vec3 ambient = mix(ambLo, ambHi, hemi) * mix(vec3(1.0), baseColor, 0.62);

    float diffuseTerm = (uLightBg != 0 ? 0.22 : 0.16) + 1.04 * key + 0.14 * fill + 0.07 * rimLight;
    vec3 diffuse = baseColor * diffuseTerm * (1.0 - specMetal * 0.50);

    // Studio GGX key softbox + crisp ceramic/metallic pinpoint glint + subtle cool fill reflection.
    vec3 H = normalize(keyDir + V);
    float ndh = clamp(dot(N, H), 0.0, 1.0);
    float ggx = DistributionGGX(ndh, rough) * 0.135;
    float glint = pow(ndh, mix(260.0, 48.0, rough)) * 0.34;
    vec3 Hfill = normalize(fillDir + V);
    float fillSpec = pow(clamp(dot(N, Hfill), 0.0, 1.0), 28.0) * 0.10;

    vec3 specTint = mix(vec3(1.0, 0.99, 0.97), baseColor * 1.15, specMetal * 0.55);
    vec3 specular = specTint * (ggx + glint) * (0.55 + 0.45 * key) +
                    vec3(0.76, 0.88, 1.0) * fillSpec * (0.4 + 0.6 * fill);

    float fresnel = pow(1.0 - ndv, 3.8);
    vec3 color = ambient + diffuse + specular;
    color *= mix(uLightBg != 0 ? 0.68 : 0.58, 1.0, clamp(ao, 0.0, 1.0));
    if (uLightBg != 0) {
        // Gentle dark rim contour keeps white/light spheres crisp against pure white paper.
        color *= mix(1.0, 0.86, fresnel * 0.65);
        color += vec3(0.035, 0.042, 0.052) * fresnel * key;
    } else {
        color += mix(vec3(0.045, 0.062, 0.086), uEnvAccent * 0.22, 0.35) * fresnel;
    }
    color *= 0.95 + 0.05 * ndv;
    return max(color, vec3(0.0));
}

void traceRefraction(vec3 P, vec3 N, vec3 V, float ior, out vec3 exitDir, out float pathLength) {
    vec3 I = -V;
    pathLength = 0.0;
    if (ior <= 1.0001) ior = 1.0001;
    vec3 T = refract(I, N, 1.0 / ior);
    if (dot(T, T) < 1e-8) {
        exitDir = reflect(I, N);
        return;
    }
    vec3 oc = P - vCenter;
    float b = dot(oc, T);
    float c = dot(oc, oc) - vRadius * vRadius;
    float disc = b * b - c;
    if (disc < 0.0) {
        exitDir = T;
        return;
    }
    float tExit = -b + sqrt(disc);
    if (tExit < 0.0) tExit = 0.0;
    vec3 E = P + T * tExit;
    vec3 Ne = normalize(E - vCenter);
    vec3 Tout = refract(T, -Ne, ior);
    if (dot(Tout, Tout) < 1e-8) {
        Tout = reflect(T, -Ne);
    }
    pathLength = tExit;
    exitDir = Tout;
}

vec3 brilliantFacet(vec3 n, out float edge, out float facetRandom) {
    vec3 d = normalize(n);
    float best = -2.0;
    float second = -2.0;
    vec3 bestDir = d;
    for (int i = 0; i < 32; ++i) {
        float d0 = dot(d, kFacetDirs[i]);
        if (d0 > best) {
            second = best;
            best = d0;
            bestDir = kFacetDirs[i];
        } else if (d0 > second) {
            second = d0;
        }
    }
    edge = smoothstep(0.020, 0.0, best - second);
    facetRandom = hash13(bestDir * 37.0 + vSeed * 11.0);
    return bestDir;
}

vec3 gemStudio(vec3 dir, float roughness) {
    vec3 d = normalize(dir);
    float up = clamp(d.y * 0.5 + 0.5, 0.0, 1.0);
    vec3 base = mix(vec3(0.008, 0.010, 0.014), vec3(0.070, 0.082, 0.105), up);
    float soft = mix(1.0, 8.0, roughness);
    float keyBox = pow(max(dot(d, normalize(vec3(-0.35, 0.80, 0.50))), 0.0), mix(90.0, 5.0, roughness));
    float fillBox = pow(max(dot(d, normalize(vec3(0.72, 0.10, 0.42))), 0.0), mix(150.0, 8.0, roughness));
    float topBox = pow(max(dot(d, normalize(vec3(0.10, 1.00, -0.20))), 0.0), mix(220.0, 10.0, roughness));
    float rimBox = pow(max(dot(d, normalize(vec3(0.18, -0.10, -1.00))), 0.0), soft * 3.0);
    vec3 colour = base;
    colour += vec3(8.5, 8.0, 7.1) * keyBox;
    colour += vec3(3.0, 3.5, 4.4) * fillBox * 0.60;
    colour += vec3(4.6, 4.5, 4.2) * topBox * 0.55;
    colour += vec3(0.75, 0.95, 1.25) * rimBox * 0.60;
    colour += vec3(0.45, 0.10, 0.60) * pow(max(dot(d, normalize(vec3(-0.85, 0.18, -0.15))), 0.0), 36.0) /
              max(1.0, roughness * 12.0);
    colour += vec3(0.90, 0.16, 1.25) *
              pow(max(dot(d, normalize(vec3(-0.72, 0.12, -0.62))), 0.0), 7.0) * 0.55;
    colour += vec3(0.10, 0.85, 1.25) *
              pow(max(dot(d, normalize(vec3(0.78, 0.28, -0.24))), 0.0), 9.0) * 0.45;
    colour += vec3(1.25, 0.55, 0.12) *
              pow(max(dot(d, normalize(vec3(0.20, -0.35, 0.78))), 0.0), 11.0) * 0.32;
    return colour;
}

float gemCrack(vec3 p) {
    float n = valueNoise(p * 4.4 + vec3(vSeed * 19.0, vSeed * 31.0, vSeed * 7.0));
    float ridge = 1.0 - abs(n * 2.0 - 1.0);
    float fine = 1.0 - abs(valueNoise(p * 11.0 + vSeed * 53.0) * 2.0 - 1.0);
    return pow(ridge, 44.0) * 0.75 + pow(fine, 86.0) * 0.45;
}

void main() {
    vec2 ndc = gl_FragCoord.xy / uViewport * 2.0 - 1.0;
    vec4 nearH = uInvViewProj * vec4(ndc, -1.0, 1.0);
    vec4 farH = uInvViewProj * vec4(ndc, 1.0, 1.0);
    vec3 rayOrigin = nearH.xyz / nearH.w;
    vec3 rayDir = normalize(farH.xyz / farH.w - rayOrigin);

    float tNear, tFar;
    if (!intersectSphere(rayOrigin, rayDir, vCenter, vRadius, tNear, tFar)) discard;
    bool inside = tNear < 0.0;
    float t = inside ? tFar : tNear;
    if (t <= 0.0) discard;

    vec3 P = rayOrigin + rayDir * t;
    vec3 N = normalize(P - vCenter);
    if (inside) N = -N;
    vec3 V = normalize(uCameraPos - P);
    if (dot(N, V) < 0.0) N = -N;

    float chord = max(tFar - tNear, 0.0);
    float pixelWorld = max(t * uPixelAngle, 1e-6);
    float coverage = clamp(chord / pixelWorld, 0.0, 1.0);
    vec4 clip = uViewProj * vec4(P, 1.0);
    gl_FragDepth = clamp(clip.z / clip.w * 0.5 + 0.5, 0.0, 1.0);

    int zIndex = clamp(int(vZ), 0, 118);
    ElementMaterial m = uMats.mats[zIndex];
    vec3 baseColor = srgbToLinear(m.color.rgb);
    float ior = max(m.gem0.x, 1.02);
    float roughness = clamp(m.gem0.z * uGemPolish, 0.018, 1.0);
    float metallic = clamp(m.gem0.w, 0.0, 1.0);
    float transmission = clamp(m.gem1.x, 0.0, 1.0);
    float ndv = clamp(dot(N, V), 0.0, 1.0);

    vec3 color;
    float gemOpacity = 1.0;
    if (uGemShading == 0) {
        color = scientificShade(baseColor, roughness, metallic, N, V, ndv, vAo);
    } else {
        const vec3 keyDir = normalize(vec3(-0.40, 0.78, 0.48));
        const vec3 fillDir = normalize(vec3(0.72, 0.06, 0.40));
        const vec3 topDir = normalize(vec3(0.08, 1.0, -0.22));
        float dispersion = clamp(m.gem0.y * uRefractionStrength * 4.2, 0.0, 0.55);
        float absorptionStrength = clamp(m.gem1.y, 0.0, 1.0);
        float sparkle = clamp(m.gem1.z, 0.0, 1.0);
        float emissive = max(m.gem1.w, 0.0);
        float f0Scalar = pow((ior - 1.0) / (ior + 1.0), 2.0);
        vec3 f0 = mix(vec3(f0Scalar), baseColor, metallic);
        vec3 fresnel = f0 + (1.0 - f0) * pow(1.0 - ndv, 5.0);
        float saturation = max(max(baseColor.r, baseColor.g), baseColor.b) -
                           min(min(baseColor.r, baseColor.g), baseColor.b);

        vec3 microJitter = (hash33(floor(P * 22.0) + vSeed * 53.0) - 0.5) * (0.04 + 0.20 * roughness);
        vec3 microN = normalize(N + microJitter * 0.5);
        float facetEdge = 0.0;
        float facetRandom = 0.0;
        vec3 facetN = brilliantFacet(microN, facetEdge, facetRandom);
        float facetTint = 0.74 + 0.52 * facetRandom;
        vec3 entryN = normalize(mix(microN, facetN, 0.97 - 0.10 * roughness));
        vec3 reflection = gemStudio(reflect(-V, facetN), roughness) * fresnel * facetTint;

        vec3 refraction = vec3(0.0);
        float bodyDensity = 0.0;
        if (transmission > 0.002 && metallic < 0.94) {
            vec3 sigma = (vec3(1.0) - baseColor) * absorptionStrength * 6.0 +
                         vec3(0.035) * absorptionStrength;
            vec3 dirR, dirG, dirB;
            float lenR, lenG, lenB;
            float iorR = ior * (1.0 - dispersion);
            float iorB = ior * (1.0 + dispersion);
            traceRefraction(P, entryN, V, iorR, dirR, lenR);
            traceRefraction(P, entryN, V, ior, dirG, lenG);
            traceRefraction(P, entryN, V, iorB, dirB, lenB);
            vec3 envR = gemStudio(dirR, roughness * 0.30);
            vec3 envG = gemStudio(dirG, roughness * 0.30);
            vec3 envB = gemStudio(dirB, roughness * 0.30);
            refraction = vec3(envR.r * exp(-sigma.r * lenR), envG.g * exp(-sigma.g * lenG),
                              envB.b * exp(-sigma.b * lenB));
            refraction *= transmission * (1.0 - fresnel) * mix(2.10, 1.30, facetRandom);
            refraction *= mix(vec3(1.0), baseColor * 1.35, 0.28 * saturation);
            bodyDensity = transmission * exp(-sigma.g * lenG);
        }

        float crack = gemCrack(P) * (0.22 + 0.55 * transmission) * mix(0.25, 1.35, saturation);
        vec3 crackColor = mix(vec3(0.86, 0.96, 1.0), baseColor, 0.38) * crack * 0.95;
        float crackR = gemCrack(P + vec3(0.011, 0.004, -0.006));
        float crackG = gemCrack(P + vec3(-0.005, 0.009, 0.004));
        float crackB = gemCrack(P + vec3(0.007, -0.006, 0.010));
        vec3 chromaticCrack = vec3(crackR, crackG, crackB) *
                              mix(vec3(0.55, 0.35, 1.0), baseColor, 0.22) * 0.55;
        float inclusion = smoothstep(0.86, 0.995, valueNoise(P * 16.0 + vSeed * 73.0));
        vec3 inclusionColor = mix(vec3(1.0), baseColor, 0.45) * inclusion *
                              (0.25 + 0.75 * fresnel.r) * (0.35 + sparkle);

        vec3 gemWhite = mix(baseColor, vec3(1.0), 0.10);
        vec3 body = gemWhite * bodyDensity * (0.60 + 0.45 * vAo);
        vec3 emissiveColor = baseColor * emissive * 0.55;
        vec3 halfDir = normalize(keyDir + V);
        vec3 fillHalf = normalize(fillDir + V);
        vec3 topHalf = normalize(topDir + V);
        float specPower = mix(1100.0, 18.0, roughness);
        float specular = pow(max(dot(entryN, halfDir), 0.0), specPower);
        float specular2 = pow(max(dot(entryN, fillHalf), 0.0), specPower * 0.55);
        float specular3 = pow(max(dot(entryN, topHalf), 0.0), specPower * 0.35);
        vec3 specularColor = vec3(1.0, 0.965, 0.918) * (specular * 0.95 + specular2 * 0.32 +
                                                        specular3 * 0.22);
        specularColor *= (0.65 + 1.20 * metallic);
        specularColor *= mix(vec3(1.0), baseColor * 1.45, 0.24);
        float causticMask = pow(max(dot(entryN, -keyDir), 0.0), 18.0) * smoothstep(0.02, 0.45, ndv);
        vec3 caustic = mix(vec3(1.0, 0.95, 0.86), baseColor, 0.40) * causticMask *
                       (0.45 + 1.55 * transmission) * (1.0 - metallic * 0.8);
        float rim = pow(1.0 - ndv, 3.4);
        vec3 rimColor = mix(vec3(0.65, 0.85, 1.0), baseColor, 0.35) * rim * 1.80;
        float fringePhase = pow(1.0 - ndv, 3.2);
        vec3 fringe = 0.5 + 0.5 * cos(6.2831853 * (vec3(0.0, 0.33, 0.67) + fringePhase * 2.7 + vSeed));
        vec3 fringeColor = fringe * fringePhase * 2.10 * (0.35 + transmission) * uRefractionStrength;
        vec3 fire = (0.5 + 0.5 * cos(6.2831853 * (vec3(0.0, 0.33, 0.67) + ndv * 5.0 + vSeed))) *
                    pow(1.0 - ndv, 3.2) * 1.55 * (0.3 + transmission) * uRefractionStrength;
        vec3 facetSeam = (0.5 + 0.5 * cos(6.2831853 * (vec3(0.0, 0.32, 0.67) + facetRandom * 2.4))) *
                          facetEdge * 0.90 * (0.25 + transmission);
        vec3 sheen = 0.5 + 0.5 * cos(6.2831853 * (dot(entryN, V) * 2.8 + vSeed * 1.7 +
                                                  vec3(0.0, 0.35, 0.70)));
        vec3 iridescence = sheen * rim * 0.30 * (1.0 - roughness) * (0.4 + transmission);
        vec3 glitter = vec3(0.0);
        if (sparkle > 0.001) {
            vec3 cellId = floor(P * 22.0 + vSeed * 137.0);
            float flake = hash13(cellId);
            float glint = pow(flake, 10.0);
            float facetMask = smoothstep(0.55, 0.98, valueNoise(P * 6.0 + vSeed * 31.0));
            float fresnelBoost = 0.25 + 1.1 * fresnel.r;
            glitter = mix(vec3(1.0), baseColor, 0.22) * glint * facetMask * sparkle * fresnelBoost * 0.85;
        }
        float ao = mix(0.38, 1.0, clamp(vAo, 0.0, 1.0));
        color = reflection * 1.65 + refraction * 2.35 + body * 0.80 + specularColor * 1.10 +
                caustic * 1.50 + rimColor * 0.90 + emissiveColor + fire;
        color += crackColor * (0.55 + 0.45 * ao);
        color += chromaticCrack * (0.45 + 0.55 * ao) * (0.35 + 0.65 * transmission);
        color += inclusionColor * (0.25 + 0.75 * ao);
        color += fringeColor * ao;
        color += iridescence * ao;
        color += glitter * (0.35 + 0.65 * ao);
        color += facetSeam * (0.35 + 0.65 * ao);
        color += baseColor * 0.020 * ao;
        color *= ao * 1.06;
        float glass = 0.56 + 0.16 * roughness + 0.16 * (1.0 - transmission);
        glass = mix(glass, 1.0, metallic);
        glass = mix(glass, 1.0, pow(1.0 - ndv, 3.0) * 0.45);
        gemOpacity = uGemTransparent != 0 ? clamp(glass, 0.32, 0.97) : 1.0;
    }

    float alpha = max(coverage * gemOpacity, 0.0001);
    if ((vFlags & FLAG_BOUNDARY) != 0u) {
        color *= 0.74;
        alpha *= uBoundaryAlpha;
    }

    // CrystalMaker-style depth cueing: blends back-plane atoms gently toward backdrop fog.
    float cameraDistance = length(uCameraPos - P);
    if (uDepthCue > 0.001) {
        float depthNorm = clamp((cameraDistance - uDepthRef) / max(uDepthSpan, 1.0), 0.0, 1.0);
        float cue = smoothstep(0.0, 1.0, depthNorm) * clamp(uDepthCue, 0.0, 1.0) * 0.62;
        color = mix(color, uFogColor, cue);
    } else if (uLightBg == 0) {
        float haze = clamp(uAtmosphere, 0.0, 1.0) * (1.0 - exp(-max(cameraDistance - 4.0, 0.0) * 0.018));
        color *= mix(1.0, 0.80, haze);
    }

    float pulse = 0.7 + 0.3 * sin(uTime * 3.4);
    float rim = pow(1.0 - ndv, 4.2);
    if ((vFlags & FLAG_SELECTED) != 0u) {
        color += uSelectionColor * (rim * 1.35 * pulse + 0.035);
    } else if ((vFlags & FLAG_HOVER) != 0u) {
        color += uHoverColor * (rim * 0.8 + 0.025);
    }
    if ((vFlags & FLAG_ANCHOR) != 0u) {
        color += uAnchorColor * (rim * 1.2 + 0.05);
    }

    fragColor = vec4(max(color, vec3(0.0)), alpha);
}
