#include "FixturePresentation.h"

#include <nlohmann/json.hpp>

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/gtc/type_ptr.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <ranges>
#include <span>
#include <stdexcept>
#include <vector>

namespace engine::fixture {
namespace {

bool fail(std::string* outError, std::string message) {
    if (outError) {
        *outError = std::move(message);
    }
    return false;
}

std::array<float, 16> toArray(const glm::mat4& matrix) {
    std::array<float, 16> out{};
    const float* source = glm::value_ptr(matrix);
    std::copy(source, source + 16, out.begin());
    return out;
}

bool fixtureObjectEnabled(const FixtureObject& object, const FixtureMarkerPlacement* marker) {
    return marker && object.id == kFixtureMarkerId ? marker->enabled : object.enabled;
}

float motionProgress(const FixtureObject& object, int logicalFrame) {
    const int fromFrame = object.motion.fromFrame;
    const int toFrame = object.motion.toFrame;
    if (!object.motion.enabled || toFrame <= fromFrame) {
        return 0.0f;
    }
    const float frame = static_cast<float>(logicalFrame);
    return std::clamp(
        (frame - static_cast<float>(fromFrame)) /
            static_cast<float>(toFrame - fromFrame),
        0.0f,
        1.0f);
}

std::array<float, 2> projectNormalized(
    const glm::mat4& viewProjection,
    const glm::vec3& position) {
    const glm::vec4 clip = viewProjection * glm::vec4(position, 1.0f);
    const float w = std::abs(clip.w) > 1.0e-6f ? clip.w : 1.0f;
    const float ndcX = clip.x / w;
    const float ndcY = clip.y / w;
    return {
        std::clamp((ndcX + 1.0f) * 0.5f, 0.0f, 1.0f),
        std::clamp((1.0f - ndcY) * 0.5f, 0.0f, 1.0f)};
}

} // namespace

engine::render::backend::WorldMeshVertex fixtureWorldVertex(
    const engine::assets::phlosion::MeshVertex& vertex) {
    engine::render::backend::WorldMeshVertex out;
    out.x = vertex.position[0];
    out.y = vertex.position[1];
    out.z = vertex.position[2];
    out.u = vertex.texcoord[0];
    out.v = vertex.texcoord[1];
    out.r = vertex.color[0];
    out.g = vertex.color[1];
    out.b = vertex.color[2];
    out.a = vertex.color[3];
    out.nx = vertex.normal[0];
    out.ny = vertex.normal[1];
    out.nz = vertex.normal[2];
    out.tx = vertex.tangent[0];
    out.ty = vertex.tangent[1];
    out.tz = vertex.tangent[2];
    out.tw = vertex.tangent[3];
    return out;
}

std::array<float, 16> fixtureViewProjection(
    const FixtureCamera& camera,
    int surfaceWidth,
    int surfaceHeight) {
    const int width = std::max(1, surfaceWidth);
    const int height = std::max(1, surfaceHeight);
    const float aspect =
        static_cast<float>(width) / static_cast<float>(height);
    const glm::mat4 projection = glm::perspective(
        glm::radians(camera.fovDegrees),
        aspect,
        camera.nearPlane,
        camera.farPlane);
    const glm::mat4 view = glm::lookAt(
        glm::vec3(camera.position[0], camera.position[1], camera.position[2]),
        glm::vec3(camera.target[0], camera.target[1], camera.target[2]),
        glm::vec3(0.0f, 1.0f, 0.0f));
    return toArray(projection * view);
}

std::array<float, 16> fixtureModelMatrix(
    const FixtureObject& object,
    int logicalFrame,
    const AuthoredSceneTransform* markerTransform) {
    const float progress = motionProgress(object, logicalFrame);
    const glm::vec3 translation{
        object.motion.from[0] +
            (object.motion.to[0] - object.motion.from[0]) * progress,
        object.motion.from[1] +
            (object.motion.to[1] - object.motion.from[1]) * progress,
        object.motion.from[2] +
            (object.motion.to[2] - object.motion.from[2]) * progress};
    const auto& transform = markerTransform && object.id == kFixtureMarkerId ? *markerTransform : object.transform;
    const auto placement = glm::make_vec3(transform.translation.data());
    const glm::vec3 position = (object.motion.enabled ? translation : glm::vec3(0.0f)) + placement;
    auto model = glm::translate(glm::mat4(1.0f), position);
    constexpr AuthoredSceneTransform identity{};
    if (transform.rotationDegrees != identity.rotationDegrees || transform.scale != identity.scale) {
        // Fixture meshes store vertices in scene coordinates. Transform about the mesh center.
        const auto pivot = (glm::make_vec3(object.mesh.bounds.min.data()) +
                            glm::make_vec3(object.mesh.bounds.max.data())) * 0.5f;
        const auto rotation = glm::radians(glm::make_vec3(transform.rotationDegrees.data()));
        model = glm::translate(model, pivot) * glm::mat4_cast(glm::quat(rotation));
        model = glm::scale(model, glm::make_vec3(transform.scale.data()));
        model = glm::translate(model, -pivot);
    }
    return toArray(model);
}

int fixturePlaybackFrame(const FixtureMotion& motion, double elapsedTicks) {
    const auto span = static_cast<double>(motion.toFrame - motion.fromFrame);
    if (!motion.enabled || span <= 0.0) {
        return motion.fromFrame;
    }
    const double period = 2.0 * span;
    const double tick = std::fmod(elapsedTicks, period);
    return motion.fromFrame + static_cast<int>(std::min(tick, period - tick));
}

std::map<std::string, FixtureRoleRect> computeFixtureRoleRects(
    const FixtureContent& content,
    int logicalFrame,
    int surfaceWidth,
    int surfaceHeight,
    const FixtureMarkerPlacement* marker,
    const FixtureView* view,
    std::span<const FixtureObject> copies) {
    const auto matrix = view ? view->viewProjection : fixtureViewProjection(content.camera, surfaceWidth, surfaceHeight);
    const glm::mat4 viewProjection = glm::make_mat4(matrix.data());
    std::map<std::string, FixtureRoleRect> rects;
    const std::array batches{std::span<const FixtureObject>(content.objects), copies};
    for (const FixtureObject& object : batches | std::views::join) {
        if (!fixtureObjectEnabled(object, marker) || object.mesh.vertices.empty()) {
            continue;
        }
        const glm::mat4 model = glm::make_mat4(
            fixtureModelMatrix(object, logicalFrame, marker ? &marker->transform : nullptr).data());
        float minimumX = 1.0f;
        float minimumY = 1.0f;
        float maximumX = 0.0f;
        float maximumY = 0.0f;
        for (const engine::assets::phlosion::MeshVertex& vertex :
             object.mesh.vertices) {
            const glm::vec4 world =
                model * glm::vec4(
                    vertex.position[0],
                    vertex.position[1],
                    vertex.position[2],
                    1.0f);
            const std::array<float, 2> projected = projectNormalized(
                viewProjection,
                glm::vec3(world));
            minimumX = std::min(minimumX, projected[0]);
            minimumY = std::min(minimumY, projected[1]);
            maximumX = std::max(maximumX, projected[0]);
            maximumY = std::max(maximumY, projected[1]);
        }
        rects[object.role] = FixtureRoleRect{
            minimumX,
            minimumY,
            std::max(0.0f, maximumX - minimumX),
            std::max(0.0f, maximumY - minimumY)};
    }
    return rects;
}

namespace {

FixtureView fixtureView(const FixtureCamera& camera, int width, int height) {
    return {fixtureViewProjection(camera, width, height), camera.position, camera.target};
}

bool renderFixtureObjects(
    std::array<std::span<const FixtureObject>, 2> batches,
    const FixtureView& view,
    IRenderBackend& renderer,
    int logicalFrame,
    int surfaceWidth,
    int surfaceHeight,
    FixtureDrawStats* outStats,
    std::string* outError,
    const FixtureMarkerPlacement* marker,
    bool showDisabled = false) {
    // Each typed mesh is consumed through its submesh ranges and material slot
    // labels; the binding for a slot supplies that range's texture and material
    // parameters.
    struct FixtureDrawItem {
        const FixtureObject* object = nullptr;
        const FixtureMaterialBinding* binding = nullptr;
        const engine::assets::phlosion::MeshSubmesh* submesh = nullptr;
        std::size_t submeshIndex = 0u;
    };
    std::vector<FixtureDrawItem> items;
    for (const FixtureObject& object : batches | std::views::join) {
        if (!showDisabled && !fixtureObjectEnabled(object, marker)) {
            continue;
        }
        for (std::size_t index = 0u; index < object.mesh.submeshes.size();
             ++index) {
            const engine::assets::phlosion::MeshSubmesh& submesh =
                object.mesh.submeshes[index];
            if (submesh.materialSlot >= object.mesh.materialSlots.size()) {
                return fail(
                    outError,
                    "fixture submesh references an unknown material slot for object '" +
                        object.id + "'");
            }
            const std::string& slot =
                object.mesh.materialSlots[submesh.materialSlot];
            const FixtureMaterialBinding* binding =
                object.findMaterialBinding(slot);
            if (binding == nullptr) {
                return fail(
                    outError,
                    "fixture object '" + object.id +
                        "' has no material binding for mesh slot '" + slot +
                        "'");
            }
            items.push_back(FixtureDrawItem{&object, binding, &submesh, index});
        }
    }

    std::vector<const FixtureDrawItem*> ordered;
    ordered.reserve(items.size());
    for (const FixtureDrawItem& item : items) {
        if (item.binding->material.alphaMode != 2u) {
            ordered.push_back(&item);
        }
    }
    for (const FixtureDrawItem& item : items) {
        if (item.binding->material.alphaMode == 2u) {
            ordered.push_back(&item);
        }
    }

    FixtureDrawStats stats{};
    for (const FixtureDrawItem* item : ordered) {
        const FixtureObject& object = *item->object;
        const FixtureMaterialBinding& binding = *item->binding;
        const engine::assets::phlosion::MeshSubmesh& submesh = *item->submesh;
        if (object.mesh.vertices.empty() || object.mesh.indices.size() < 3u) {
            return fail(outError, "fixture object has no drawable geometry");
        }
        const std::size_t submeshFirstIndex =
            static_cast<std::size_t>(submesh.firstIndex);
        const std::size_t submeshIndexCount =
            static_cast<std::size_t>(submesh.indexCount);
        // Subtraction form: the range check cannot wrap on a narrow host.
        if (submeshIndexCount < 3u ||
            submeshFirstIndex > object.mesh.indices.size() ||
            submeshIndexCount >
                object.mesh.indices.size() - submeshFirstIndex) {
            return fail(
                outError,
                "fixture submesh range is outside the mesh index list for object '" +
                    object.id + "'");
        }
        if (binding.textureRgba.size() !=
            static_cast<std::size_t>(binding.textureWidth) *
                static_cast<std::size_t>(binding.textureHeight) * 4u) {
            return fail(
                outError,
                "fixture object '" + object.id +
                    "' has a texture size that does not match its pixels");
        }
        std::vector<engine::render::backend::WorldMeshVertex> vertices;
        vertices.reserve(object.mesh.vertices.size());
        for (const engine::assets::phlosion::MeshVertex& vertex :
             object.mesh.vertices) {
            vertices.push_back(fixtureWorldVertex(vertex));
        }
        const auto firstIndex =
            object.mesh.indices.begin() +
            static_cast<std::ptrdiff_t>(submeshFirstIndex);
        const std::vector<std::uint32_t> range(
            firstIndex,
            firstIndex + static_cast<std::ptrdiff_t>(submeshIndexCount));
        engine::render::backend::WorldTextureData texture;
        texture.key = binding.textureKey.c_str();
        texture.cacheKey = binding.textureCacheKey.c_str();
        texture.rgba = binding.textureRgba.data();
        texture.width = binding.textureWidth;
        texture.height = binding.textureHeight;
        texture.textureSrgb = 1u;
        texture.alphaMode = binding.material.alphaMode;
        texture.blendMode = binding.material.blendMode;
        texture.depthTestEnabled = binding.material.depthTest;
        texture.materialMode = binding.material.materialMode;
        texture.alphaCutoff = binding.material.alphaCutoff;
        texture.modelMatrix = fixtureModelMatrix(object, logicalFrame, marker ? &marker->transform : nullptr);
        texture.materialTimeSec =
            static_cast<float>(logicalFrame) / 60.0f;
        texture.cameraPosX = view.position[0];
        texture.cameraPosY = view.position[1];
        texture.cameraPosZ = view.position[2];
        texture.cameraTargetX = view.target[0];
        texture.cameraTargetY = view.target[1];
        texture.cameraTargetZ = view.target[2];
        const glm::vec3 forward = glm::normalize(
            glm::make_vec3(view.target.data()) - glm::make_vec3(view.position.data()));
        texture.cameraForwardX = forward.x;
        texture.cameraForwardY = forward.y;
        texture.cameraForwardZ = forward.z;

        const std::string cacheKey =
            object.mesh.submeshes.size() > 1u
            ? object.geometryCacheKey + "#sub" +
                std::to_string(item->submeshIndex)
            : object.geometryCacheKey;
        renderer.drawWorldIndexedMeshTexturedCached(
            cacheKey.c_str(),
            vertices.data(),
            vertices.size(),
            range.data(),
            range.size(),
            &texture,
            view.viewProjection.data(),
            surfaceWidth,
            surfaceHeight);
        ++stats.drawCalls;
        if (binding.material.alphaMode == 2u) {
            ++stats.blendDraws;
        }
        stats.triangles += static_cast<int>(submeshIndexCount / 3u);
    }

    if (outStats) {
        *outStats = stats;
    }
    if (outError) {
        outError->clear();
    }
    return true;
}

} // namespace

bool renderFixture(const FixtureContent& content, IRenderBackend& renderer, int logicalFrame,
                   int surfaceWidth, int surfaceHeight, FixtureDrawStats* outStats,
                   std::string* outError, const FixtureMarkerPlacement* marker,
                   const FixtureView* view, std::span<const FixtureObject> copies) {
    if (surfaceWidth <= 0 || surfaceHeight <= 0) {
        return fail(outError, "fixture render requires a positive surface size");
    }
    if (content.findRole("background") == nullptr ||
        content.findRole("board") == nullptr ||
        content.findRole("occluder") == nullptr ||
        content.findRole("hidden") == nullptr ||
        content.findRole("blend") == nullptr ||
        content.findRole("marker") == nullptr) {
        return fail(outError, "fixture content is missing a required object role");
    }
    const auto camera = view ? *view : fixtureView(content.camera, surfaceWidth, surfaceHeight);
    return renderFixtureObjects({content.objects, copies}, camera, renderer, logicalFrame,
                                surfaceWidth, surfaceHeight, outStats, outError, marker);
}

bool renderFixtureMeshPreview(const FixtureObject& object, IRenderBackend& renderer,
                              int surfaceWidth, int surfaceHeight, std::string* outError) {
    if (surfaceWidth <= 0 || surfaceHeight <= 0) {
        return fail(outError, "fixture mesh preview requires a positive surface size");
    }
    const auto min = glm::make_vec3(object.mesh.bounds.min.data());
    const auto max = glm::make_vec3(object.mesh.bounds.max.data());
    const auto model = glm::make_mat4(fixtureModelMatrix(object, 0).data());
    const glm::vec3 center(model * glm::vec4((min + max) * 0.5f, 1.0f));
    const auto radius = std::max(0.1f, glm::length(max - min) * 0.5f);
    const auto aspect = static_cast<float>(surfaceWidth) / static_cast<float>(surfaceHeight);
    FixtureCamera camera;
    const auto verticalFov = std::tan(glm::radians(camera.fovDegrees * 0.5f));
    const auto distance = 1.2f * radius / (verticalFov * std::min(aspect, 1.0f));
    camera.target = {center.x, center.y, center.z};
    camera.position = {center.x, center.y, center.z + distance};
    camera.farPlane = std::max(camera.farPlane, distance + 2.0f * radius);
    const auto view = fixtureView(camera, surfaceWidth, surfaceHeight);
    return renderFixtureObjects({std::span(&object, 1), {}}, view, renderer, 0,
                                surfaceWidth, surfaceHeight, nullptr, outError, nullptr, true);
}

const char* fixtureBackendName(const IRenderBackend& renderer) noexcept {
    const char* backend = renderer.backendId();
    return backend && backend[0] != '\0' ? backend : "unknown";
}

FixtureHandshake buildFixtureHandshake(
    std::string host,
    std::string requestedBackend,
    const IRenderBackend& renderer,
    const FixtureSession& session,
    int logicalFrame,
    int surfaceWidth,
    int surfaceHeight,
    const FixtureMarkerPlacement* marker,
    const FixtureView* view,
    std::span<const FixtureObject> copies) {
    const FixtureContent& content = session.activeContent();
    FixtureHandshake handshake;
    handshake.host = std::move(host);
    handshake.caseName = std::string(fixtureCaseName(session.fixtureCase()));
    handshake.requestedBackend = std::move(requestedBackend);
    handshake.actualBackend = fixtureBackendName(renderer);
    handshake.gpu = renderer.activeGpuName();
    handshake.gpuDiscrete = renderer.activeGpuIsDiscrete();
    handshake.logicalFrame = logicalFrame;
    handshake.surfaceWidth = surfaceWidth;
    handshake.surfaceHeight = surfaceHeight;
    handshake.activeRoot = content.rootAssetId;
    handshake.activeContentId = content.contentId;
    handshake.activeContentHash = content.contentHash;
    handshake.archiveFileCount = content.archiveFileCount;
    handshake.activationCount = session.activationCount();
    const std::array batches{std::span<const FixtureObject>(content.objects), copies};
    for (const auto& object : batches | std::views::join) {
        if (fixtureObjectEnabled(object, marker)) {
            handshake.triangleCount += object.triangleCount();
        }
    }
    handshake.preparationComplete = session.preparationComplete();
    handshake.transition = session.transition();
    handshake.roleRects = computeFixtureRoleRects(
        content,
        logicalFrame,
        surfaceWidth,
        surfaceHeight,
        marker,
        view,
        copies);
    return handshake;
}

bool writeFixtureHandshake(
    const std::string& path,
    const FixtureHandshake& handshake,
    std::string* outError) {
    if (path.empty()) {
        return fail(outError, "fixture handshake path must not be empty");
    }
    nlohmann::json document;
    document["schema"] = "phlosion-public-asset-fixture-handshake-v1";
    document["host"] = handshake.host;
    document["case"] = handshake.caseName;
    document["requested_backend"] = handshake.requestedBackend;
    document["actual_backend"] = handshake.actualBackend;
    document["gpu"] = handshake.gpu;
    document["gpu_discrete"] = handshake.gpuDiscrete;
    document["logical_frame"] = handshake.logicalFrame;
    document["surface"] = {
        {"width", handshake.surfaceWidth},
        {"height", handshake.surfaceHeight}};
    document["active"] = {
        {"root", handshake.activeRoot},
        {"content_id", handshake.activeContentId},
        {"content_hash", handshake.activeContentHash},
        {"archive_file_count", handshake.archiveFileCount},
        {"activation_count", handshake.activationCount},
        {"triangles", handshake.triangleCount}};
    document["preparation_complete"] = handshake.preparationComplete;
    document["transition"] = {
        {"attempted", handshake.transition.attempted},
        {"succeeded", handshake.transition.succeeded},
        {"failed", handshake.transition.failed},
        {"requested_root", handshake.transition.requestedRoot},
        {"outcome", handshake.transition.outcome},
        {"error", handshake.transition.error}};
    nlohmann::json objects = nlohmann::json::object();
    for (const auto& [role, rect] : handshake.roleRects) {
        objects[role] = {
            {"rect", {rect[0], rect[1], rect[2], rect[3]}}};
    }
    document["objects"] = std::move(objects);

    try {
        const std::filesystem::path outputPath(path);
        if (!outputPath.parent_path().empty()) {
            std::filesystem::create_directories(outputPath.parent_path());
        }
        std::ofstream output(outputPath, std::ios::trunc);
        if (!output) {
            return fail(
                outError,
                "could not open fixture handshake path: " + path);
        }
        output << document.dump(2) << '\n';
        if (!output) {
            return fail(
                outError,
                "could not write fixture handshake path: " + path);
        }
    } catch (const std::exception& exception) {
        return fail(
            outError,
            std::string("fixture handshake write failed: ") + exception.what());
    }
    if (outError) {
        outError->clear();
    }
    return true;
}

} // namespace engine::fixture
