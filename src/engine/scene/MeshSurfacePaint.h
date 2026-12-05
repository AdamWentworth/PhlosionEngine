#pragma once

#include <glm/glm.hpp>
#include <cstddef>
#include <string>

namespace engine::scene {

inline constexpr std::size_t kMeshPaintMaximumStamps = 512;

enum class MeshPaintPigment { Dirt, Soot, Wear };

struct MeshPaintStamp {
    std::string target; // Instance ID, or the prepared environment.
    std::string materialSource;
    glm::vec3 center{}, right{}, up{}, depth{}; // In the instance's coordinates.
    float opacity = .5f;
    MeshPaintPigment pigment = MeshPaintPigment::Dirt;
    bool operator==(const MeshPaintStamp&) const = default;
};

inline glm::vec3 meshPaintColor(MeshPaintPigment pigment) {
    switch (pigment) {
    case MeshPaintPigment::Dirt: return {.16f, .082f, .04f};
    case MeshPaintPigment::Soot: return {.022f, .019f, .017f};
    case MeshPaintPigment::Wear: return {.48f, .41f, .33f};
    }
    return {};
}

} // namespace engine::scene
