#include "GltfSurfacePaint.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <glm/gtc/matrix_inverse.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <limits>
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
        // Batch queries rebuild the active ray list on every primitive.
        constexpr float limit = std::numeric_limits<float>::max();
        if (!include(primitive.boundsValid ? transformedBounds(primitive, transform)
                                           : Bounds{glm::vec3(-limit), glm::vec3(limit)})) continue;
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

using Triangle = std::array<glm::vec3, 3>;

Bounds triangleBounds(const Triangle& t) {
    return {glm::min(glm::min(t[0], t[1]), t[2]), glm::max(glm::max(t[0], t[1]), t[2])};
}

// The planes intersect along a line. Each triangle must straddle the other
// plane and the two segments on that line must share a positive length.
bool trianglesCross(const Triangle& a, const Triangle& b) {
    constexpr float tolerance = .00001f;
    const auto plane = [](const Triangle& t) {
        const auto n = glm::cross(t[1] - t[0], t[2] - t[0]);
        const auto size = glm::length(n);
        return size > 1.e-11f ? n / size : glm::vec3(0);
    };
    const auto first = plane(a), second = plane(b);
    const auto axis = glm::cross(first, second);
    const auto length = glm::length(axis);
    if (length < 1.e-5f) return false;
    const auto direction = axis / length;
    const auto segment = [&](const Triangle& t, glm::vec3 origin, glm::vec3 normal, float& start, float& end) {
        start = std::numeric_limits<float>::max();
        end = std::numeric_limits<float>::lowest();
        std::array<float, 3> distances{};
        for (int i = 0; i < 3; ++i) distances[i] = glm::dot(t[i] - origin, normal);
        const auto [low, high] = std::ranges::minmax(distances);
        if (low >= -tolerance || high <= tolerance) return false;
        for (int i = 0; i < 3; ++i) {
            const int j = (i + 1) % 3;
            if ((distances[i] >= 0) == (distances[j] >= 0)) continue;
            const auto f = distances[i] / (distances[i] - distances[j]);
            const auto offset = glm::dot(glm::mix(t[i], t[j], f) - a[0], direction);
            start = std::min(start, offset);
            end = std::max(end, offset);
        }
        return true;
    };
    float a0, a1, b0, b1;
    return segment(a, b[0], second, a0, a1) && segment(b, a[0], first, b0, b1) &&
           std::max(a0, b0) + tolerance < std::min(a1, b1);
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

float closest(const PaintSurfaceRay& ray) {
    return ray.hit ? ray.hit->fraction : 1.f;
}

void intersect(const Triangle& triangle, int node, PaintSurfaceRay& ray) {
    const auto delta = ray.end - ray.start;
    const auto a = triangle[1] - triangle[0], b = triangle[2] - triangle[0];
    const auto cross = glm::cross(delta, b);
    const float determinant = glm::dot(a, cross);
    if (std::abs(determinant) < 1e-7f) return;
    const auto relative = ray.start - triangle[0];
    const float u = glm::dot(relative, cross) / determinant;
    if (u < 0.f || u > 1.f) return;
    const auto orthogonal = glm::cross(relative, a);
    const float v = glm::dot(delta, orthogonal) / determinant;
    if (v < 0.f || u + v > 1.f) return;
    const float t = glm::dot(b, orthogonal) / determinant;
    if (t < 0.f || t >= closest(ray)) return;
    const auto normal = glm::normalize(glm::cross(a, b));
    ray.hit = PaintSurfaceHit{ray.start + t * delta, glm::dot(normal, delta) < 0 ? normal : -normal, t, node};
}

std::optional<PaintSurfaceHit> pickSurface(const PaintMeshView& view, glm::vec3 start, glm::vec3 end,
                                           bool opaqueOnly) {
    PaintSurfaceRay ray{start, end};
    visitPaintTriangles(view, [&](const Bounds& bounds) { return rayBounds(bounds, start, end - start, closest(ray)); },
        [&](const auto& triangle, int node, glm::vec3) { intersect(triangle, node, ray); }, opaqueOnly);
    return ray.hit;
}

} // namespace

std::optional<PaintSurfaceHit> pickPaintSurface(const PaintMeshView& view, glm::vec3 start, glm::vec3 end) {
    return pickSurface(view, start, end, true);
}

std::optional<PaintSurfaceHit> pickRigidSurface(const PaintMeshView& view, glm::vec3 start, glm::vec3 end) {
    return pickSurface(view, start, end, false);
}

void pickPaintSurfaces(const PaintMeshView& view, std::span<PaintSurfaceRay> rays) {
    if (rays.empty()) return;
    if (rays.size() == 1) {
        auto& ray = rays.front();
        ray.hit = pickPaintSurface(view, ray.start, ray.end);
        return;
    }
    for (auto& ray : rays) ray.hit.reset();
    std::vector<PaintSurfaceRay*> active;
    Bounds span;
    bool vertical = false;
    visitPaintTriangles(view, [&](const Bounds& bounds) {
        active.clear();
        vertical = true;
        for (auto& ray : rays) {
            if (!rayBounds(bounds, ray.start, ray.end - ray.start, closest(ray))) continue;
            vertical = vertical && ray.start.x == ray.end.x && ray.start.z == ray.end.z;
            if (active.empty()) span = {ray.start, ray.start};
            else if (vertical) {
                span.low = glm::min(span.low, ray.start);
                span.high = glm::max(span.high, ray.start);
            }
            active.push_back(&ray);
        }
        return !active.empty();
    }, [&](const auto& triangle, int node, glm::vec3) {
        // A shelf can cover the whole batch while most triangles are nowhere
        // near a probe. Keep the exact intersection test for candidates.
        if (vertical && active.size() >= 4) {
            const auto box = triangleBounds(triangle);
            const auto pad = 16.f * std::numeric_limits<float>::epsilon() *
                glm::max(glm::vec3(1), glm::max(glm::abs(box.low), glm::abs(box.high)));
            const auto low = box.low - pad, high = box.high + pad;
            if (span.low.x > high.x || span.low.z > high.z || span.high.x < low.x || span.high.z < low.z) return;
            for (auto* ray : active) {
                const auto& p = ray->start;
                if (p.x >= low.x && p.x <= high.x && p.z >= low.z && p.z <= high.z)
                    intersect(triangle, node, *ray);
            }
        } else {
            for (auto* ray : active) intersect(triangle, node, *ray);
        }
    });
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
            if (!overlaps(triangleBounds(triangle), volume)) return;
            polygon.clear();
            for (const auto& p : triangle) polygon.push_back({p, (p-center)/half});
            for (int axis = 0; axis < 3 && !polygon.empty(); ++axis)
                for (float sign : {-1.f, 1.f}) clip(polygon, scratch, axis, sign);
            hit = !polygon.empty();
        }, false);
    return hit;
}

struct MeshSurfaceIndex::Data {
    struct Face { Triangle points; Bounds bounds; };
    struct Node {
        Bounds bounds;
        std::size_t first, count, next;
    };
    std::vector<Face> faces;
    std::vector<Node> nodes;

    explicit Data(const PaintMeshView& item) {
        visitPaintTriangles(item, [](const Bounds&) { return true; }, [&](const Triangle& t, int, glm::vec3) {
            faces.push_back({t, triangleBounds(t)});
        }, false);
        if (!faces.empty()) build(0, faces.size());
    }

    // Preorder layout. A missed node jumps directly past both children.
    void build(std::size_t first, std::size_t end) {
        auto bounds = faces[first].bounds;
        for (auto i = first + 1; i < end; ++i) {
            bounds.low = glm::min(bounds.low, faces[i].bounds.low);
            bounds.high = glm::max(bounds.high, faces[i].bounds.high);
        }
        const auto index = nodes.size();
        nodes.push_back({bounds, first, end - first, index + 1});
        if (end - first <= 8) return;
        const auto extent = bounds.high - bounds.low;
        int axis = extent.y > extent.x ? 1 : 0;
        if (extent.z > extent[axis]) axis = 2;
        const auto middle = first + (end - first) / 2;
        const auto center = [axis](const Face& f) {
            return f.bounds.low[axis] + f.bounds.high[axis];
        };
        std::nth_element(faces.begin() + first, faces.begin() + middle, faces.begin() + end,
                         [&](const Face& a, const Face& b) { return center(a) < center(b); });
        build(first, middle);
        build(middle, end);
        nodes[index].count = 0;
        nodes[index].next = nodes.size();
    }

    template<class Test>
    bool anyFace(const Bounds& bounds, Test test) const {
        for (std::size_t i = 0; i < nodes.size();) {
            const auto& node = nodes[i];
            if (!overlaps(node.bounds, bounds)) {
                i = node.next;
                continue;
            }
            for (std::size_t j = node.first; j < node.first + node.count; ++j) {
                const auto& face = faces[j];
                if (overlaps(face.bounds, bounds) && test(face)) return true;
            }
            ++i;
        }
        return false;
    }
};

MeshSurfaceIndex::MeshSurfaceIndex(const PaintMeshView& item) : data_(std::make_shared<Data>(item)) {}

bool MeshSurfaceIndex::crosses(const PaintMeshView& obstacle) const {
    if (!data_ || data_->nodes.empty()) return false;
    // Most small objects inside an assembly are in empty space. Query the
    // whole primitive once and only descend per triangle in crowded regions.
    std::array<const Data::Face*, 8> nearby;
    std::size_t count = 0;
    bool crowded = false, hit = false;
    visitPaintTriangles(obstacle, [&](const Bounds& b) {
            if (hit) return false;
            count = 0;
            crowded = data_->anyFace(b, [&](const Data::Face& f) {
                if (count == nearby.size()) return true;
                nearby[count++] = &f;
                return false;
            });
            return count != 0;
        },
        [&](const Triangle& t, int, glm::vec3) {
            if (hit) return;
            const auto bounds = triangleBounds(t);
            const auto crosses = [&](const Data::Face& f) { return trianglesCross(f.points, t); };
            if (crowded) {
                hit = data_->anyFace(bounds, crosses);
                return;
            }
            for (std::size_t i = 0; !hit && i < count; ++i) {
                const auto& face = *nearby[i];
                hit = overlaps(face.bounds, bounds) && crosses(face);
            }
        }, false);
    return hit;
}

bool meshSurfacesCross(const PaintMeshView& item, const PaintMeshView& obstacle) {
    return MeshSurfaceIndex(item).crosses(obstacle);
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
