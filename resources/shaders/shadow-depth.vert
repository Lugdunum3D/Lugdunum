#version 450

layout (location = 0) in vec3 inPosition;

layout (push_constant) uniform ShadowTransforms {
    mat4 lightViewProjection;
    mat4 model;
} transforms;

void main() {
    gl_Position = transforms.lightViewProjection * (transforms.model * vec4(inPosition, 1.0));
    gl_Position.y = -gl_Position.y;
}
