#version 450

//////////////////////////////////////////////////////////////////////////////
// BLOCK OF STATIC INPUTS
//////////////////////////////////////////////////////////////////////////////

layout (push_constant) uniform modelBlock {
    mat4 transform;
#if MOTION_VECTORS
    mat4 previousMVP;
#endif
} model;

layout(std140, set = 0, binding = 0) uniform cameraBlock {
    mat4 view;
    mat4 proj;
    vec4 jitter;
} camera;

layout (location = 0) in vec3 inPosition;
layout (location = 1) in vec3 inNormal;

//////////////////////////////////////////////////////////////////////////////
// BLOCK OF DYNAMIC INPUTS
//////////////////////////////////////////////////////////////////////////////

#if IN_TANGENT
layout (location = IN_TANGENT_LOCATION) in vec4 inTangent;
#endif

#if IN_UV >= 1
layout (location = IN_UV_0_LOCATION) in vec2 inUV0;
#endif
#if IN_UV >= 2
layout (location = IN_UV_1_LOCATION) in vec2 inUV1;
#endif
#if IN_UV >= 3
layout (location = IN_UV_2_LOCATION) in vec2 inUV2;
#endif

#if IN_COLOR >= 1
layout (location = IN_COLOR_0_LOCATION) in vec4 inColor0;
#endif
#if IN_COLOR >= 2
layout (location = IN_COLOR_1_LOCATION) in vec4 inColor1;
#endif
#if IN_COLOR >= 3
layout (location = IN_COLOR_2_LOCATION) in vec4 inColor2;
#endif

//////////////////////////////////////////////////////////////////////////////
// BLOCK OF STATIC OUTPUTS
//////////////////////////////////////////////////////////////////////////////

layout (location = 0) out vec3 outPositionWorldSpace;
layout (location = 1) out vec3 outNormalWorldSpace;

//////////////////////////////////////////////////////////////////////////////
// BLOCK OF DYNAMIC OUTPUTS
//////////////////////////////////////////////////////////////////////////////

#if IN_TANGENT
layout (location = IN_TANGENT_LOCATION) out vec4 outTangent;
#endif

#if IN_UV >= 1
layout (location = IN_UV_0_LOCATION) out vec2 outUV0;
#endif
#if IN_UV >= 2
layout (location = IN_UV_1_LOCATION) out vec2 outUV1;
#endif
#if IN_UV >= 3
layout (location = IN_UV_2_LOCATION) out vec2 outUV2;
#endif

#if IN_COLOR >= 1
layout (location = IN_COLOR_0_LOCATION) out vec4 outColor0;
#endif
#if IN_COLOR >= 2
layout (location = IN_COLOR_1_LOCATION) out vec4 outColor1;
#endif
#if IN_COLOR >= 3
layout (location = IN_COLOR_2_LOCATION) out vec4 outColor2;
#endif

layout (location = IN_FREE_LOCATION) out vec3 outCameraPositionWorldSpace;
#if MOTION_VECTORS
layout (location = IN_FREE_LOCATION + 1) out vec4 currentClip;
layout (location = IN_FREE_LOCATION + 2) out vec4 previousClip;
layout (location = IN_FREE_LOCATION + 3) flat out float materialMipBias;
#endif

//////////////////////////////////////////////////////////////////////////////
// MAIN BLOCK
//////////////////////////////////////////////////////////////////////////////

void main() {
    //////////////////////////////////////////////////////////////////////
    // TRANSFER DYNAMIC OUTPUT
    //////////////////////////////////////////////////////////////////////

    const mat3 linear = mat3(model.transform);
    // Cofactors give the inverse transpose up to scale and stay defined for a collapsed axis.
    const mat3 cofactors = mat3(
        cross(linear[1], linear[2]), cross(linear[2], linear[0]), cross(linear[0], linear[1])
    );
    const float orientation = sign(dot(linear[0], cofactors[0]));

    #if IN_TANGENT
    const vec3 tangent = linear * inTangent.xyz;
    // A collapsed frame has no handedness. Let the fragment shader use the interpolated normal.
    outTangent = orientation != 0.0 && dot(tangent, tangent) > 0.0
        ? vec4(normalize(tangent), orientation * inTangent.w) : vec4(0.0);
    #endif

    #if IN_UV >= 1
    outUV0 = inUV0;
    #endif
    #if IN_UV >= 2
    outUV1 = inUV1;
    #endif
    #if IN_UV >= 3
    outUV2 = inUV2;
    #endif

    #if IN_COLOR >= 1
    outColor0 = inColor0;
    #endif
    #if IN_COLOR >= 2
    outColor1 = inColor1;
    #endif
    #if IN_COLOR >= 3
    outColor2 = inColor2;
    #endif

    outCameraPositionWorldSpace = (inverse(camera.view) * vec4(vec3(0.0), 1.0)).xyz;

    //////////////////////////////////////////////////////////////////////
    // TRANSFER STATIC OUTPUT
    //////////////////////////////////////////////////////////////////////

    outPositionWorldSpace = vec3(model.transform * vec4(inPosition, 1.0));
    // A TRS transform with one zero scale leaves a single nonzero cofactor column.
    // Use this plane normal consistently to avoid interpolating opposite normals.
    const vec3 normal = orientation == 0.0
        ? cofactors[0] + cofactors[1] + cofactors[2]
        : orientation * (cofactors * inNormal);
    outNormalWorldSpace = dot(normal, normal) > 0.0 ? normalize(normal) : vec3(0.0, 0.0, 1.0);

    //////////////////////////////////////////////////////////////////////
    // OUTPUT gl_Position
    //////////////////////////////////////////////////////////////////////

    gl_Position = camera.proj * camera.view * model.transform * vec4(inPosition, 1.0);
    gl_Position.y = -gl_Position.y;
#if MOTION_VECTORS
    materialMipBias = camera.jitter.z;
    currentClip = gl_Position;
    previousClip = model.previousMVP * vec4(inPosition, 1.0);
    previousClip.y = -previousClip.y;
    gl_Position.xy += camera.jitter.xy * gl_Position.w;
#endif
}
