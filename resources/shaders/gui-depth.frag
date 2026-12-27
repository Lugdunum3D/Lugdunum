#version 450

layout (binding = 0) uniform sampler2DArray depthMap;

// Gui::DepthDisplay follows the 16-byte vertex transform.
layout (push_constant) uniform Display {
    layout (offset = 16) uint mode;
    float contrast;
    float brightness;
    uint layer;
} display;

const uint rawDepth = 0u;
const uint invertedDepth = 1u;
const uint falseColor = 3u;

layout (location = 0) in vec2 inUV;
layout (location = 1) in vec4 inColor;

layout (location = 0) out vec4 outColor;

// Cool colors are far from the light, warm colors are near.
vec3 palette(float value)
{
    const vec3 blue = vec3(0.10, 0.13, 0.52);
    const vec3 cyan = vec3(0.00, 0.77, 0.88);
    const vec3 gold = vec3(1.00, 0.86, 0.24);
    const vec3 red = vec3(0.96, 0.21, 0.12);
    float t = value * 3.0;
    if (t < 1.0) return mix(blue, cyan, t);
    if (t < 2.0) return mix(cyan, gold, t - 1.0);
    return mix(gold, red, t - 2.0);
}

void main()
{
    // The target may have shrunk after the UI recorded its request.
    uint layer = min(display.layer, uint(textureSize(depthMap, 0).z) - 1u);
    float depth = texture(depthMap, vec3(inUV, float(layer))).r;
    vec3 color = vec3(0.0);
    if (display.mode == rawDepth) {
        color = vec3(depth);
    } else if (display.mode == invertedDepth) {
        color = vec3(1.0 - depth);
    } else if (depth < 1.0) {
        // Leave the clear value black even when adjusting contrast.
        float value = clamp(1.0 - depth * display.contrast + display.brightness, 0.0, 1.0);
        color = display.mode == falseColor ? palette(value) : vec3(value);
    }
    outColor = inColor * vec4(color, 1.0);
}
