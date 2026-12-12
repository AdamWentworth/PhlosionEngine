#pragma once

#include <cstdint>
#include <span>
#include <vector>

#include <glm/mat3x3.hpp>
#include <glm/vec3.hpp>

namespace engine::collision {

struct ClothLink {
    std::uint32_t a = 0, b = 0;
    float stiffness = 1.f;
};

struct ClothCapsule {
    glm::vec3 a{}, b{};
    float radius = 0.f;
};

// Limits a render proxy's proposed displacement against the same moving
// capsules used by the solver. The original animated point remains a valid
// fallback when it starts inside an approximate capsule.
glm::vec3 limitClothSkinDisplacement(glm::vec3 displacement, std::span<const glm::vec3> contactPoints,
                                    std::span<const ClothCapsule> colliders, float margin, bool keepDirection = false);

struct ClothPatchSettings {
    float damping = 7.f;
    float follow = 50.f;
    float maxSpeed = 3.f;
    int substeps = 2;
    int iterations = 6;
    bool preserveAuthoredContact = false;
};

struct ClothPatchMetrics {
    std::uint32_t contacts = 0;
    float peakOffset = 0.f;
    float peakTravelRatio = 0.f;
    float peakTravelOvershoot = 0.f;
    float peakEdgeStrain = 0.f;
    float peakPinError = 0.f;
};

// Advances a garment patch in world-space meters. Animated sample positions
// provide the moving rest shape. A zero travel distance pins a particle to it.
class ClothPatch {
public:
    ClothPatch(std::vector<float> travel, std::vector<ClothLink> links, ClothPatchSettings settings = {});
    void reset(std::span<const glm::vec3> targets);
    // Moves the entire simulation state, including velocity history, through a
    // rigid rotation about an actor pivot. Useful on discontinuous body turns.
    void transport(glm::vec3 pivot, const glm::mat3& rotation);
    // Interpolates the targets through missed fixed updates while keeping the
    // integration step unchanged.
    void advance(float tickSeconds, std::span<const glm::vec3> targets,
                 std::span<const ClothCapsule> colliders, glm::vec3 acceleration, int ticks = 1);
    std::span<const glm::vec3> positions() const { return position_; }
    const ClothPatchMetrics& metrics() const { return metrics_; }

private:
    void validateTargets(std::span<const glm::vec3>) const;
    void measure(std::span<const glm::vec3> targets);
    std::vector<float> travel_;
    std::vector<ClothLink> links_;
    ClothPatchSettings settings_;
    std::vector<glm::vec3> position_, previous_, previousTargets_, targets_;
    std::vector<std::uint8_t> touched_;
    std::vector<ClothCapsule> previousCapsules_, capsules_;
    std::vector<float> restLength_;
    ClothPatchMetrics metrics_;
};

} // namespace engine::collision
