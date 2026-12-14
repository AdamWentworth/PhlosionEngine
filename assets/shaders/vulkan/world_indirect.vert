#version 450
#extension GL_EXT_control_flow_attributes : require
#extension GL_ARB_shader_draw_parameters : require
#extension GL_EXT_nonuniform_qualifier : require
#extension GL_GOOGLE_include_directive : require
#include "world_wind_vertex.glsl"
#include "world_foliage_geometry.glsl"

layout(location = 0) in vec3 inPosition;
layout(location = 1) in vec2 inUv;
layout(location = 2) in vec4 inColor;
layout(location = 3) in vec3 inNormal;
layout(location = 4) in vec4 inJoints;
layout(location = 5) in vec4 inWeights;
layout(location = 6) in vec4 inTangent;
layout(location = 7) in vec2 inSourceUv1;
layout(location = 8) in vec2 inSourceUv2;

layout(std430, set = 1, binding = 3) readonly buffer WorldSkinMatrices {
    mat4 matrices[];
} worldSkin;
layout(std430, set = 1, binding = 4) readonly buffer WorldInstanceWords {
    vec4 words[];
} worldInstances;

#include "world_indirect_state.glsl"

layout(set = 0, binding = 1) uniform sampler2D normalTextures[PHLOSION_VULKAN_MAX_INDEXED_WORLD_MATERIALS];
layout(set = 0, binding = 5) uniform sampler2D environmentTextures[PHLOSION_VULKAN_MAX_INDEXED_WORLD_MATERIALS];

layout(push_constant) uniform WorldIndirectPushConstants {
    mat4 viewProjection;
    uvec4 batchParams;
} pushData;

layout(location = 0) out vec2 vertexUv;
layout(location = 1) out vec4 vertexColor;
layout(location = 2) out vec3 vertexNormal;
layout(location = 3) out vec4 vertexTangent;
layout(location = 4) out vec3 worldPosition;
layout(location = 5) out vec3 vertexGenerated;
layout(location = 6) out vec2 vertexSourceUv1;
layout(location = 7) out vec2 vertexSourceUv2;
layout(location = 8) flat out uint drawStateIndex;

mat4 vertexSkinMatrix(int index) { return worldSkin.matrices[index]; }
#include "world_skinning.glsl"

void main() {
    uint stateIndex = pushData.batchParams.x + uint(gl_DrawIDARB);
    WorldIndirectDrawState drawState = worldIndirectDraws.states[stateIndex];
    int firstWord = int(drawState.drawParams.y) + int(gl_InstanceIndex) * 6;
    mat4 instanceModel = mat4(
        worldInstances.words[firstWord + 0],
        worldInstances.words[firstWord + 1],
        worldInstances.words[firstWord + 2],
        worldInstances.words[firstWord + 3]);
    vec4 instanceColor = worldInstances.words[firstWord + 4];
    vec4 skinningParams = worldInstances.words[firstWord + 5];

    vec3 localPosition = inPosition;
    vec3 localNormal = inNormal;
    vec3 localTangent = inTangent.xyz;
    float outlineExtrude = max(drawState.shadingParams.z, 0.0);
    float normalLengthSquared = dot(localNormal, localNormal);
    if (outlineExtrude > 0.0 && normalLengthSquared > 1e-10) {
        localPosition += localNormal * inversesqrt(normalLengthSquared) * outlineExtrude;
    }
#ifdef PHLOSION_PROJECT_MATERIAL
#include "project_world_indirect_vertex_evaluation.glsl"
#endif

    if (skinningParams.x > 0.5) {
        applySkinning(localPosition, localNormal, localTangent, skinningParams);
    }

    vec4 transformedPosition = instanceModel * vec4(localPosition, 1.0);
    vec4 clip = pushData.viewProjection * transformedPosition;
    clip.y = -clip.y;
    clip.z = (clip.z + clip.w) * 0.5;
    clip.z -= max(drawState.materialParams.z, 0.0) * clip.w;
    gl_Position = clip;

    vertexUv = inUv;
    vertexSourceUv1 = inSourceUv1;
    vertexSourceUv2 = inSourceUv2;
    vertexColor = inColor * instanceColor;
    mat3 normalMatrix = mat3(instanceModel);
    vertexNormal = normalize(normalMatrix * localNormal);
    vec3 transformedTangent = normalMatrix * localTangent;
    float tangentLengthSquared = dot(transformedTangent, transformedTangent);
    if (tangentLengthSquared > 1e-10) {
        transformedTangent *= inversesqrt(tangentLengthSquared);
    }
    vertexTangent = vec4(transformedTangent, inTangent.w);
    worldPosition = transformedPosition.xyz;
    vec3 generatedSpan = max(
        drawState.specializedRect1.xyz - drawState.specializedRect0.xyz,
        vec3(1e-5));
    vertexGenerated = clamp(
        (inPosition - drawState.specializedRect0.xyz) / generatedSpan,
        vec3(0.0),
        vec3(1.0));
    drawStateIndex = stateIndex;
}
