// Load each joint transform once for all three attributes. Keep the
// per-influence accumulation order and any unweighted part of the vertex.
mat4 loadSkinMatrix(
    int jointIndex,
    int matrixCount,
    int baseMatrixIndex,
    float skinningMode) {
    mat4 primary = vertexSkinMatrix(baseMatrixIndex + jointIndex);
    if (skinningMode > 0.5) {
        mat4 secondary = vertexSkinMatrix(baseMatrixIndex + matrixCount + jointIndex);
        return primary * secondary;
    }
    return primary;
}

void applySkinning(inout vec3 position, inout vec3 normal, inout vec3 tangent, vec4 skinningParams) {
    int matrixCount = int(skinningParams.z + 0.5);
    int baseMatrixIndex = int(skinningParams.w + 0.5);
    vec3 p = vec3(0.0), n = vec3(0.0), t = vec3(0.0);
    float totalWeight = 0.0;
    [[unroll]] for (int influence = 0; influence < 4; ++influence) {
        float weight = inWeights[influence];
        int jointIndex = int(inJoints[influence] + 0.5);
        if (weight <= 0.00001 || jointIndex < 0 || jointIndex >= matrixCount) continue;
        mat4 skin = loadSkinMatrix(jointIndex, matrixCount, baseMatrixIndex, skinningParams.y);
        p += (skin * vec4(position, 1.0)).xyz * weight;
        n += (skin * vec4(normal, 0.0)).xyz * weight;
        t += (skin * vec4(tangent, 0.0)).xyz * weight;
        totalWeight += weight;
    }
    if (totalWeight <= 0.00001) return;
    if (totalWeight < 0.999) {
        p += position * (1.0 - totalWeight);
        n += normal * (1.0 - totalWeight);
        t += tangent * (1.0 - totalWeight);
    }
    position = p;
    normal = n;
    tangent = t;
}
