vec3 safeNormalize(vec3 value, vec3 fallback) {
    float lengthSquared = dot(value, value);
    return lengthSquared > 1e-8 ? value * inversesqrt(lengthSquared) : fallback;
}

int decodeReviewLightingProfile(vec3 cameraForwardPacked) {
    // The camera direction is normalized everywhere it is consumed. Model
    // previews use its redundant length as a transient cross-backend profile
    // lane: 1=source bridge, 2=studio, 3=albedo-biased, 4=grazing,
    // 5=project-defined stage.
    return clamp(
        int(floor(length(cameraForwardPacked) + 0.5)) - 1,
        0,
        4);
}

vec3 applyReviewLightingProfile(vec3 composite,
                                vec3 resolvedAlbedo,
                                vec3 sourceNormal,
                                vec3 cameraForwardPacked) {
    int profile = decodeReviewLightingProfile(cameraForwardPacked);
    if (profile == 0) return max(composite, vec3(0.0));
    // The project-defined stage is evaluated inside the project material
    // functions, before this common diagnostic presentation boundary.
    if (profile == 4) return max(composite, vec3(0.0));

    vec3 albedo = max(resolvedAlbedo, vec3(0.0));
    if (profile == 1) {
        // Neutral studio: retain highlights while lifting only hard shadowed
        // regions. This is the default import-review rig.
        vec3 shadowFloor = albedo * 0.50;
        return max(
            mix(composite, max(composite, shadowFloor), 0.56),
            vec3(0.0));
    }
    if (profile == 2) {
        // Albedo-biased: primarily authored color, with a restrained amount
        // of Composite response left for gloss, translucency, and emission.
        vec3 highlight = max(composite - albedo, vec3(0.0));
        return max(
            mix(composite, albedo, 0.82) + highlight * 0.16,
            vec3(0.0));
    }

    vec3 cameraForward = safeNormalize(
        cameraForwardPacked,
        vec3(0.0, -0.6139406, -0.7893522));
    vec3 cameraRight = safeNormalize(
        cross(cameraForward, vec3(0.0, 1.0, 0.0)),
        vec3(1.0, 0.0, 0.0));
    vec3 normal = safeNormalize(sourceNormal, vec3(0.0, 1.0, 0.0));
    float grazing = pow(abs(dot(normal, cameraRight)), 0.70);
    vec3 grazingSurface = albedo * (0.36 + 0.78 * grazing);
    vec3 highlight = max(composite - albedo, vec3(0.0));
    return max(
        mix(max(composite, albedo * 0.34), grazingSurface, 0.62) +
            highlight * 0.20,
        vec3(0.0));
}

vec3 rrtAndOdtFit(vec3 value) {
    vec3 a = value * (value + 0.0245786) - 0.000090537;
    vec3 b = value * (0.983729 * value + 0.4329510) + 0.238081;
    return a / b;
}

vec3 tonemapACESFilmic(vec3 color, float exposure) {
    if (WORLD_SCENE_RADIANCE) return color;
    const mat3 inputTransform = mat3(
        vec3(0.59719, 0.07600, 0.02840),
        vec3(0.35458, 0.90834, 0.13383),
        vec3(0.04823, 0.01566, 0.83777));
    const mat3 outputTransform = mat3(
        vec3( 1.60475, -0.10208, -0.00327),
        vec3(-0.53108,  1.10813, -0.07276),
        vec3(-0.07367, -0.00605,  1.07602));
    color *= exposure / 0.6;
    color = inputTransform * color;
    color = rrtAndOdtFit(color);
    return clamp(outputTransform * color, 0.0, 1.0);
}

vec3 linearToSrgb(vec3 color) {
    color = max(color, vec3(0.0));
    vec3 low = color * 12.92;
    vec3 high = 1.055 * pow(color, vec3(1.0 / 2.4)) - 0.055;
    return mix(low, high, step(vec3(0.0031308), color));
}

vec3 encodeClampedLinearColor(vec3 linearColor) {
    // Clamp to the normalized output range before the standard sRGB transfer.
    return linearToSrgb(clamp(linearColor, 0.0, 1.0));
}

float distributionGGX(float normalDotHalf, float roughness) {
    float alpha = roughness * roughness;
    float alphaSquared = alpha * alpha;
    float denominator = normalDotHalf * normalDotHalf * (alphaSquared - 1.0) + 1.0;
    return alphaSquared / max(3.14159265 * denominator * denominator, 1e-5);
}

float geometrySchlickGGX(float normalDotView, float roughness) {
    float radius = roughness + 1.0;
    float k = radius * radius * 0.125;
    return normalDotView / max(normalDotView * (1.0 - k) + k, 1e-5);
}

vec3 fresnelSchlick(float cosineTheta, vec3 reflectanceAtNormal) {
    float factor = pow(clamp(1.0 - cosineTheta, 0.0, 1.0), 5.0);
    return reflectanceAtNormal + (vec3(1.0) - reflectanceAtNormal) * factor;
}

#include "world_environment.glsl"

vec3 evaluateDirectPbr(vec3 normal,
                       vec3 view,
                       vec3 light,
                       vec3 albedo,
                       vec3 reflectanceAtNormal,
                       float roughness,
                       float metallic,vec3 diffuseFactor,float specularFactor) {
    float normalDotLight = max(dot(normal, light), 0.0);
    float normalDotView = max(dot(normal, view), 0.0);
    if (normalDotLight <= 0.0 || normalDotView <= 0.0) return vec3(0.0);
    vec3 halfVector = safeNormalize(view + light, normal);
    float normalDotHalf = max(dot(normal, halfVector), 0.0);
    float viewDotHalf = max(dot(view, halfVector), 0.0);
    float distribution = distributionGGX(normalDotHalf, roughness);
    float geometry = geometrySchlickGGX(normalDotView, roughness) *
                     geometrySchlickGGX(normalDotLight, roughness);
    vec3 fresnel = fresnelSchlick(viewDotHalf, reflectanceAtNormal);
    vec3 specular = distribution * geometry * fresnel /
                    max(4.0 * normalDotView * normalDotLight, 1e-4);
    vec3 diffuseWeight = (vec3(1.0) - fresnel) * (1.0 - metallic);
    vec3 directIntensity = ENV_SUN.w > 0.5 ? environmentLightRadiance() : vec3(0.72 * 3.14159265);
    return (diffuseWeight * albedo / 3.14159265 * diffuseFactor + specular * specularFactor * environmentGlobalSpecularTint()) *
           directIntensity * normalDotLight;
}

vec4 sampleWorldMaterialTexture(sampler2D map,
                                vec2 uv,
                                float textureDetailLodBias) {
    float lodScale = exp2(textureDetailLodBias);
    return textureGrad(
        map,
        uv,
        dFdx(uv) * lodScale,
        dFdy(uv) * lodScale);
}

vec3 mappedWorldNormal(vec2 uv,
                       vec3 position,
                       vec3 sourceNormal,
                       vec4 sourceTangent,
                       sampler2D map,
                       float textureDetailLodBias,
                       float normalScale) {
    float faceDirection = worldMaterialFrontFace(gl_FrontFacing) ? 1.0 : -1.0;
    vec3 normal = safeNormalize(sourceNormal, vec3(0.0, 1.0, 0.0)) * faceDirection;
    if (normalScale <= 0.0) return normal;
    vec3 texel = sampleWorldMaterialTexture(
        map, uv, textureDetailLodBias).xyz;
    vec2 mappedXY = (texel.xy * 2.0 - 1.0) * max(normalScale, 0.0) * 1.25;
    float authoredZ = texel.z * 2.0 - 1.0;
    float reconstructedZ = sqrt(max(1.0 - clamp(dot(mappedXY, mappedXY), 0.0, 1.0), 0.0));
    // Two-channel normal maps are commonly decoded into RGBA with a constant
    // blue channel of either 0 or 255; neither value is authored Z.
    // Reconstruct Z in both sentinel cases.
    float reconstructPackedZ =
        texel.z <= (1.5 / 255.0) || texel.z >= (253.5 / 255.0)
            ? 1.0
            : 0.0;
    float mappedZ = mix(authoredZ, reconstructedZ, reconstructPackedZ);
    vec3 tangentNormal = safeNormalize(vec3(mappedXY, mappedZ), vec3(0.0, 0.0, 1.0));

    vec3 tangent = sourceTangent.xyz;
    if (dot(tangent, tangent) > 1e-6 && abs(sourceTangent.w) > 0.5) {
        tangent = safeNormalize(tangent - normal * dot(normal, tangent), vec3(1.0, 0.0, 0.0));
        vec3 bitangent = safeNormalize(cross(normal, tangent), vec3(0.0, 0.0, 1.0)) *
                         (sourceTangent.w < 0.0 ? -1.0 : 1.0) *
                         (worldMaterialMirrored() ? -1.0 : 1.0);
        if (!worldMaterialFrontFace(gl_FrontFacing)) {
            tangent = -tangent;
            bitangent = -bitangent;
        }
        return safeNormalize(
            tangent * tangentNormal.x + bitangent * tangentNormal.y + normal * tangentNormal.z,
            normal);
    }

    vec3 positionDx = dFdx(position);
    vec3 positionDy = dFdy(position);
    vec2 uvDx = dFdx(uv);
    vec2 uvDy = dFdy(uv);
    vec3 tangentPerp = cross(positionDy, normal);
    vec3 bitangentPerp = cross(normal, positionDx);
    vec3 tangentFromDerivatives = tangentPerp * uvDx.x + bitangentPerp * uvDy.x;
    vec3 bitangentFromDerivatives = tangentPerp * uvDx.y + bitangentPerp * uvDy.y;
    float determinant = max(
        dot(tangentFromDerivatives, tangentFromDerivatives),
        dot(bitangentFromDerivatives, bitangentFromDerivatives));
    float scale = determinant > 1e-10 ? faceDirection * inversesqrt(determinant) : 0.0;
    return safeNormalize(
        tangentFromDerivatives * (tangentNormal.x * scale) +
        bitangentFromDerivatives * (tangentNormal.y * scale) +
        normal * tangentNormal.z,
        normal);
}

WorldSurfaceMaterial prepareWorldMaterial(vec3 albedo,
                                         vec2 uv,
                                         vec3 position,
                                         vec3 sourceNormal,
                                         vec4 sourceTangent,
                                         sampler2D normalMap,
                                         sampler2D metallicRoughnessMap,
                                         sampler2D occlusionMap,
                                         float textureDetailLodBias,
                                         vec4 factors,
                                         float dielectricSpecularIntensity,
                                         bool useMetallicRoughnessMap) {
#ifdef WORLD_LAYERED_MATERIAL_INDEX
    if(WORLD_LAYERED_MATERIAL_INDEX!=0u)
        return worldLayeredSurface(WORLD_LAYERED_MATERIAL_INDEX,uv,position,sourceNormal,sourceTangent,textureDetailLodBias);
#endif
    vec3 normal = mappedWorldNormal(
        uv,
        position,
        sourceNormal,
        sourceTangent,
        normalMap,
        textureDetailLodBias,
        factors.x);
    vec4 orm = useMetallicRoughnessMap
        ? sampleWorldMaterialTexture(
              metallicRoughnessMap, uv, textureDetailLodBias)
        : vec4(1.0);
    float metallic = clamp(orm.b * factors.y, 0.0, 1.0);
    float roughness = environmentMaterialRoughness(orm.g * factors.z);
    float occlusion = mix(
        1.0,
        sampleWorldMaterialTexture(
            occlusionMap, uv, textureDetailLodBias).r,
        factors.w);
    float dielectricSpecular = dielectricSpecularIntensity >= 0.0
        ? clamp(dielectricSpecularIntensity, 0.0, 1.0) *
              clamp(orm.a, 0.0, 1.0)
        : worldMaterialDielectricReflectance;
    environmentWetMaterial(position, normal, albedo, roughness, dielectricSpecular, metallic, sourceNormal);
    WorldSurfaceMaterial surface;
    surface.albedo = albedo;
    surface.normal = normal;
    surface.orm = orm;
    surface.metallic = metallic;
    surface.roughness = roughness;
    surface.occlusion = occlusion;
    surface.dielectricSpecular = dielectricSpecular;
    return surface;
}

// Lighting consumes evaluated attributes; material textures and coverage stay in the producer.
vec3 lightWorldSurface(WorldSurfaceMaterial surface,
                      vec3 emissive,
                      vec3 position,
                      vec3 sourceNormal,
                      vec3 cameraPosition,
                      vec3 cameraForwardPacked,
                      vec3 cameraTarget,
                      sampler2D environmentMap,
                      float dielectricSpecularIntensity,
                      float specularIblScale) {
    // Evaluated PBR already contains wetness; haze must not dampen it again.
    environmentWetMaterialApplied = 1.0;
    vec3 albedo = worldWetEmissiveColor(surface.albedo,emissive);
    vec3 normal = surface.normal;
    vec4 orm = surface.orm;
    float metallic = surface.metallic;
    float roughness = surface.roughness;
    float occlusion = surface.occlusion;
    float dielectricSpecular = surface.dielectricSpecular;
    vec3 cameraForward = safeNormalize(
        cameraForwardPacked,
        normalize(vec3(0.0, -0.6139406, -0.7893522)));
    vec3 cameraRight = cross(cameraForward, vec3(0.0, 1.0, 0.0));
    if (dot(cameraRight, cameraRight) < 1e-6) {
        cameraRight = cross(cameraForward, vec3(0.0, 0.0, 1.0));
    }
    cameraRight = safeNormalize(cameraRight, vec3(1.0, 0.0, 0.0));
    vec3 view = safeNormalize(cameraPosition - position, -cameraForward);
    vec3 lightPosition =
        cameraPosition + cameraRight * 0.5 - cameraForward * 0.8660254;
    vec3 light = ENV_SUN.w > 0.5 ? environmentLightDirection() : safeNormalize(
        lightPosition - cameraTarget, vec3(0.45, 0.86, 0.24));
    vec3 reflectanceAtNormal = mix(
        vec3(dielectricSpecular),
        albedo,
        metallic);

    if(worldContactPrepass())return safeNormalize(sourceNormal,normal)*.5+.5;
    vec4 contact=worldContactVisibility(position,safeNormalize(sourceNormal,normal),cameraPosition);
    float rawContact=min(occlusion,worldContactDiffuseVisibility(contact,normal,view));
    vec4 contactResponse=worldContactResponse(rawContact,worldContactSpecularVisibility(contact,normal,view,roughness),0.0);
    float contactOcclusion=min(occlusion,contactResponse.x);
    vec3 directContact=environmentDiffuseOcclusion(contactResponse.z,albedo);
    // Preserve the established direct-light lobe during this reflection pass.
    float directRoughness = max(roughness, .16);
    vec3 direct = evaluateDirectPbr(
        normal, view, light, albedo, reflectanceAtNormal, directRoughness, metallic,directContact,contactResponse.w);
    direct += environmentStandardLocalPbr(position,normal,view,albedo,reflectanceAtNormal,directRoughness,metallic,contactOcclusion,directContact,contactResponse.w);

    float normalDotView = max(dot(normal, view), 0.0);
    vec3 fresnel = fresnelSchlickRoughness(
        normalDotView, reflectanceAtNormal, roughness);
    vec3 diffuseWeight = (vec3(1.0) - fresnel) * (1.0 - metallic);
    vec3 reflection = reflect(-view, normal);
    vec3 environmentIrradiance =
        ENV_SUN.w > 0.5 ? worldIndirectAmbient(position,normal) * 3.14159265 :
        3.14159265 * sampleNeutralEnvironment(environmentMap, normal, 1.0);
    vec3 environmentRadiance =
        ENV_SUN.w > 0.5 ? ENV_AMBIENT.rgb * 0.5 :
        sampleNeutralEnvironment(environmentMap, reflection, roughness);
    environmentRadiance = worldReflectionRadiance(environmentRadiance, position, normal, view, roughness);
    environmentRadiance *= contactResponse.y;
    vec3 singleScattering;
    vec3 multiScattering;
    computeMultiscattering(
        normal,
        view,
        reflectanceAtNormal,
        roughness,
        singleScattering,
        multiScattering);
    environmentIndirectScattering(normal, view, reflectanceAtNormal, roughness, singleScattering, multiScattering);
    vec3 indirectOcclusion = environmentDiffuseOcclusion(contactOcclusion, albedo);
    vec3 cosineWeightedIrradiance = environmentIrradiance / 3.14159265;
    vec3 totalScattering = singleScattering + multiScattering;
    float remainingEnergy = 1.0 - max(
        max(totalScattering.r, totalScattering.g), totalScattering.b);
    vec3 diffuseIbl = albedo * (1.0 - metallic) * max(remainingEnergy, 0.0) *
                      cosineWeightedIrradiance * (worldIndirectEnabled()?1.0:1.26) * indirectOcclusion;
    vec3 reflectionResponse = environmentReflectionResponse(normal, view, reflectanceAtNormal, roughness, albedo, rawContact, singleScattering);
    vec3 specularIbl =
        (environmentRadiance * reflectionResponse +
         multiScattering * cosineWeightedIrradiance) * environmentSpecularScale(0.44);
    specularIbl *= clamp(specularIblScale, 0.0, 1.0);
    specularIbl *= computeSpecularOcclusion(normalDotView, occlusion, roughness);
    vec3 ambient = diffuseWeight * albedo * (ENV_SUN.w > 0.5 ? ENV_AMBIENT.rgb * indirectOcclusion : vec3(0.56));
    if(worldIndirectEnabled())ambient=vec3(0.0);
    vec3 shaded = direct + diffuseIbl + specularIbl + ambient;


    return max(shaded + worldReflectionEmission(emissive), vec3(0.0));
}

vec3 evaluateWorldMaterial(vec3 albedo,
                           vec2 uv,
                           vec3 position,
                           vec3 sourceNormal,
                           vec4 sourceTangent,
                           vec3 cameraPosition,
                           vec3 cameraForwardPacked,
                           vec3 cameraTarget,
                           sampler2D normalMap,
                           sampler2D metallicRoughnessMap,
                           sampler2D occlusionMap,
                           sampler2D emissiveMap,
                           sampler2D environmentMap,
                           float textureDetailLodBias,
                           vec4 factors,
                           vec3 emissiveFactor,
                           float dielectricSpecularIntensity,
                           float specularIblScale,
                           bool useMetallicRoughnessMap) {
    WorldSurfaceMaterial surface;
    vec3 storedEmission;
    bool storedSurface=worldStoredSurface(position,surface,storedEmission);
    if(!storedSurface)surface=prepareWorldMaterial(
        albedo, uv, position, sourceNormal, sourceTangent, normalMap,
        metallicRoughnessMap, occlusionMap, textureDetailLodBias, factors,
        dielectricSpecularIntensity, useMetallicRoughnessMap);
#ifdef PHLOSION_WORLD_SURFACE_CAPTURE
    vec3 surfaceEmission = clamp(sampleWorldMaterialTexture(
        emissiveMap, uv, textureDetailLodBias).rgb, 0.0, 1.0) *
        max(emissiveFactor, vec3(0.0));
    storeWorldSurface(surface, surfaceEmission);
    return vec3(0.0);
#else
    vec3 emissive = storedSurface ? storedEmission : clamp(
        sampleWorldMaterialTexture(emissiveMap, uv, textureDetailLodBias).rgb,
        0.0, 1.0) * max(emissiveFactor, vec3(0.0));
    return lightWorldSurface(surface, emissive, position, sourceNormal,
        cameraPosition, cameraForwardPacked, cameraTarget, environmentMap,
        dielectricSpecularIntensity, specularIblScale);
#endif
}
