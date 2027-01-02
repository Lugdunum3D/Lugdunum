#version 450

layout(std140, set = 0, binding = 0) uniform cameraBlock {
    mat4 view;
    mat4 proj;
    vec4 jitter;
} camera;

layout (location = 0) in vec3 inPos;

layout (location = 0) out vec3 outPos;
layout (location = 1) out vec4 currentClip;
layout (location = 2) out vec4 previousClip;
layout (push_constant) uniform History { mat4 previousVP; } history;

void main() {
    outPos = inPos;
    outPos.y *= -1.0;

    // Remove the translation from camera view matrix
    gl_Position = camera.proj * mat4(mat3(camera.view)) * vec4(inPos, 1.0);
    gl_Position.y = -gl_Position.y;
    gl_Position = gl_Position.xyww;
    currentClip = gl_Position;
    // A direction at infinity cannot pick up camera translation.
    previousClip = history.previousVP * vec4(inPos, 0.0);
    previousClip.y = -previousClip.y;
    gl_Position.xy += camera.jitter.xy * gl_Position.w;
}
