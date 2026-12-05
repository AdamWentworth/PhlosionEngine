#pragma once

#include <array>
#include <glm/glm.hpp>

namespace engine::scene {

// Unit wedge with a floor pivot. The slope rises along local +Z.
inline constexpr std::array<glm::vec3, 6> kRampVertices{{
    {-.5f,0,-.5f},{.5f,0,-.5f},{.5f,0,.5f},{-.5f,0,.5f},{-.5f,1,.5f},{.5f,1,.5f}
}};
inline constexpr std::array<std::array<int,3>,8> kRampFaces{{
    {0,1,2},{0,2,3},{3,2,5},{3,5,4},{0,3,4},{1,5,2},{0,4,5},{0,5,1}
}};
inline constexpr std::array<std::array<int,2>,9> kRampEdges{{
    {0,1},{1,2},{2,3},{3,0},{3,4},{2,5},{4,5},{0,4},{1,5}
}};

} // namespace engine::scene
