#include "Relay.h"

#include "engine/assets/ResourceBank.h"
#include "engine/assets/phlosion/PhlosionSceneArchive.h"
#include "engine/render/IRenderBackend.h"

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace relay {
namespace {

constexpr float kLinkRadius = 0.68f;
constexpr std::array<std::array<float, 3>, 3> kSignals{{
    {0.18f, 0.88f, 1.0f}, {1.0f, 0.65f, 0.22f}, {0.72f, 0.45f, 1.0f}
}};

bool fail(std::string* error, const char* message) {
    if (error) *error = message;
    return false;
}

Content decode(Layout layout, const std::vector<std::uint8_t>& bytes) {
    assets::MeshAsset mesh;
    std::string error;
    if (!assets::decodeMeshAsset(bytes, mesh, {}, &error)) throw std::runtime_error(error);
    if (mesh.meshId != kBeaconId) throw std::runtime_error("The arena needs a relay/beacon mesh.");
    Content result;
    result.layout = std::move(layout);
    result.geometryKey = "relay:beacon:" + std::to_string(engine::assets::phrc::contentHash64(bytes));
    result.beaconIndices = std::move(mesh.indices);
    result.beaconVertices.reserve(mesh.vertices.size());
    for (const auto& vertex : mesh.vertices) {
        result.beaconVertices.push_back({
            .x = vertex.position[0], .y = vertex.position[1], .z = vertex.position[2],
            .u = vertex.texcoord[0], .v = vertex.texcoord[1],
            .r = vertex.color[0], .g = vertex.color[1], .b = vertex.color[2], .a = vertex.color[3],
            .nx = vertex.normal[0], .ny = vertex.normal[1], .nz = vertex.normal[2],
        });
    }
    return result;
}

void floorTile(IRenderBackend& renderer, glm::vec2 center, float extent, float height,
               const std::array<float, 3>& color, const glm::mat4& view, int width, int pixelsHigh) {
    std::array<IRenderBackend::WorldMeshVertex, 4> surface;
    const std::array<glm::vec2, 4> corners{{{-1, -1}, {-1, 1}, {1, 1}, {1, -1}}};
    constexpr std::array<std::uint32_t, 6> indices{0, 1, 2, 0, 2, 3};
    for (std::size_t index = 0; index < surface.size(); ++index) {
        const auto point = center + corners[index] * extent;
        surface[index] = {.x = point.x, .y = height, .z = point.y,
                          .r = color[0], .g = color[1], .b = color[2], .ny = 1.0f};
    }
    renderer.drawWorldIndexedMesh(surface.data(), surface.size(), indices.data(), indices.size(),
                                 glm::value_ptr(view), width, pixelsHigh);
}

void beacon(IRenderBackend& renderer, const Content& content, glm::vec2 where, float scale,
            const glm::mat4& view, int width, int height) {
    const auto model = glm::scale(glm::translate(glm::mat4(1), {where.x, 0.05f, where.y}), glm::vec3(scale));
    const auto transform = view * model;
    renderer.drawWorldIndexedMeshCached(content.geometryKey.c_str(), content.beaconVertices.data(),
        content.beaconVertices.size(), content.beaconIndices.data(), content.beaconIndices.size(),
        glm::value_ptr(transform), width, height);
}

} // namespace

bool validateLayout(const Layout& layout, std::string* error) {
    if (!assets::validateAuthoredSceneDocument(layout, error)) return false;
    if (layout.sceneId != kSceneId || layout.baseEnvironmentAssetId != kEnvironmentId ||
        layout.coordinateSystem != "right-handed-y-up" || layout.nodes.size() != kNodeIds.size()) {
        return fail(error, "The relay needs its five authored arena objects.");
    }
    for (std::size_t index = 0; index < layout.nodes.size(); ++index) {
        const auto& node = layout.nodes[index];
        const auto& binding = node.importedSource;
        if (node.id != kNodeIds[index] || !node.parentId.empty() || !node.enabled || !node.transform ||
            !binding || binding->targetKind != "relay_arena_object" || binding->logicalName != node.id ||
            binding->recordIndex != index) {
            return fail(error, "The arena objects need their original identity, order and transform.");
        }
        const auto& transform = *node.transform;
        const auto current = position(layout, index);
        if (transform.translation[1] != 0.0f || transform.scale != Transform{}.scale ||
            transform.rotationDegrees != Transform{}.rotationDegrees || std::abs(current.x) > kArenaLimit ||
            std::abs(current.y) > kArenaLimit) {
            return fail(error, "Keep objects on the arena floor and inside its boundary.");
        }
        for (std::size_t previous = 0; previous < index; ++previous) {
            if (glm::distance(position(layout, previous), current) < 1.4f) {
                return fail(error, "Leave at least 1.4 metres between arena objects.");
            }
        }
    }
    if (error) error->clear();
    return true;
}

Layout parseLayout(std::string_view source) {
    Layout result;
    std::string error;
    if (!assets::parseAuthoredSceneDocument(std::string(source), result, &error) || !validateLayout(result, &error)) {
        throw std::runtime_error(error);
    }
    return result;
}

std::string readText(const std::filesystem::path& root, const std::string& path) {
    engine::assets::ResourceLoadContext context;
    engine::assets::ResourceFileStore store(context, root);
    std::string text;
    std::string error;
    if (!store.readText(path, text, &error)) throw std::runtime_error(error);
    return text;
}

std::vector<std::uint8_t> readBeaconMesh(const std::filesystem::path& contentRoot) {
    engine::assets::ResourceLoadContext context;
    engine::assets::ResourceFileStore store(context, contentRoot);
    assets::PrefabArchiveStore prefab;
    std::vector<std::uint8_t> capsule;
    std::vector<std::uint8_t> mesh;
    std::string error;
    if (!store.readBytes(kPrefabPath, capsule, &error) || !prefab.loadBytes(capsule, &error) ||
        !prefab.readBytes(kMeshPath, mesh, &error)) {
        throw std::runtime_error(error);
    }
    if (prefab.prefabId() != kBeaconId) throw std::runtime_error("The selected prefab is not the relay beacon.");
    return mesh;
}

Content openEditorContent(const std::filesystem::path& root, std::string_view layoutText) {
    return decode(parseLayout(layoutText), readBeaconMesh(root / "content"));
}

Content openCookedContent(const std::filesystem::path& root) {
    engine::assets::ResourceLoadContext context;
    engine::assets::ResourceFileStore store(context, root);
    assets::SceneArchiveStore archive;
    std::string text;
    std::string error;
    std::vector<std::uint8_t> mesh;
    if (!archive.load(store, kArchivePath, &error) ||
        !archive.readText(kLayoutPath, text, &error) ||
        !archive.readBytes(kMeshPath, mesh, &error)) throw std::runtime_error(error);
    if (archive.sceneId() != kSceneId) throw std::runtime_error("This archive does not contain the relay arena.");
    return decode(parseLayout(text), mesh);
}

glm::vec2 position(const Layout& layout, std::size_t index) {
    const auto& p = layout.nodes[index].transform->translation;
    return {p[0], p[2]};
}

glm::mat4 gameViewProjection(int width, int height) {
    const auto aspect = static_cast<float>(width) / static_cast<float>(height);
    const float horizontal = std::max(7.0f, 6.4f * aspect);
    const float vertical = horizontal / aspect;
    return glm::ortho(-horizontal, horizontal, -vertical, vertical, 0.1f, 60.0f) *
        glm::lookAt(glm::vec3(0, 14, 10), glm::vec3(0, 0, 0), glm::vec3(0, 1, 0));
}

void Run::restart(const Layout& layout) {
    player_ = position(layout, 0);
    linked_ = 0;
    complete_ = false;
    elapsed_ = 0.0f;
    clearInput();
}

void Run::input(const InputEvent& event, const Layout& layout) {
    if (event.type != InputEvent::Type::KeyDown && event.type != InputEvent::Type::KeyUp) return;
    if (event.keyId == InputEvent::Key::R && event.type == InputEvent::Type::KeyDown && !event.repeat) {
        restart(layout);
    }
    const auto key = static_cast<std::size_t>(event.keyId);
    if (key < keys_.size()) keys_[key] = event.type == InputEvent::Type::KeyDown;
}

void Run::clearInput() { keys_.fill(false); }

void Run::step(const Layout& layout, float deltaSeconds) {
    if (complete_ || !std::isfinite(deltaSeconds) || deltaSeconds <= 0.0f) return;
    using Key = InputEvent::Key;
    const auto held = [&](Key a, Key b) { return keys_[static_cast<std::size_t>(a)] || keys_[static_cast<std::size_t>(b)]; };
    const glm::vec2 direction{
        static_cast<float>(held(Key::D, Key::Right)) - static_cast<float>(held(Key::A, Key::Left)),
        static_cast<float>(held(Key::S, Key::Down)) - static_cast<float>(held(Key::W, Key::Up))
    };
    if (direction != glm::vec2(0)) {
        player_ = glm::clamp(player_ + glm::normalize(direction) * (4.2f * deltaSeconds),
                             glm::vec2(-kArenaLimit), glm::vec2(kArenaLimit));
    }
    elapsed_ += deltaSeconds;
    if (linked_ < kSignals.size() && glm::distance(player_, position(layout, linked_ + 1)) < kLinkRadius) ++linked_;
    complete_ = linked_ == kSignals.size() && glm::distance(player_, position(layout, 4)) < kLinkRadius;
}

void draw(IRenderBackend& renderer, const Content& content, const Layout& layout, const Run* run,
          const glm::mat4& view, int width, int height) {
    floorTile(renderer, {}, 5.9f, -0.04f, {0.13f, 0.24f, 0.31f}, view, width, height);
    for (int row = -2; row <= 2; ++row) {
        for (int column = -2; column <= 2; ++column) {
            const auto color = (row + column) % 2 == 0 ? std::array{0.09f, 0.15f, 0.21f}
                                                       : std::array{0.075f, 0.12f, 0.17f};
            floorTile(renderer, {2.26f * static_cast<float>(column), 2.26f * static_cast<float>(row)},
                      1.105f, 0.0f, color, view, width, height);
        }
    }
    const auto spawn = position(layout, 0);
    floorTile(renderer, spawn, 0.67f, 0.014f, {0.24f, 0.41f, 0.50f}, view, width, height);
    const auto gate = position(layout, 4);
    const bool gateOpen = !run || run->linked() == kSignals.size();
    floorTile(renderer, gate, 0.82f, 0.02f, gateOpen ? std::array{0.21f, 0.93f, 0.55f}
                                                     : std::array{0.41f, 0.20f, 0.28f}, view, width, height);
    floorTile(renderer, gate, 0.53f, 0.025f, {0.07f, 0.16f, 0.20f}, view, width, height);
    for (std::size_t index = 0; index < kSignals.size(); ++index) {
        const auto where = position(layout, index + 1);
        auto tint = kSignals[index];
        if (run && index > run->linked()) for (auto& channel : tint) channel *= 0.28f;
        floorTile(renderer, where, 0.65f, 0.02f, tint, view, width, height);
        beacon(renderer, content, where, run && index < run->linked() ? 0.5f : 0.95f, view, width, height);
    }
    if (!run) return;
    beacon(renderer, content, run->player(), 0.39f, view, width, height);
    const std::array<IRenderBackend::DebugQuad, 4> progress{{
        {14, 14, 126, 29, 0.035f, 0.067f, 0.10f, 0.95f},
        {20, 20, 34, 17, kSignals[0][0], kSignals[0][1], kSignals[0][2], run->linked() > 0 ? 1.0f : 0.25f},
        {60, 20, 34, 17, kSignals[1][0], kSignals[1][1], kSignals[1][2], run->linked() > 1 ? 1.0f : 0.25f},
        {100, 20, 34, 17, kSignals[2][0], kSignals[2][1], kSignals[2][2], run->linked() > 2 ? 1.0f : 0.25f}
    }};
    renderer.drawDebugQuads(progress.data(), progress.size(), width, height);
    if (run->complete()) {
        const auto center = static_cast<float>(width) / 2.0f;
        const std::array<IRenderBackend::DebugLine, 2> check{{
            {center - 32, 70, center - 8, 94, 0.28f, 1.0f, 0.62f, 1.0f},
            {center - 8, 94, center + 34, 51, 0.28f, 1.0f, 0.62f, 1.0f}
        }};
        renderer.drawDebugLines(check.data(), check.size(), width, height);
    }
}

} // namespace relay
