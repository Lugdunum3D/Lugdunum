#version 450

#define PI 3.1415926535897932384626433832795

layout (set = 1, binding = 0) uniform sampler2D skyBox;

layout (location = 0) in vec3 inPos;
layout (location = 1) in vec4 currentClip;
layout (location = 2) in vec4 previousClip;

layout (location = 0) out vec4 outSkyboxColor;
layout (location = 1) out vec4 outSceneColor;
layout (location = 2) out vec4 outGlowColor;

const vec2 invAtan = vec2(0.1591, 0.3183);
vec2 SampleSphericalMap(vec3 v) {
    vec2 uv = vec2(atan(v.z, v.x), asin(v.y));
    uv *= invAtan;
    uv += 0.5;
    return uv;
}

void main() {
    // Opaque geometry and sky share the same linear resolve, including partial MSAA pixels.
    outSceneColor = vec4(texture(skyBox, SampleSphericalMap(normalize(inPos))).rgb, 1.0);
    outSkyboxColor = outSceneColor; // Diagnostic attachment, never added to the display.
    // Zero history also keeps the sky out of the native bloom mask.
    outGlowColor = previousClip.w > 1e-5
        ? vec4(clamp(0.5 * (previousClip.xy / previousClip.w - currentClip.xy / currentClip.w), vec2(-1.0), vec2(1.0)), 0.0, 0.0)
        : (previousClip == vec4(0.0) ? vec4(0.0) : vec4(1.0, 1.0, 0.0, 0.0));
}
