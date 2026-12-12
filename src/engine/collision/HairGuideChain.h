#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <span>

#include <glm/geometric.hpp>
#include <glm/vec3.hpp>

namespace engine::collision {

struct HairGuideCapsule {
    glm::vec3 start, end;
    float radius;
};

// Points and forces use the same head bind space. The first point is pinned.
struct HairGuideChain {
    using Points = std::array<glm::vec3, 3>;
    Points rest{};
    Points points{};
    std::array<glm::vec3, 2> velocity{};
    float stiffness = 120.f;
    float damping = 11.f;
    float bendLimit = .61f;
    std::uint32_t contacts = 0;

    void reset() {
        points = rest;
        velocity.fill(glm::vec3(0.f));
        contacts = 0;
    }

    float clearance(std::span<const HairGuideCapsule> colliders) const {
        float result = 1.f;
        for (std::size_t i = 1; i < points.size(); ++i)
            for (const auto& collider : colliders)
                result = std::min(result, distance(points[i], collider) - shell(rest[i], collider));
        return result;
    }

    void step(float dt, const std::array<glm::vec3, 2>& acceleration,
              std::span<const HairGuideCapsule> colliders) {
        const auto previous = points;
        const float drag = std::exp(-damping * dt);
        for (std::size_t i = 1; i < points.size(); ++i) {
            const float spring = i == 1 ? stiffness : stiffness * .46f;
            auto& speed = velocity[i - 1];
            speed = speed * drag + (acceleration[i - 1] + (rest[i] - points[i]) * spring) * dt;
            points[i] += speed * dt;
        }

        contacts = 0;
        const auto first = rest[1] - rest[0];
        const auto last = rest[2] - rest[1];
        const float firstLength = glm::length(first), lastLength = glm::length(last);
        const auto firstAxis = first / firstLength, lastAxis = last / lastLength;
        const float firstCosine = std::cos(bendLimit), firstSine = std::sin(bendLimit);
        const float lastCosine = std::cos(bendLimit * 1.3f), lastSine = std::sin(bendLimit * 1.3f);
        for (int pass = 0; pass < 8; ++pass) {
            points[1] += lengthCorrection(points[1] - points[0], firstLength);
            const auto correction = lengthCorrection(points[2] - points[1], lastLength);
            points[1] -= correction * .35f;
            points[2] += correction * .65f;
            points[1] = points[0] + cone(points[1] - points[0], firstAxis, firstCosine, firstSine);
            points[2] = points[1] + cone(points[2] - points[1], lastAxis, lastCosine, lastSine);
            for (std::size_t i = 1; i < points.size(); ++i) {
                for (std::size_t j = 0; j < colliders.size(); ++j) {
                    const auto& collider = colliders[j];
                    const auto away = points[i] - nearest(points[i], collider);
                    const float length = glm::length(away);
                    const float radius = shell(rest[i], collider);
                    if (length >= radius) continue;
                    const auto normal = length > 1e-6f ? away / length :
                        glm::normalize(rest[i] - nearest(rest[i], collider));
                    points[i] += normal * (radius - length);
                    if (j < 32) contacts |= std::uint32_t{1} << j;
                }
            }
        }
        for (std::size_t i = 1; i < points.size(); ++i)
            velocity[i - 1] = (points[i] - previous[i]) / dt;
    }

private:
    static glm::vec3 nearest(glm::vec3 p, const HairGuideCapsule& capsule) {
        const auto axis = capsule.end - capsule.start;
        const float lengthSquared = glm::dot(axis, axis);
        if (lengthSquared <= 1e-12f) return capsule.start;
        return capsule.start + axis * std::clamp(glm::dot(p - capsule.start, axis) / lengthSquared, 0.f, 1.f);
    }

    static float distance(glm::vec3 p, const HairGuideCapsule& capsule) {
        return glm::length(p - nearest(p, capsule));
    }

    static float shell(glm::vec3 authored, const HairGuideCapsule& capsule) {
        // An approximate proxy must never eject hair from its authored rest pose.
        return std::min(capsule.radius, distance(authored, capsule));
    }

    static glm::vec3 lengthCorrection(glm::vec3 segment, float restLength) {
        const float length = glm::length(segment);
        return length > 1e-6f ? segment * ((restLength - length) / length) : glm::vec3(0.f);
    }

    static glm::vec3 cone(glm::vec3 segment, glm::vec3 axis, float cosine, float sine) {
        const float length = glm::length(segment);
        const float along = glm::dot(segment, axis);
        if (along >= length * cosine) return segment;
        const auto lateral = segment - axis * along;
        const float width = glm::length(lateral);
        return width > 1e-6f ? (axis * cosine + lateral * (sine / width)) * length : axis * length;
    }
};

} // namespace engine::collision
