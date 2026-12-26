#version 450

layout (binding = 0) uniform sampler2DArray depthMap;

layout (location = 0) in vec2 inUV;
layout (location = 1) in vec4 inColor;

layout (location = 0) out vec4 outColor;

void main()
{
    // Orthographic light depth is linear. Untouched texels are cleared to 1.
    float depth = texture(depthMap, vec3(inUV, 0.0)).r;
    outColor = inColor * vec4(vec3(1.0 - depth), 1.0);
}
