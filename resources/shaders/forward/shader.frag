#version 450

/*
    DISPLAY_MODE:
        0: Display correctly the rendering
        1: Display the base albedo (base albedo times the colors vertex data)
        2: Display the world space normal
        3: Display the metallic value
        4: Display the roughness value
        5: Display the ambient occlusion value
        6: Display the metallic / rougness / occlusion value in b / g / r
        7: Display the emissive value
*/

//////////////////////////////////////////////////////////////////////////////
// CONSTANTS
//////////////////////////////////////////////////////////////////////////////

const float PI = 3.14159265359;

//////////////////////////////////////////////////////////////////////////////
// BLOCK OF STATIC INPUTS
//////////////////////////////////////////////////////////////////////////////

layout(std140, set = 0, binding = 0) uniform cameraBlock {
    mat4 view;
    mat4 proj;
} camera;

layout(std140, set = 0, binding = 1) uniform bloomBlock {
    float blurThreshold;
} bloom;


struct Light {
    vec3 position;
    float distance;
    vec3 color;
    float falloffExponent;
    vec3 direction;
    float falloffAngle;
    float constantAttenuation;
    float linearAttenuation;
    float quadraticAttenuation;
    uint type;
};

struct Material {
    vec4 color;
    vec3 emissive;
    float metallic;
    float roughness;
    float normalTextureScale;
    float occlusionTextureStrength;
    float alphaCutoff;
};

layout(std430, set = 1, binding = 0) readonly buffer lightDataBlock {
    uint lightsNb;
    Light lights[];
};

layout(std140, set = 1, binding = 1) uniform shadowBlock {
    mat4 lightViewProjection[4];
    vec4 splitFar;
    vec4 blendStart;
    vec4 depthBias;
    int lightIndex;
    uint cascadeCount;
    uint filterMode;
    float splitNear;
    uint debugMode;
} shadow;

#if FORWARD_PLUS
layout(std430, set = 1, binding = 2) readonly buffer lightGridBlock {
    uint words;
    uint columns;
    uint rows;
    uint slices;
    vec2 origin;
    float nearDepth;
    float depthScale;
    uint masks[];
} grid;
#endif

#if SHADOW_COMPARISON
layout(set = 1, binding = 3) uniform sampler2DArrayShadow shadowMap;
#else
layout(set = 1, binding = 3) uniform sampler2DArray shadowMap;
#endif

layout(std140, set = 2, binding = 0) uniform materialBlock {
    Material material;
};

layout (location = 0) in vec3 inPositionWorldSpace;
layout (location = 1) in vec3 inNormalWorldSpace;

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

#if TEXTURE_COLOR
layout (set = 3, binding = TEXTURE_COLOR_BINDING) uniform sampler2D textureColor;
#endif
#if TEXTURE_METALLIC_ROUGHNESS
layout (set = 3, binding = TEXTURE_METALLIC_ROUGHNESS_BINDING) uniform sampler2D textureMetallicRoughness;
#endif
#if TEXTURE_NORMAL
layout (set = 3, binding = TEXTURE_NORMAL_BINDING) uniform sampler2D textureNormal;
#endif
#if TEXTURE_OCCLUSION
layout (set = 3, binding = TEXTURE_OCCLUSION_BINDING) uniform sampler2D textureOcclusion;
#endif
#if TEXTURE_EMISSIVE
layout (set = 3, binding = TEXTURE_EMISSIVE_BINDING) uniform sampler2D textureEmissive;
#endif
#if TEXTURE_IRRADIANCE_MAP
layout (set = 3, binding = TEXTURE_IRRADIANCE_MAP_BINDING) uniform samplerCube textureIrradianceMap;
#endif
#if TEXTURE_PREFILTERED_MAP
layout (set = 3, binding = TEXTURE_BRDF_LUT_BINDING) uniform sampler2D textureBrdfLut;
layout (set = 3, binding = TEXTURE_PREFILTERED_MAP_BINDING) uniform samplerCube texturePrefilteredMap;
#endif

layout (location = IN_FREE_LOCATION) in vec3 inCameraPositionWorldSpace;
#if MOTION_VECTORS
layout (location = IN_FREE_LOCATION + 1) in vec4 currentClip;
layout (location = IN_FREE_LOCATION + 2) in vec4 previousClip;
layout (location = IN_FREE_LOCATION + 3) flat in float materialMipBias;
#else
const float materialMipBias = 0.0;
#endif


//////////////////////////////////////////////////////////////////////////////
// BLOCK OF STATIC OUTPUTS
//////////////////////////////////////////////////////////////////////////////

layout (location = 0) out vec4 outSkyboxColor;
layout (location = 1) out vec4 outSceneColor;
#if MOTION_VECTORS
layout (location = 2) out vec2 outVelocity;
void storeAuxiliary(vec4 glow) {
    // Vulkan framebuffer UV, previous minus current. Divide after perspective interpolation.
    outVelocity = previousClip.w > 1e-5
        ? clamp(0.5 * (previousClip.xy / previousClip.w - currentClip.xy / currentClip.w), vec2(-1.0), vec2(1.0))
        : (previousClip == vec4(0.0) ? vec2(0.0) : vec2(1.0)); // Reset or behind the previous camera.
}
#else
layout (location = 2) out vec4 outGlowColor;
void storeAuxiliary(vec4 glow) { outGlowColor = glow; }
#endif

//////////////////////////////////////////////////////////////////////////////
// BRDF FUNCTIONS
//////////////////////////////////////////////////////////////////////////////

vec3 fresnelSchlick(float cosTheta, vec3 F0) {
    return F0 + (1.0 - F0) * pow(1.0 - cosTheta, 5.0);
}

vec3 fresnelSchlickRoughness(float cosTheta, vec3 F0, float roughness) {
    return F0 + (max(vec3(1.0 - roughness), F0) - F0) * pow(1.0 - cosTheta, 5.0);
}

float DistributionGGX(float NdotH, float roughness) {
    const float a = roughness * roughness;
    const float a2 = a * a;
    const float NdotH2 = NdotH * NdotH;

    float denom = (NdotH2 * (a2 - 1.0) + 1.0);
    denom = PI * denom * denom;

    return a2 / denom;
}

float GeometrySchlickGGX(float NdotV, float NdotL, float roughness) {
    const float r = (roughness + 1.0);
    const float k = (r * r) / 8.0;

    const float GL = NdotL / (NdotL * (1.0 - k) + k);
    const float GV = NdotV / (NdotV * (1.0 - k) + k);

    return GL * GV;
}

//////////////////////////////////////////////////////////////////////////////
// TONE MAPPING HELPER
//////////////////////////////////////////////////////////////////////////////

// See http://filmicworlds.com/blog/filmic-tonemapping-operators/
vec3 Uncharted2Tonemap(vec3 x) {
    const float A = 0.15f;
    const float B = 0.50f;
    const float C = 0.10f;
    const float D = 0.20f;
    const float E = 0.02f;
    const float F = 0.30f;

    return ((x * (A * x + C * B) + D * E) / (x * (A * x + B) + D * F)) - E / F;
}

//////////////////////////////////////////////////////////////////////////////
// MAIN BLOCK
//////////////////////////////////////////////////////////////////////////////

#if SHADOW_COMPARISON
// Explicit gradients select LOD 0 even after per-fragment early returns.
float compareSunDepth(vec2 uv, float layer, float reference) {
    return textureGrad(shadowMap, vec4(uv, layer, reference), vec2(0.0), vec2(0.0));
}

float sunPcf3x3(vec2 uv, float layer, float reference) {
    // Interpolate the [1, 2, 1] kernel between adjacent texel centers.
    // Group its four weights per axis into two bilinear taps (Castano).
    const vec2 size = vec2(textureSize(shadowMap, 0).xy);
    const vec2 grid = uv * size - 0.5;
    const vec2 center = floor(grid) + 0.5;
    const vec2 phase = fract(grid);
    const vec2 w0 = 3.0 - 2.0 * phase;
    const vec2 w1 = 1.0 + 2.0 * phase;
    const vec2 lo = (center - 1.0 + (2.0 - phase) / w0) / size;
    const vec2 hi = (center + 1.0 + phase / w1) / size;

    const float top = w0.x * compareSunDepth(lo, layer, reference)
                    + w1.x * compareSunDepth(vec2(hi.x, lo.y), layer, reference);
    const float bottom = w0.x * compareSunDepth(vec2(lo.x, hi.y), layer, reference)
                       + w1.x * compareSunDepth(hi, layer, reference);
    return (w0.y * top + w1.y * bottom) * (1.0 / 16.0);
}
#endif

float filterSunDepth(vec2 uv, float layer, float reference) {
#if SHADOW_COMPARISON
    // Match ShadowFilter in Render/Light.hpp. PCF2x2 uses a single linear comparison.
    const uint hard = 0u;
    const uint pcf3x3 = 2u;
    if (shadow.filterMode == pcf3x3) {
        return sunPcf3x3(uv, layer, reference);
    }
    vec2 sampleUV = uv;
    if (shadow.filterMode == hard) {
        // Nearest comparison can round across a texel boundary at sub-texel
        // precision. Keep Hard on the same texel as the raw depth reference.
        const vec2 size = vec2(textureSize(shadowMap, 0).xy);
        sampleUV = (floor(uv * size) + 0.5) / size;
    }
    return compareSunDepth(sampleUV, layer, reference);
#else
    const float closest = textureLod(shadowMap, vec3(uv, layer), 0.0).r;
    return reference <= closest ? 1.0 : 0.0;
#endif
}

bool sampleSunCascade(vec3 position, uint cascade, out float visibility) {
    // An invalid projection must not brighten a valid neighbour in the overlap.
    visibility = 1.0;
    const vec4 clip = shadow.lightViewProjection[cascade] * vec4(position, 1.0);
    if (clip.w <= 0.0) {
        return false;
    }
    const vec3 ndc = clip.xyz / clip.w;
    // Match shadow-depth.vert's Y flip. Vulkan depth is already in [0, 1].
    const vec2 uv = vec2(ndc.x, -ndc.y) * 0.5 + 0.5;
    if (any(lessThan(uv, vec2(0.0))) || any(greaterThanEqual(uv, vec2(1.0))) ||
        ndc.z < 0.0 || ndc.z > 1.0) {
        return false;
    }

    visibility = filterSunDepth(uv, float(cascade), ndc.z - shadow.depthBias[cascade]);
    return true;
}

// An index equal to cascadeCount denotes a receiver outside shadow coverage.
struct SunSelection {
    uint layer;
    bool overlap;
    float weight;
};

SunSelection selectSunCascade(vec3 position) {
    const float cameraDepth = -(camera.view * vec4(position, 1.0)).z;
    if (shadow.cascadeCount == 0u || cameraDepth < shadow.splitNear ||
        cameraDepth > shadow.splitFar[shadow.cascadeCount - 1u]) {
        return SunSelection(shadow.cascadeCount, false, 0.0);
    }

    // Interior splits belong to the next cascade. The final far plane is inclusive.
    uint cascade = 0u;
    while (cascade + 1u < shadow.cascadeCount && cameraDepth >= shadow.splitFar[cascade]) {
        ++cascade;
    }
    const float start = shadow.blendStart[cascade];
    const float end = shadow.splitFar[cascade];
    const bool overlap = cascade + 1u < shadow.cascadeCount && start < end && cameraDepth >= start;
    return SunSelection(cascade, overlap, overlap ? smoothstep(start, end, cameraDepth) : 0.0);
}

float sunVisibility(vec3 position, inout SunSelection selection) {
    if (selection.layer >= shadow.cascadeCount) {
        return 1.0;
    }
    float current;
    const bool valid = sampleSunCascade(position, selection.layer, current);
    // Keep diagnostics in sync with fallback to a single valid projection.
    float next;
    if (!selection.overlap || !sampleSunCascade(position, selection.layer + 1u, next)) {
        selection.overlap = false;
        if (!valid) {
            selection.layer = shadow.cascadeCount;
        }
        return current;
    }
    if (!valid) {
        selection.layer++;
        selection.overlap = false;
        return next;
    }
    return mix(current, next, selection.weight);
}

vec3 visualizeSunCascade(vec3 color, SunSelection selection) {
    const uint transitions = 2u;
    if (selection.layer >= shadow.cascadeCount || (shadow.debugMode == transitions && !selection.overlap)) {
        return color;
    }
    const vec3 palette[4] = vec3[4](vec3(0.03, 0.90, 0.19), vec3(0.04, 0.29, 1.00),
                                    vec3(1.00, 0.36, 0.02), vec3(0.65, 0.08, 1.00));
    vec3 tint = palette[selection.layer];
    if (selection.overlap) {
        tint = mix(tint, palette[selection.layer + 1u], selection.weight);
    }
    return mix(color, tint, shadow.debugMode == transitions ? 0.75 : 0.42);
}

void main() {
    outSkyboxColor = vec4(0.0);
    //////////////////////////////////////////////////////////////////////
    // CALCULATE THE FINAL COLOR
    //////////////////////////////////////////////////////////////////////

    vec4 albedo = material.color;

    #if TEXTURE_COLOR
    vec4 baseColor = texture(textureColor, TEXTURE_COLOR_UV, materialMipBias);
    albedo.rgb *= baseColor.rgb; // sRGB textures decode before filtering
    albedo.a *= baseColor.a;
    #endif

    #if IN_COLOR >= 1
    albedo = albedo * inColor0;
    #endif

    #if IN_COLOR >= 2
    albedo = albedo * inColor1;
    #endif

    #if IN_COLOR >= 3
    albedo = albedo * inColor2;
    #endif

    #if TEXTURE_NORMAL
    // Take gradients before an alpha test can discard neighbours of this fragment.
    const vec2 deltaUvX = dFdx(TEXTURE_NORMAL_UV);
    const vec2 deltaUvY = dFdy(TEXTURE_NORMAL_UV);
    # if !IN_TANGENT
    const vec3 deltaPosX = dFdx(inPositionWorldSpace);
    const vec3 deltaPosY = dFdy(inPositionWorldSpace);
    # endif
    #endif

    #if ALPHA_TO_COVERAGE
    // Keep the hard cutoff on flat regions and at the alpha endpoints.
    // A one-pixel ramp follows the filtered edge, including the material and vertex alpha.
    float width = fwidth(albedo.a);
    float coverage = step(material.alphaCutoff, albedo.a);
    if (width > 1e-5 && albedo.a > 0.0 && albedo.a < 1.0 && material.alphaCutoff <= 1.0) {
        coverage = clamp((albedo.a - material.alphaCutoff) / width + 0.5, 0.0, 1.0);
    }
    if (coverage == 0.0) {
        discard;
    }
    // Vulkan takes coverage from location 0, shared by all three color outputs.
    outSkyboxColor.a = coverage;
    #else
    if (material.alphaCutoff > 0.0 && albedo.a < material.alphaCutoff) {
        discard;
    }
    #endif

    #if DISPLAY_MODE == 1
    outSceneColor = vec4(albedo.rgb, 1.0);
    storeAuxiliary(vec4(albedo.rgb, 1.0));
    return;
    #endif

    //////////////////////////////////////////////////////////////////////
    // CALCULATE THE FINAL METALLIC & ROUGHNESS
    //////////////////////////////////////////////////////////////////////

    #if TEXTURE_METALLIC_ROUGHNESS
    const vec3 textureValue = texture(textureMetallicRoughness, TEXTURE_METALLIC_ROUGHNESS_UV, materialMipBias).rgb;

    const float metallic = material.metallic * textureValue.b;
    const float roughness = max(material.roughness * textureValue.g, 0.05);
    # else
    const float metallic = material.metallic;
    const float roughness = max(material.roughness, 0.05);
    #endif

    #if DISPLAY_MODE == 3
    outSceneColor = vec4(vec3(metallic), 1.0);
    storeAuxiliary(vec4(vec3(metallic), 1.0));
    return;
    #elif DISPLAY_MODE == 4
    outSceneColor = vec4(vec3(roughness), 1.0);
    storeAuxiliary(vec4(vec3(roughness), 1.0));
    return;
    #endif

    //////////////////////////////////////////////////////////////////////
    // CALCULATE THE FINAL NORMAL WITH THE NORMAL MAP
    //////////////////////////////////////////////////////////////////////

    // Interpolation (and extrapolation at MSAA edges) does not preserve normal length.
    const bool validNormal = dot(inNormalWorldSpace, inNormalWorldSpace) > 0.0;
    const vec3 unitNormal = validNormal ? normalize(inNormalWorldSpace) : vec3(0.0, 0.0, 1.0);

    #if DOUBLE_SIDED
    const float faceSign = gl_FrontFacing ? 1.0 : -1.0;
    #else
    const float faceSign = 1.0;
    #endif

    // Keep the geometric normal when the tangent frame is degenerate.
    vec3 normalWorldSpace = faceSign * unitNormal;
    #if TEXTURE_NORMAL
    const float mipScale = exp2(materialMipBias);
    vec3 normalTangentSpace = 2.0 * textureGrad(textureNormal, TEXTURE_NORMAL_UV, deltaUvX * mipScale, deltaUvY * mipScale).rgb - 1.0;
    normalTangentSpace.xy *= material.normalTextureScale;

    # if IN_TANGENT
    const vec3 tangentDirection = inTangent.xyz;
    # else
    // Only the sign of the UV Jacobian survives normalization. Mirroring U or V
    // changes this sign independently of whether we see the back of the face.
    // The determinant is area in UV space. Reject nearly parallel U/V gradients
    // and areas no larger than the rounding noise at the interpolated UV.
    const float determinant = deltaUvX.s * deltaUvY.t - deltaUvX.t * deltaUvY.s;
    const vec2 gradient = sqrt(deltaUvX * deltaUvX + deltaUvY * deltaUvY);
    const float noise = 1e-6 * dot(gradient.yx, abs(TEXTURE_NORMAL_UV));
    const float threshold = max(1e-4 * gradient.x * gradient.y, noise);
    const float uvSign = abs(determinant) > threshold ? sign(determinant) : 0.0;
    const vec3 tangentDirection = uvSign * (deltaPosX * deltaUvY.t - deltaPosY * deltaUvX.t);
    const vec3 vDirection = uvSign * (deltaPosY * deltaUvX.s - deltaPosX * deltaUvY.s);
    # endif

    // Gram-Schmidt via (N x T) x N. Use a relative threshold since UV derivatives vary in scale.
    const vec3 perpendicular = cross(unitNormal, tangentDirection);
    # if IN_TANGENT
    const float handedness = sign(inTangent.w);
    # else
    // glTF V points down the image, normal-map +Y points up.
    const float handedness = -sign(dot(perpendicular, vDirection));
    # endif
    const float lengthSquared = dot(perpendicular, perpendicular);
    if (validNormal && handedness != 0.0 && lengthSquared > 1e-8 * dot(tangentDirection, tangentDirection) &&
        dot(normalTangentSpace, normalTangentSpace) > 0.0) {
        const vec3 tangent = normalize(cross(perpendicular, unitNormal));
        const vec3 bitangent = handedness * cross(unitNormal, tangent);
        const mat3 tbn = mat3(tangent, bitangent, unitNormal);
        normalTangentSpace = normalize(normalTangentSpace);
        normalWorldSpace = faceSign * normalize(tbn * normalTangentSpace);
    }
    #endif

    #if DISPLAY_MODE == 2
    outSceneColor = vec4(normalWorldSpace, 1.0);
    storeAuxiliary(vec4(normalWorldSpace, 1.0));
    return;
    #endif

    //////////////////////////////////////////////////////////////////////
    // CALCULATE THE FINAL OCCLUSION
    //////////////////////////////////////////////////////////////////////

    #if TEXTURE_OCCLUSION
    const float occlusion = texture(textureOcclusion, TEXTURE_OCCLUSION_UV, materialMipBias).r;
    #else
    const float occlusion = 1.0;
    #endif

    #if DISPLAY_MODE == 5
    outSceneColor = vec4(vec3(occlusion), 1.0);
    storeAuxiliary(vec4(vec3(occlusion), 1.0));
    return;
    #elif DISPLAY_MODE == 6
    outSceneColor = vec4(vec3(occlusion, roughness, metallic), 1.0);
    storeAuxiliary(vec4(vec3(occlusion, roughness, metallic), 1.0));
    return;
    #endif

    //////////////////////////////////////////////////////////////////////
    // CALCULATE THE FINAL EMISSIVE
    //////////////////////////////////////////////////////////////////////

    #if TEXTURE_EMISSIVE
    const vec3 emissive = material.emissive * texture(textureEmissive, TEXTURE_EMISSIVE_UV, materialMipBias).rgb;
    #else
    const vec3 emissive = material.emissive;
    #endif

    #if DISPLAY_MODE == 7
    outSceneColor = vec4(emissive, 1.0);
    storeAuxiliary(vec4(emissive, 1.0));
    return;
    #endif

    //////////////////////////////////////////////////////////////////////
    // BASIC CALCULATION REQUIRED
    //////////////////////////////////////////////////////////////////////

    const vec3 viewDirection = normalize(inCameraPositionWorldSpace - inPositionWorldSpace);

    const vec3 F0 = mix(vec3(0.04), albedo.xyz, metallic);

    //////////////////////////////////////////////////////////////////////
    // CALCULATE THE LIGHTING OF THE FRAGMENT
    //////////////////////////////////////////////////////////////////////

    vec3 Lo = vec3(0.0);
    vec3 ambient = vec3(0.0);

    const float NdotV = clamp(dot(normalWorldSpace, viewDirection), 0.0, 1.0);

    #if TEXTURE_IRRADIANCE_MAP
    {
        const vec3 irradiance = texture(textureIrradianceMap, normalWorldSpace).rgb;
        const vec3 diffuse = albedo.xyz * irradiance;

        const vec3 FRoughness = fresnelSchlickRoughness(NdotV, F0, roughness);
        const vec3 kDRoughness = (vec3(1.0) - FRoughness) * (1.0 - metallic);

        // Calculate the ambient part of the irradiance
        ambient += (kDRoughness * diffuse);
    }
    #endif

    #if TEXTURE_PREFILTERED_MAP
    {
        const vec3 VreflN = reflect(-viewDirection, normalWorldSpace);

        const vec2 brdf = texture(textureBrdfLut, vec2(NdotV, roughness)).xy;

        // TODO: Put that in a push const
        const float MAX_REFLECTION_LOD = 9.0f;
        const float lod = roughness * MAX_REFLECTION_LOD;

        const vec3 reflectionFloor = textureLod(texturePrefilteredMap, VreflN, floor(lod)).rgb;
        const vec3 reflectionCeil = textureLod(texturePrefilteredMap, VreflN, ceil(lod)).rgb;
        const vec3 reflection = mix(reflectionFloor, reflectionCeil, lod - floor(lod));

        // The LUT already integrates the angle-dependent part of Schlick Fresnel.
        ambient += reflection * (F0 * brdf.x + brdf.y);
    }
    #endif

    // Debugging also shows the camera slices on surfaces facing away from the sun.
    SunSelection selection;
    if (shadow.debugMode != 0u) {
        selection = selectSunCascade(inPositionWorldSpace);
    }
#if FORWARD_PLUS
    // Each lane visits the same light index, even when its mask differs.
    // Empty words can skip 32 lights at a time. Keep the original order.
    uvec2 tile = uvec2(max(gl_FragCoord.xy - grid.origin, vec2(0.0))) / 64u;
    tile = min(tile, uvec2(grid.columns, grid.rows) - 1u);
    const float depth = -(camera.view * vec4(inPositionWorldSpace, 1.0)).z;
    const float slice = log2(max(depth, grid.nearDepth) / grid.nearDepth) * grid.depthScale;
    const uint xy = (tile.y * grid.columns + tile.x) * grid.words;
    const uint z = (grid.columns * grid.rows + uint(clamp(slice, 0.0, float(grid.slices - 1u)))) * grid.words;
    for (uint word = 0u; word < grid.words; ++word) {
        const uint bits = grid.masks[xy + word] & grid.masks[z + word];
        if (bits == 0u) continue;
        const int last = int(min((word + 1u) * 32u, lightsNb));
        for (int i = int(word * 32u); i < last; ++i) {
            if ((bits & (1u << (i & 31))) == 0u) continue;
#else
    for (int i = 0; i < lightsNb; ++i) {
#endif
        // Ambient Light (0) : No position + No direction
        // Direction (1) : Position + Direction + No falloffAngle
        // Point (2) : Position + No direction
        // Spotlight (3) : Position + Direction + fallOffAngle

        if (lights[i].type == 0) { // Ambient Light
            ambient += lights[i].color * albedo.rgb;
            continue;
        }

        // Discard light if it is too far away
        const float lightDistance = distance(lights[i].position, inPositionWorldSpace);
        if (lights[i].distance != 0.0 && lightDistance > lights[i].distance) {
            continue;
        }

        // lightDirection is the direction from the fragment to the light
        const vec3 lightDirection = lights[i].type == 1 ? normalize(-lights[i].direction) : normalize(lights[i].position - inPositionWorldSpace);
        const float NdotL = clamp(dot(normalWorldSpace, lightDirection), 0.0, 1.0);

        if (NdotL > 0.0) {
            const vec3 halfViewLightDirection = normalize(viewDirection + lightDirection);
            const float NdotH = clamp(dot(normalWorldSpace, halfViewLightDirection), 0.0, 1.0);

            const float VdotH = clamp(dot(viewDirection, halfViewLightDirection), 0.0, 1.0);
            const vec3 F = fresnelSchlick(VdotH, F0);
            const vec3 kD = (vec3(1.0) - F) * (1.0 - metallic);

            // Calculate light radiance
            const float attenuation = lights[i].type == 1 ? 1.0 : lights[i].constantAttenuation + lights[i].linearAttenuation * lightDistance + lights[i].quadraticAttenuation * (lightDistance * lightDistance);
            const vec3 radiance = lights[i].color / attenuation;

            // cook-torrance brdf
            const float NDF = DistributionGGX(NdotH, roughness); // Normal distribution (Distribution of the microfacets)
            const float G = GeometrySchlickGGX(NdotV, NdotL, roughness); // Geometric shadowing term (Microfacets shadowing)

            const float denominator = 4 * NdotV * NdotL + 0.00001;
            const vec3 specular = NDF * G * F / denominator;

            const vec3 lightFinalColor = (kD * albedo.xyz / PI + specular) * radiance * NdotL;

            // add to outgoing color to Lo
            if (lights[i].type == 3) { // Spot Light
                const float theta = dot(-lightDirection, normalize(lights[i].direction));

                if (theta > cos(lights[i].falloffAngle)) {
                    const float intensity = max(0.0, pow(theta, lights[i].falloffExponent));
                    Lo += lightFinalColor * intensity;
                }
            } else if (i == shadow.lightIndex) {
                if (shadow.debugMode == 0u) {
                    selection = selectSunCascade(inPositionWorldSpace);
                }
                Lo += lightFinalColor * sunVisibility(inPositionWorldSpace, selection);
            } else {
                Lo += lightFinalColor;
            }
        }
#if FORWARD_PLUS
        }
#endif
    }

    vec3 color = mix(ambient, ambient * occlusion, material.occlusionTextureStrength) + Lo;

    color += emissive;

    // The overlay must not inject energy into the bloom pass.
    outSceneColor = vec4(shadow.debugMode == 0u ? color : visualizeSunCascade(color, selection), 1.0);

#if MOTION_VECTORS
    storeAuxiliary(vec4(0.0));
#else
    float brightness = (color.r * 0.2126) + (color.g * 0.7152) + (color.b * 0.0722);
    if (brightness > bloom.blurThreshold) {
        storeAuxiliary(vec4(color, 1.0));
    } else {
        storeAuxiliary(vec4(0.0));
    }
#endif
}
