#include "ClothPatch.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>
#include <utility>

#include <glm/geometric.hpp>

namespace engine::collision {
namespace {
constexpr std::size_t maxCapsules = 64;
constexpr float epsilon = 1.e-6f;

bool finite(glm::vec3 value) {
    return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
}

bool positive(float value) {
    return std::isfinite(value) && value > 0.f;
}

glm::vec3 limitLength(glm::vec3 value, float limit) {
    const float length2 = glm::dot(value, value);
    if (length2 > limit * limit) value *= limit / std::sqrt(length2);
    return value;
}

glm::vec3 nearestPoint(glm::vec3 point, const ClothCapsule& capsule) {
    const glm::vec3 axis = capsule.b - capsule.a;
    const float length2 = glm::dot(axis, axis);
    if (length2 <= epsilon * epsilon) return capsule.a;
    return capsule.a + axis * std::clamp(glm::dot(point - capsule.a, axis) / length2, 0.f, 1.f);
}
}

glm::vec3 limitClothSkinDisplacement(glm::vec3 displacement, std::span<const glm::vec3> contactPoints,
                                    std::span<const ClothCapsule> colliders, float margin, bool keepDirection) {
    const float reach = glm::length(displacement);
    if (reach <= epsilon) return displacement;
    // Capsule distance is convex. A tangent plane at the authored point is
    // conservative and preserves tangential and outward motion.
    for (int pass = 0; pass < 2; ++pass) {
        bool modified = false;
        for (const auto point : contactPoints) {
            for (const auto& capsule : colliders) {
                const glm::vec3 away = point - nearestPoint(point, capsule);
                const float distance2 = glm::dot(away, away);
                const float shell = capsule.radius + margin;
                if (distance2 >= (shell + reach) * (shell + reach) || distance2 <= epsilon * epsilon) continue;
                const float distance = std::sqrt(distance2);
                const auto normal = away / distance;
                const float permitted = std::max(0.f, distance - shell);
                const float inward = glm::dot(displacement, normal);
                if (inward < -permitted) {
                    if (keepDirection) displacement *= permitted / -inward;
                    else displacement -= normal * (inward + permitted);
                    modified = true;
                }
            }
        }
        if (!modified) break;
    }
    return limitLength(displacement, reach);
}

ClothPatch::ClothPatch(std::vector<float> travel, std::vector<ClothLink> links, ClothPatchSettings settings)
    : travel_(std::move(travel)), links_(std::move(links)), settings_(settings),
      targets_(travel_.size()), touched_(travel_.size()) {
    if (travel_.empty() || travel_.size() > 2048 || links_.size() > 24000 ||
        settings_.substeps < 1 || settings_.substeps > 8 || settings_.iterations < 1 || settings_.iterations > 16 ||
        !positive(settings_.damping) || !positive(settings_.follow) || !positive(settings_.maxSpeed))
        throw std::invalid_argument("Invalid cloth patch settings");
    for (const float distance : travel_) {
        if (!std::isfinite(distance) || distance < 0.f || distance > 2.f)
            throw std::invalid_argument("Cloth travel must be between zero and two meters");
    }
    for (const auto& link : links_) {
        if (link.a >= travel_.size() || link.b >= travel_.size() ||
            link.a == link.b || !positive(link.stiffness) || link.stiffness > 1.f)
            throw std::invalid_argument("Invalid cloth link");
    }
    std::erase_if(links_, [&](const auto& link) { return travel_[link.a] == 0.f && travel_[link.b] == 0.f; });
    restLength_.resize(links_.size());
}

void ClothPatch::validateTargets(std::span<const glm::vec3> targets) const {
    if (targets.size() != travel_.size() || !std::ranges::all_of(targets, finite))
        throw std::invalid_argument("Cloth patch needs one finite target per particle");
}

void ClothPatch::reset(std::span<const glm::vec3> targets) {
    validateTargets(targets);
    position_.assign(targets.begin(), targets.end());
    previous_ = position_;
    previousTargets_ = position_;
    previousCapsules_.clear();
    metrics_ = {};
}

void ClothPatch::transport(glm::vec3 pivot, const glm::mat3& rotation) {
    const auto rotate = [&](glm::vec3 point) { return pivot + rotation * (point - pivot); };
    for (std::size_t i = 0; i < position_.size(); ++i) {
        position_[i] = rotate(position_[i]);
        previous_[i] = rotate(previous_[i]);
        previousTargets_[i] = rotate(previousTargets_[i]);
    }
    for (auto& capsule : previousCapsules_) {
        capsule.a = rotate(capsule.a);
        capsule.b = rotate(capsule.b);
    }
}

void ClothPatch::advance(float tickSeconds, std::span<const glm::vec3> targets,
                         std::span<const ClothCapsule> colliders, glm::vec3 acceleration, int ticks) {
    validateTargets(targets);
    if (!positive(tickSeconds) || tickSeconds > .1001f || ticks < 1 || ticks > 8 ||
        !finite(acceleration) || colliders.size() > maxCapsules ||
        !std::ranges::all_of(colliders, [](const auto& c) { return finite(c.a) && finite(c.b) && positive(c.radius); }))
        throw std::invalid_argument("Invalid cloth step");
    if (position_.empty()) reset(targets);
    if (previousCapsules_.size() != colliders.size()) previousCapsules_.assign(colliders.begin(), colliders.end());
    // A substep moves capsules once and then tests them for every free
    // particle and solver iteration. Cache projections without changing order.
    struct Segment {
        glm::vec3 axis;
        float length2;
        glm::vec3 low, high;
        glm::vec3 nearest(glm::vec3 point, glm::vec3 a) const {
            if (length2 <= epsilon * epsilon) return a;
            return a + axis * std::clamp(glm::dot(point - a, axis) / length2, 0.f, 1.f);
        }
    };
    std::array<Segment, maxCapsules> segments;
    capsules_.resize(colliders.size());
    std::ranges::fill(touched_, 0);

    const int substeps = settings_.substeps * ticks;
    const float dt = tickSeconds / settings_.substeps;
    const float retain = std::exp(-settings_.damping * dt);
    for (int step = 1; step <= substeps; ++step) {
        const float fraction = static_cast<float>(step) / substeps;
        for (std::size_t i = 0; i < targets_.size(); ++i) {
            targets_[i] = previousTargets_[i] + (targets[i] - previousTargets_[i]) * fraction;
            const glm::vec3 current = position_[i];
            if (travel_[i] == 0.f) {
                position_[i] = targets_[i];
            } else {
                // Damping acts on motion relative to the moving seam. World-space
                // damping alone would make fabric hit its limit during any steady run.
                const auto targetStep = (targets[i] - previousTargets_[i]) / static_cast<float>(substeps);
                const auto relative = limitLength((current - previous_[i] - targetStep) * retain, settings_.maxSpeed * dt);
                position_[i] += targetStep + relative +
                    (acceleration + (targets_[i] - targetStep - current) * settings_.follow) * (dt * dt);
            }
            previous_[i] = current;
        }
        for (std::size_t i = 0; i < colliders.size(); ++i) {
            const auto& old = previousCapsules_[i];
            const auto& next = colliders[i];
            capsules_[i] = {old.a + (next.a - old.a) * fraction,
                            old.b + (next.b - old.b) * fraction, next.radius};
            auto& segment = segments[i];
            const auto& capsule = capsules_[i];
            segment.axis = capsule.b - capsule.a;
            segment.length2 = glm::dot(segment.axis, segment.axis);
            // Bound the actual clamped projection, including rounding at t=1.
            const auto end = capsule.a + segment.axis;
            segment.low = glm::min(capsule.a, end);
            segment.high = glm::max(capsule.a, end);
        }
        for (std::size_t i = 0; i < links_.size(); ++i) {
            const auto& edge = links_[i];
            restLength_[i] = glm::length(targets_[edge.b] - targets_[edge.a]);
        }
        for (int pass = 0; pass < settings_.iterations; ++pass) {
            for (std::size_t i = 0; i < links_.size(); ++i) {
                const auto& edge = links_[i];
                const float wa = travel_[edge.a] > 0.f ? 1.f : 0.f;
                const float wb = travel_[edge.b] > 0.f ? 1.f : 0.f;
                const glm::vec3 difference = position_[edge.b] - position_[edge.a];
                const float length = glm::length(difference);
                if (length <= epsilon) continue;
                const glm::vec3 change = difference * (edge.stiffness * (length - restLength_[i]) / ((wa + wb) * length));
                position_[edge.a] += change * wa;
                position_[edge.b] -= change * wb;
            }
            for (std::size_t i = 0; i < position_.size(); ++i) {
                if (travel_[i] == 0.f) continue;
                auto& point = position_[i];
                for (std::size_t c = 0; c < capsules_.size(); ++c) {
                    const auto& capsule = capsules_[c];
                    const auto& segment = segments[c];
                    // Recheck the current point after each correction. A prior
                    // capsule may have moved it into this one's reach.
                    if (segment.low.y - point.y >= capsule.radius || point.y - segment.high.y >= capsule.radius ||
                        segment.low.z - point.z >= capsule.radius || point.z - segment.high.z >= capsule.radius ||
                        segment.low.x - point.x >= capsule.radius || point.x - segment.high.x >= capsule.radius) continue;
                    const glm::vec3 center = segment.nearest(point, capsule.a);
                    glm::vec3 normal = point - center;
                    const float length2 = glm::dot(normal, normal);
                    float radius = capsule.radius;
                    if (length2 >= radius * radius) continue;
                    if (settings_.preserveAuthoredContact) {
                        const auto target = targets_[i];
                        const auto authored = target - segment.nearest(target, capsule.a);
                        const float authored2 = glm::dot(authored, authored);
                        if (length2 >= authored2) continue;
                        if (authored2 < radius * radius) radius = std::sqrt(authored2);
                    }
                    if (length2 <= epsilon * epsilon) {
                        normal = targets_[i] - segment.nearest(targets_[i], capsule.a);
                        if (glm::dot(normal, normal) <= epsilon * epsilon) {
                            const glm::vec3 axis = capsule.b - capsule.a;
                            normal = glm::cross(axis, glm::vec3(0.f, 0.f, 1.f));
                            if (glm::dot(normal, normal) <= epsilon * epsilon) normal = {1.f, 0.f, 0.f};
                        }
                    }
                    point = center + glm::normalize(normal) * radius;
                    touched_[i] = 1;
                }
                point = targets_[i] + limitLength(point - targets_[i], travel_[i]);
            }
        }
    }
    previousTargets_.assign(targets.begin(), targets.end());
    previousCapsules_.assign(colliders.begin(), colliders.end());
    measure(targets);
}

void ClothPatch::measure(std::span<const glm::vec3> targets) {
    metrics_ = {};
    for (std::size_t i = 0; i < position_.size(); ++i) {
        const float offset = glm::length(position_[i] - targets[i]);
        metrics_.peakOffset = std::max(metrics_.peakOffset, offset);
        if (travel_[i] == 0.f) metrics_.peakPinError = std::max(metrics_.peakPinError, offset);
        else {
            metrics_.peakTravelRatio = std::max(metrics_.peakTravelRatio, offset / travel_[i]);
            metrics_.peakTravelOvershoot = std::max(metrics_.peakTravelOvershoot, offset - travel_[i]);
        }
        metrics_.contacts += touched_[i];
    }
    for (std::size_t i = 0; i < links_.size(); ++i) {
        const auto& edge = links_[i];
        if (restLength_[i] < .005f) continue;
        const float strain = std::abs(glm::length(position_[edge.a] - position_[edge.b]) / restLength_[i] - 1.f);
        metrics_.peakEdgeStrain = std::max(metrics_.peakEdgeStrain, strain);
    }
}

} // namespace engine::collision
