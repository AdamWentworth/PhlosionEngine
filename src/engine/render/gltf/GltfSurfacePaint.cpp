#include "GltfSurfacePaint.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <glm/gtc/matrix_inverse.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <utility>

namespace engine::render::gltf::scene {
namespace {

struct Bounds { glm::vec3 low, high; };

Bounds transformedBounds(const GltfScenePrimitive& primitive, const glm::mat4& transform) {
    const auto low = glm::make_vec3(primitive.boundsMin.data());
    const auto high = glm::make_vec3(primitive.boundsMax.data());
    const auto center = glm::vec3(transform * glm::vec4((low + high) * .5f, 1));
    const auto extent = (high - low) * .5f;
    const auto half = glm::abs(glm::vec3(transform[0])) * extent.x +
                      glm::abs(glm::vec3(transform[1])) * extent.y +
                      glm::abs(glm::vec3(transform[2])) * extent.z;
    return {center - half, center + half};
}

bool overlaps(const Bounds& first, const Bounds& second) {
    return glm::all(glm::lessThanEqual(first.low, second.high)) &&
           glm::all(glm::lessThanEqual(second.low, first.high));
}

bool rayBounds(const Bounds& bounds, glm::vec3 from, glm::vec3 direction, float limit) {
    float entry = 0, leave = limit;
    for (int axis = 0; axis < 3; ++axis) {
        if (std::abs(direction[axis]) < 1e-7f) {
            if (from[axis] < bounds.low[axis] || from[axis] > bounds.high[axis]) return false;
            continue;
        }
        const float first = (bounds.low[axis] - from[axis]) / direction[axis];
        const float last = (bounds.high[axis] - from[axis]) / direction[axis];
        entry = std::max(entry, std::min(first, last));
        leave = std::min(leave, std::max(first, last));
        if (entry > leave) return false;
    }
    return true;
}

template<class BoundsFilter, class Visit>
void visitPaintTriangles(const PaintMeshView& view, BoundsFilter include, Visit visit, bool opaqueOnly = true) {
    if (!view.asset) return;
    for (const auto& primitive : view.asset->primitives) {
        if (primitive.skinIndex >= 0 || primitive.nodeIndex < 0 ||
            std::size_t(primitive.nodeIndex) >= view.global.size() || primitive.materialIndex < 0 ||
            std::size_t(primitive.materialIndex) >= view.asset->materials.size() ||
            (opaqueOnly && view.asset->materials[primitive.materialIndex].alphaMode != 0) ||
            std::ranges::find(view.excludedNodes, primitive.nodeIndex) != view.excludedNodes.end()) continue;
        const auto transform = view.placement * view.global[primitive.nodeIndex];
        if (primitive.boundsValid && !include(transformedBounds(primitive, transform))) continue;
        const auto normalTransform = glm::inverseTranspose(glm::mat3(transform));
        for (std::size_t i = 0; i + 2 < primitive.indices.size(); i += 3) {
            std::array<glm::vec3,3> triangle;
            glm::vec3 authoredNormal(0);
            for (int corner = 0; corner < 3; ++corner) {
                const auto& v = primitive.vertices[primitive.indices[i + corner]];
                triangle[corner] = glm::vec3(transform * glm::vec4(v.x, v.y, v.z, 1));
                authoredNormal += glm::vec3(v.nx,v.ny,v.nz);
            }
            visit(triangle, primitive.nodeIndex, normalTransform * authoredNormal);
        }
    }
}

struct PaintVertex { glm::vec3 position, coordinate; };

void clip(std::vector<PaintVertex>& polygon, std::vector<PaintVertex>& scratch, int axis, float sign) {
    scratch.clear();
    if (polygon.empty()) return;
    auto prior = polygon.back();
    for (const auto& point : polygon) {
        const float a = sign * prior.coordinate[axis] - 1.f;
        const float b = sign * point.coordinate[axis] - 1.f;
        if ((a <= 0) != (b <= 0)) {
            const auto t = a / (a - b);
            scratch.push_back({glm::mix(prior.position, point.position, t),
                               glm::mix(prior.coordinate, point.coordinate, t)});
        }
        if (b <= 0) scratch.push_back(point);
        prior = point;
    }
    scratch.swap(polygon);
}

} // namespace

std::optional<PaintSurfaceHit> pickPaintSurface(const PaintMeshView& view, glm::vec3 start, glm::vec3 end) {
    const auto delta = end - start;
    float closest = 1.f;
    std::optional<PaintSurfaceHit> result;
    visitPaintTriangles(view, [&](const Bounds& bounds) { return rayBounds(bounds, start, delta, closest); },
        [&](const auto& triangle, int node, glm::vec3) {
            const auto a = triangle[1] - triangle[0], b = triangle[2] - triangle[0];
            const auto cross = glm::cross(delta, b);
            const float determinant = glm::dot(a, cross);
            if (std::abs(determinant) < 1e-7f) return;
            const auto relative = start - triangle[0];
            const float u = glm::dot(relative, cross) / determinant;
            if (u < 0.f || u > 1.f) return;
            const auto orthogonal = glm::cross(relative, a);
            const float v = glm::dot(delta, orthogonal) / determinant;
            if (v < 0.f || u + v > 1.f) return;
            const float t = glm::dot(b, orthogonal) / determinant;
            if (t < 0.f || t >= closest) return;
            closest = t;
            const auto normal = glm::normalize(glm::cross(a, b));
            result = PaintSurfaceHit{start + t * delta, glm::dot(normal, delta) < 0 ? normal : -normal, t, node};
        });
    return result;
}

bool meshSurfaceIntersectsBox(const PaintMeshView& view, glm::vec3 low, glm::vec3 high) {
    if (!glm::all(glm::lessThan(low, high))) return false;
    const Bounds volume{low, high};
    const auto center = (low + high) * .5f;
    const auto half = (high - low) * .5f;
    std::vector<PaintVertex> polygon, scratch;
    bool hit = false;
    visitPaintTriangles(view, [&](const Bounds& bounds) { return !hit && overlaps(bounds, volume); },
        [&](const auto& triangle, int, const glm::vec3&) {
            if (hit) return;
            const auto a = glm::min(glm::min(triangle[0], triangle[1]), triangle[2]);
            const auto b = glm::max(glm::max(triangle[0], triangle[1]), triangle[2]);
            if (!overlaps({a, b}, volume)) return;
            polygon.clear();
            for (const auto& p : triangle) polygon.push_back({p, (p-center)/half});
            for (int axis = 0; axis < 3 && !polygon.empty(); ++axis)
                for (float sign : {-1.f, 1.f}) clip(polygon, scratch, axis, sign);
            hit = !polygon.empty();
        }, false);
    return hit;
}

engine::scene::MeshPaintStamp makePaintStamp(const PaintSurfaceHit& hit, const glm::mat4& placement,
    std::string target, std::string source, float radius, float opacity, engine::scene::MeshPaintPigment pigment) {
    const auto up = std::abs(hit.normal.y) < .9f ? glm::vec3(0,1,0) : glm::vec3(0,0,1);
    const auto right = glm::normalize(glm::cross(up, hit.normal));
    const auto inverse = glm::inverse(placement);
    return {std::move(target), std::move(source),
        glm::vec3(inverse * glm::vec4(hit.position,1)),
        glm::vec3(inverse * glm::vec4(right * radius,0)),
        glm::vec3(inverse * glm::vec4(glm::cross(hit.normal, right) * radius,0)),
        glm::vec3(inverse * glm::vec4(hit.normal * std::clamp(radius * .18f, .015f, .16f),0)),
        opacity, pigment};
}

void appendPaintGeometry(const PaintMeshView& view, const engine::scene::MeshPaintStamp& stamp,
    std::vector<backend::WorldMeshVertex>& vertices, std::vector<std::uint32_t>& indices) {
    const auto localToWorld = glm::mat3(view.placement);
    const auto center = glm::vec3(view.placement * glm::vec4(stamp.center,1));
    const auto u = localToWorld * stamp.right, v = localToWorld * stamp.up, n = localToWorld * stamp.depth;
    const auto basis = glm::mat3(u,v,n);
    if (std::abs(glm::determinant(basis)) < 1e-10f) return;
    const auto toBrush = glm::inverse(basis);
    const auto extent = glm::abs(u) + glm::abs(v) + glm::abs(n);
    const Bounds volume{center - extent, center + extent};
    const auto facing = glm::normalize(glm::cross(u, v));
    const auto color = engine::scene::meshPaintColor(stamp.pigment);
    const std::size_t patchLimit = std::min<std::size_t>(vertices.size() + 3072, 65536);
    std::vector<PaintVertex> polygon, scratch;
    polygon.reserve(10);
    scratch.reserve(10);
    visitPaintTriangles(view, [&](const Bounds& bounds) { return overlaps(bounds, volume); },
        [&](const auto& triangle, int, const glm::vec3& authoredNormal) {
            if (vertices.size() + 10 > patchLimit) return;
            auto normal = glm::cross(triangle[1] - triangle[0], triangle[2] - triangle[0]);
            // Imported glTF geometry uses renderer winding with its original normals.
            if (glm::dot(normal,authoredNormal) < 0) normal = -normal;
            const float squared = glm::dot(normal, normal);
            if (squared < 1e-12f) return;
            const auto surfaceNormal = normal / std::sqrt(squared);
            if (glm::dot(surfaceNormal, facing) < .58f) return;
            const auto low = glm::min(glm::min(triangle[0],triangle[1]),triangle[2]);
            const auto high = glm::max(glm::max(triangle[0],triangle[1]),triangle[2]);
            if (!overlaps({low,high},volume)) return;
            polygon.clear();
            for (const auto& point : triangle) polygon.push_back({point, toBrush * (point-center)});
            for (int axis = 0; axis < 3 && polygon.size() >= 3; ++axis)
                for (float sign : {-1.f, 1.f}) clip(polygon,scratch,axis,sign);
            if (polygon.size() < 3) return;
            const auto first = static_cast<std::uint32_t>(vertices.size());
            for (const auto& point : polygon) {
                const auto p = point.position + .004f * surfaceNormal;
                vertices.push_back({p.x,p.y,p.z,.5f+.5f*point.coordinate.x,.5f+.5f*point.coordinate.y,
                    color.r,color.g,color.b,stamp.opacity,surfaceNormal.x,surfaceNormal.y,surfaceNormal.z});
            }
            for (std::uint32_t i = 1; i + 1 < polygon.size(); ++i)
                indices.insert(indices.end(), {first, first+i, first+i+1});
        });
}

} // namespace engine::render::gltf::scene
