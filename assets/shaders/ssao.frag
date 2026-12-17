#version 460 core
// crystal++ — fast screen-space ambient occlusion with precomputed Fibonacci hemisphere kernel.

#include "common.glsl"

uniform sampler2D uDepth;
uniform mat4 uInvProjection;
uniform mat4 uProjection;
uniform vec2 uTexel;
uniform vec2 uViewport;
uniform float uRadius;
uniform float uBias;
uniform float uIntensity;
uniform int uSamples;
uniform float uFar;

in vec2 vUV;
out vec4 fragColor;

// Precomputed 16 golden-angle hemisphere directions (x, y, z) scaled by radial distribution.
// Eliminates per-sample cos/sin/sqrt in the inner loop.
const vec3 kAoKernel[16] = vec3[16](
    vec3( 0.031250,  0.000000,  0.649682) * 0.625,
    vec3(-0.069125,  0.063315,  0.647141) * 0.675,
    vec3( 0.013347, -0.155678,  0.642029) * 0.725,
    vec3( 0.148933,  0.161251,  0.634287) * 0.775,
    vec3(-0.278852, -0.037664,  0.623819) * 0.825,
    vec3( 0.288163, -0.194127,  0.610474) * 0.875,
    vec3(-0.114981,  0.405953,  0.594035) * 0.925,
    vec3(-0.194853, -0.427587,  0.574202) * 0.975,
    vec3( 0.453531,  0.249523,  0.550564) * 1.025,
    vec3(-0.542617,  0.174880,  0.522563) * 1.075,
    vec3( 0.371422, -0.491008,  0.489433) * 1.125,
    vec3( 0.012474,  0.676177,  0.450050) * 1.175,
    vec3(-0.463110, -0.571595,  0.402620) * 1.225,
    vec3( 0.753844,  0.225480,  0.344058) * 1.275,
    vec3(-0.731173,  0.428710,  0.268018) * 1.325,
    vec3( 0.335867, -0.839784,  0.152081) * 1.375
);

void main() {
    float depth = texture(uDepth, vUV).r;
    if (depth >= 0.99999) {
        fragColor = vec4(1.0);
        return;
    }
    vec4 ndc = vec4(vUV * 2.0 - 1.0, depth * 2.0 - 1.0, 1.0);
    vec4 viewH = uInvProjection * ndc;
    vec3 viewPos = viewH.xyz / viewH.w;

    vec3 rawNormal = cross(dFdx(viewPos), dFdy(viewPos));
    float normalLenSq = dot(rawNormal, rawNormal);
    if (normalLenSq < 1e-12) {
        fragColor = vec4(1.0);
        return;
    }
    vec3 normal = rawNormal * inversesqrt(normalLenSq);
    if (dot(normal, viewPos) > 0.0) normal = -normal;

    vec3 helper = abs(normal.x) > 0.9 ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0);
    vec3 tangent = normalize(cross(helper, normal));
    vec3 bitangent = cross(normal, tangent);

    float rotation = hash12(gl_FragCoord.xy * 1.7 + fract(uViewport.x)) * 6.2831853;
    float cosR = cos(rotation);
    float sinR = sin(rotation);
    vec3 rotT = tangent * cosR + bitangent * sinR;
    vec3 rotB = -tangent * sinR + bitangent * cosR;

    float occlusion = 0.0;
    int samples = clamp(uSamples, 4, 16);
    for (int i = 0; i < samples; ++i) {
        vec3 k = kAoKernel[i];
        vec3 samplePos = viewPos + (rotT * k.x + rotB * k.y + normal * k.z) * uRadius;

        vec4 clip = uProjection * vec4(samplePos, 1.0);
        if (clip.w <= 0.0) continue;
        vec2 sampleUv = (clip.xy / clip.w) * 0.5 + 0.5;
        if (sampleUv.x < 0.0 || sampleUv.x > 1.0 || sampleUv.y < 0.0 || sampleUv.y > 1.0) continue;
        float sampleDepth = texture(uDepth, sampleUv).r;
        if (sampleDepth >= 0.99999) continue;
        vec4 sampleView = uInvProjection * vec4(sampleUv * 2.0 - 1.0, sampleDepth * 2.0 - 1.0, 1.0);
        float surfaceZ = sampleView.z / sampleView.w;
        float rangeCheck = smoothstep(0.0, 1.0, uRadius * 2.0 / max(abs(viewPos.z - surfaceZ), 1e-4));
        if (surfaceZ >= samplePos.z + uBias) occlusion += rangeCheck;
    }
    occlusion /= float(samples);
    float ao = clamp(1.0 - occlusion * uIntensity, 0.0, 1.0);
    fragColor = vec4(ao, ao, ao, 1.0);
}
