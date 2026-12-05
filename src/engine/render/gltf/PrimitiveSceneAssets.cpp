#include "PrimitiveSceneAssets.h"
#include "GltfSceneAsset.h"
#include "GltfSceneDrawPlan.h"
#include "engine/scene/PrimitiveRamp.h"

#include <stdexcept>

#include <glm/gtc/constants.hpp>

#include <algorithm>
#include <array>
#include <cmath>

namespace engine::render::gltf::scene {
namespace {

struct Vertex {
    glm::vec3 position;
    glm::vec3 normal;
    glm::vec2 uv;
};

void triangle(GltfScenePrimitive& mesh, Vertex a, Vertex b, Vertex c) {
    const auto cross = glm::cross(b.position - a.position, c.position - a.position);
    if (glm::dot(cross, cross) < 1e-12f) return;
    if (glm::dot(cross, a.normal + b.normal + c.normal) < 0) std::swap(b, c);
    for (const auto& point : {a, b, c}) {
        auto& vertex = mesh.vertices.emplace_back();
        vertex.x = point.position.x;
        vertex.y = point.position.y;
        vertex.z = point.position.z;
        vertex.nx = point.normal.x;
        vertex.ny = point.normal.y;
        vertex.nz = point.normal.z;
        vertex.u = point.uv.x;
        vertex.v = point.uv.y;
        mesh.indices.push_back(static_cast<std::uint32_t>(mesh.vertices.size() - 1));
    }
}

void quad(GltfScenePrimitive& mesh, glm::vec3 center, glm::vec3 x, glm::vec3 y, glm::vec3 normal) {
    const Vertex a{center - x - y, normal, {0, 0}};
    const Vertex b{center + x - y, normal, {1, 0}};
    const Vertex c{center + x + y, normal, {1, 1}};
    const Vertex d{center - x + y, normal, {0, 1}};
    triangle(mesh, a, b, c);
    triangle(mesh, a, c, d);
}

std::shared_ptr<const GltfSceneAsset> makeAsset(std::string_view id) {
    auto asset = std::make_shared<GltfSceneAsset>();
    asset->sourcePath = std::string(id);
    asset->sourceIdentity = "phlosion-primitive-v1/" + std::string(id);
    asset->generation = detail::nextGltfSceneAssetGeneration();

    auto& material = asset->materials.emplace_back();
    material.name = "Blockout";
    material.bindKey = asset->sourceIdentity + "/blockout";
    material.baseColorFactor = kBlockoutBaseColor;
    material.metallicFactor = 0;
    material.roughnessFactor = kBlockoutRoughness;

    auto& node = asset->nodes.emplace_back();
    node.name = std::string(id.substr(id.find('/') + 1));
    node.meshIndex = 0;
    asset->sceneRoots = {0};
    asset->nodesDefault = {node.local};
    asset->nodeNames = {node.name};
    asset->nodeChildren.resize(1);

    auto& mesh = asset->primitives.emplace_back();
    mesh.nodeIndex = mesh.meshIndex = mesh.primitiveIndex = mesh.materialIndex = 0;
    mesh.geometryKey = asset->sourceIdentity;
    mesh.boundsMin = {-.5f, 0, -.5f};
    mesh.boundsMax = {.5f, 1, .5f};
    mesh.boundsValid = true;

    constexpr glm::vec3 x{.5f, 0, 0}, y{0, .5f, 0}, z{0, 0, .5f}, center{0, .5f, 0};
    if (id == "primitive/plane") {
        quad(mesh, {}, x, z, {0, 1, 0});
        mesh.boundsMax[1] = 0;
    } else if (id == "primitive/cube") {
        for (float sign : {-1.f, 1.f}) {
            quad(mesh, center + sign*x, y, z, sign*2.f*x);
            quad(mesh, center + sign*y, x, z, sign*2.f*y);
            quad(mesh, center + sign*z, x, y, sign*2.f*z);
        }
    } else if (id == "primitive/ramp") {
        for (const auto& face : engine::scene::kRampFaces) {
            const auto a = engine::scene::kRampVertices[face[0]];
            const auto b = engine::scene::kRampVertices[face[1]];
            const auto c = engine::scene::kRampVertices[face[2]];
            const auto normal = glm::normalize(glm::cross(b-a,c-a));
            triangle(mesh, {a, normal, {0,0}}, {b, normal, {1,0}}, {c, normal, {1,1}});
        }
    } else {
        constexpr int sides = 24, latitude = 12;
        const bool sphere = id == "primitive/sphere";
        const bool cone = id == "primitive/cone";
        const auto spherePoint = [center](float u, float v) {
            const auto phi = glm::two_pi<float>() * u;
            const auto theta = glm::pi<float>() * v;
            const glm::vec3 n{std::cos(phi)*std::sin(theta), std::cos(theta), std::sin(phi)*std::sin(theta)};
            return Vertex{center + .5f*n, n, {u, v}};
        };
        const auto ring = [cone](float u, float v) {
            const auto phi = glm::two_pi<float>() * u;
            const auto radius = cone ? .5f*(1-v) : .5f;
            const auto x = std::cos(phi), z = std::sin(phi);
            return Vertex{{radius*x, v, radius*z}, glm::normalize(glm::vec3(x, cone ? .5f : 0, z)), {u, v}};
        };
        const auto cap = [&](float u, float height, float normal) {
            auto vert = ring(u, height);
            vert.normal = {0, normal, 0};
            vert.uv = {vert.position.x + .5f, vert.position.z + .5f};
            return vert;
        };
        for (int k = 0; k < sides; ++k) {
            const float u0 = float(k)/sides, u1 = float(k+1)/sides;
            if (sphere) {
                for (int j = 0; j < latitude; ++j) {
                    const float v0 = float(j)/latitude, v1 = float(j+1)/latitude;
                    const auto a = spherePoint(u0,v0), b = spherePoint(u1,v0);
                    const auto c = spherePoint(u1,v1), d = spherePoint(u0,v1);
                    triangle(mesh,a,b,c);
                    triangle(mesh,a,c,d);
                }
            } else {
                const auto a = ring(u0,0), b = ring(u1,0), c = ring(u1,1), d = ring(u0,1);
                triangle(mesh,a,b,c);
                triangle(mesh,a,c,d);
                triangle(mesh,{{0,0,0},{0,-1,0},{.5f,.5f}},cap(u0,0,-1),cap(u1,0,-1));
                if (!cone) triangle(mesh,{{0,1,0},{0,1,0},{.5f,.5f}},cap(u0,1,1),cap(u1,1,1));
            }
        }
    }
    mesh.triangleCount = mesh.indices.size()/3;
    asset->stats = {.nodeCount=1, .primitiveCount=1, .vertexCount=mesh.vertices.size(),
        .indexCount=mesh.indices.size(), .materialCount=1};
    std::string error;
    if (!detail::publishGltfSceneDrawPlan(*asset, &error)) throw std::runtime_error(error);
    return asset;
}

} // namespace

std::shared_ptr<const GltfSceneAsset> primitiveSceneAsset(std::string_view id) {
    static constexpr std::array<std::string_view, 6> ids{
        "primitive/cube", "primitive/sphere", "primitive/cylinder", "primitive/cone", "primitive/plane", "primitive/ramp"
    };
    const auto found = std::ranges::find(ids, id);
    if (found == ids.end()) return {};
    static const auto assets = [] {
        std::array<std::shared_ptr<const GltfSceneAsset>, ids.size()> result;
        for (std::size_t i = 0; i < ids.size(); ++i) result[i] = makeAsset(ids[i]);
        return result;
    }();
    return assets[static_cast<std::size_t>(found - ids.begin())];
}

} // namespace engine::render::gltf::scene
