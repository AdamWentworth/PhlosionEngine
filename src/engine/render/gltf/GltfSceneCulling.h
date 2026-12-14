#pragma once
#include "GltfSceneAsset.h"
#include <algorithm>
#include <cmath>
#include <span>
#include <limits>

namespace engine::render::gltf::scene {
inline std::array<float, 16> gltfSceneMultiplyMatrices(const std::array<float, 16>& left,
                                          const std::array<float, 16>& right) {
    std::array<float, 16> out{};
    for (int column = 0; column < 4; ++column) {
        for (int row = 0; row < 4; ++row) {
            float sum = 0.0f;
            for (int k = 0; k < 4; ++k) {
                sum += left[static_cast<std::size_t>(k) * 4u +
                            static_cast<std::size_t>(row)] *
                       right[static_cast<std::size_t>(column) * 4u +
                             static_cast<std::size_t>(k)];
            }
            out[static_cast<std::size_t>(column) * 4u +
                static_cast<std::size_t>(row)] = sum;
        }
    }
    return out;
}

struct GltfSceneBounds {
    std::array<float,3> boundsMin{},boundsMax{};
    bool valid=false;
};
inline bool gltfSceneBoundsOutsideView(const GltfSceneBounds& primitive,
                 const std::array<float,16>& clipFromLocal) {
    if(!primitive.valid)return false;
    for (int axis = 0; axis < 3; ++axis) {
        if (!std::isfinite(primitive.boundsMin[axis]) ||
            !std::isfinite(primitive.boundsMax[axis]) ||
            primitive.boundsMin[axis] > primitive.boundsMax[axis]) return false;
    }
    // A convex box is outside only if every corner lies beyond the SAME plane.
    // Homogeneous tests also retain boxes crossing the eye/near plane.
    unsigned commonOutside = 63u;
    for (int corner = 0; corner < 8; ++corner) {
        std::array<double, 4> clip{};
        for (int row = 0; row < 4; ++row) {
            clip[row] = clipFromLocal[12 + row];
            for (int axis = 0; axis < 3; ++axis) {
                const float position = (corner & (1 << axis))
                    ? primitive.boundsMax[axis] : primitive.boundsMin[axis];
                clip[row] += static_cast<double>(clipFromLocal[axis * 4 + row]) * position;
            }
            if (!std::isfinite(clip[row])) return false;
        }
        unsigned outside = 0u;
        for (int axis = 0; axis < 3; ++axis) {
            const double slack = 1e-5 * std::max({1.0, std::abs(clip[axis]), std::abs(clip[3])});
            if (clip[3] + clip[axis] < -slack) outside |= 1u << (axis * 2);
            if (clip[3] - clip[axis] < -slack) outside |= 1u << (axis * 2 + 1);
        }
        commonOutside &= outside;
        if (!commonOutside) return false;
    }
    return commonOutside != 0u;
}

inline bool gltfScenePrimitiveOutsideView(const GltfScenePrimitive& p,const std::array<float,16>& clip) {
    if(p.skinIndex>=0)return false;
    return gltfSceneBoundsOutsideView({p.boundsMin,p.boundsMax,p.boundsValid},clip);
}
struct GltfSceneSkinBounds {
    struct Joint {
        std::size_t index; // jointCount identifies support from the undeformed mesh.
        GltfSceneBounds bounds;
    };
    std::vector<Joint> joints;
    std::size_t jointCount = 0;
    float minWeightScale = 1.0f;
    float maxWeightScale = 1.0f;
};

inline void extendGltfSceneBounds(GltfSceneBounds& bounds, const std::array<float, 3>& point) {
    if (!bounds.valid) {
        bounds = {point, point, true};
        return;
    }
    for (unsigned axis = 0; axis < point.size(); ++axis) {
        bounds.boundsMin[axis] = std::min(bounds.boundsMin[axis], point[axis]);
        bounds.boundsMax[axis] = std::max(bounds.boundsMax[axis], point[axis]);
    }
}

// Each joint only needs to bound the bind-space vertices it actually moves.
// A normalized blend lies inside the union of the transformed joint bounds.
inline GltfSceneSkinBounds prepareGltfSceneSkinBounds(const GltfScenePrimitive& primitive, std::size_t jointCount) {
    if (!primitive.boundsValid || primitive.skinIndex < 0 || primitive.vertices.empty() ||
        jointCount == 0 || jointCount > kMaxSkinJoints) return {};

    GltfSceneSkinBounds result;
    result.jointCount = jointCount;
    std::array<GltfSceneBounds, kMaxSkinJoints + 1u> bindBounds{};
    for (const auto& vertex : primitive.vertices) {
        const std::array<float, 3> position{vertex.x, vertex.y, vertex.z};
        if (!std::ranges::all_of(position, [](float value) { return std::isfinite(value); })) return {};
        const std::array<float, 4> weights{vertex.weight0, vertex.weight1, vertex.weight2, vertex.weight3};
        const std::array<float, 4> joints{vertex.joint0, vertex.joint1, vertex.joint2, vertex.joint3};
        float weightSum = 0.0f;
        for (unsigned channel = 0; channel < weights.size(); ++channel) {
            const float weight = weights[channel];
            if (!std::isfinite(weight) || weight < 0.0f) return {};
            if (weight <= 0.00001f) continue;
            const float joint = joints[channel];
            if (!std::isfinite(joint) || joint < 0.0f || joint >= jointCount || joint != std::floor(joint)) return {};
            extendGltfSceneBounds(bindBounds[static_cast<std::size_t>(joint)], position);
            weightSum += weight;
        }
        if (weightSum > 1.00001f) return {};
        if (weightSum < 0.999f) {
            extendGltfSceneBounds(bindBounds[jointCount], position);
        } else {
            // The shader keeps sums near one unnormalized and scales the
            // skinned point about the mesh origin in this narrow interval.
            result.minWeightScale = std::min(result.minWeightScale, weightSum);
            result.maxWeightScale = std::max(result.maxWeightScale, weightSum);
        }
    }
    for (std::size_t joint = 0; joint <= jointCount; ++joint) {
        if (bindBounds[joint].valid) result.joints.push_back({joint, bindBounds[joint]});
    }
    return result;
}

namespace detail {
template<class JointTransform>
inline GltfSceneBounds skinnedBounds(const GltfSceneSkinBounds& skin, const glm::mat4& model,
                                     const JointTransform& toWorld) {
    GltfSceneBounds result;
    for (const auto& joint : skin.joints) {
        const auto matrix = joint.index == skin.jointCount ? model : toWorld(joint.index);
        const auto& bounds = joint.bounds;
        // Each output axis is linear in the three input coordinates. Its
        // extrema use the low or high endpoint according to each coefficient.
        // Keep the same pairwise sums as mat4 * vec4, including the W check.
        const auto x0 = matrix[0] * bounds.boundsMin[0], x1 = matrix[0] * bounds.boundsMax[0];
        const auto y0 = matrix[1] * bounds.boundsMin[1], y1 = matrix[1] * bounds.boundsMax[1];
        const auto z0 = matrix[2] * bounds.boundsMin[2], z1 = matrix[2] * bounds.boundsMax[2];
        const auto low = (glm::min(x0, x1) + glm::min(y0, y1)) + (glm::min(z0, z1) + matrix[3]);
        const auto high = (glm::max(x0, x1) + glm::max(y0, y1)) + (glm::max(z0, z1) + matrix[3]);
        for (unsigned axis = 0; axis < 4; ++axis)
            if (!std::isfinite(low[axis]) || !std::isfinite(high[axis])) return {};
        if (std::abs(low.w - 1.0f) > 1e-5f || std::abs(high.w - 1.0f) > 1e-5f) return {};
        extendGltfSceneBounds(result, {low.x, low.y, low.z});
        extendGltfSceneBounds(result, {high.x, high.y, high.z});
    }
    if (!result.valid) return {};
    for (unsigned axis = 0; axis < 3; ++axis) {
        const float origin = model[3][axis];
        const float low = result.boundsMin[axis] - origin;
        const float high = result.boundsMax[axis] - origin;
        result.boundsMin[axis] = origin + std::min(low * skin.minWeightScale, low * skin.maxWeightScale);
        result.boundsMax[axis] = origin + std::max(high * skin.minWeightScale, high * skin.maxWeightScale);
        if (!std::isfinite(result.boundsMin[axis]) || !std::isfinite(result.boundsMax[axis])) return {};
        const float pad = 1e-4f * std::max({1.0f, std::abs(result.boundsMin[axis]), std::abs(result.boundsMax[axis])});
        result.boundsMin[axis] -= pad;
        result.boundsMax[axis] += pad;
    }
    return result;
}
} // namespace detail

inline GltfSceneBounds gltfSceneSkinnedBounds(const GltfSceneSkinBounds& skin,
        const glm::mat4& model, std::span<const glm::mat4> palette) {
    if (skin.jointCount != palette.size()) return {};
    return detail::skinnedBounds(skin, model, [&](std::size_t i) { return model * palette[i]; });
}

}
