#include "engine/core/Paths.h"
#include "engine/editor/EditorAssetBrowser.h"
#include "engine/editor/StaticModelImport.h"
#include "engine/editor/EditorProjectPlugin.h"
#include "engine/render/gltf/CookedStaticScene.h"
#include "engine/render/gltf/GltfSurfacePaint.h"
#include "engine/render/gltf/GltfSceneAsset.h"

#include "gltf_import/GltfImportTestSupport.h"
#include "gltf_import/GltfTextureFixtures.h"

#include <nlohmann/json.hpp>

#include <bit>
#include <future>
#include <iostream>
#include <iterator>
#include <stdexcept>

namespace {
using namespace engine::editor;
using nlohmann::json;
namespace fs = std::filesystem;
namespace scene = engine::render::gltf::scene;

struct TestProject final : IEditorProjectRuntime {
    bool open(const EditorProjectOpenContext&, std::string*) override { return true; }
    void prewarm(IRenderBackend&, const EditorProjectCameraContext&) override {}
    void update(float) override {}
    void render(const EditorProjectRenderContext&) override {}
    EditorProjectStats stats() const override { return {}; }
    const char* status() const noexcept override { return ""; }
};

void require(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

std::string read(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    require(in.good(), "Could not read " + file.string());
    return {std::istreambuf_iterator<char>(in), {}};
}

json sceneDocument() {
    return json::parse(R"({
        "asset":{"version":"2.0"},
        "scene":0,
        "scenes":[{"nodes":[0,1]}],
        "nodes":[{"mesh":0,"translation":[3,2,1],"scale":[-2,1,1]},
                 {"mesh":0,"translation":[5,2,1]}],
        "meshes":[{"primitives":[{"material":0,"attributes":{"POSITION":0,"NORMAL":1,"TEXCOORD_0":2}}]}],
        "materials":[{"pbrMetallicRoughness":{"baseColorTexture":{"index":0},"baseColorFactor":[0.5,0.75,1,1],
                       "metallicFactor":0,"roughnessFactor":0.8}}],
        "images":[{"uri":"base.png"}],
        "textures":[{"source":0}],
        "buffers":[{"uri":"triangle.bin","byteLength":96}],
        "bufferViews":[{"buffer":0,"byteOffset":0,"byteLength":36},
                       {"buffer":0,"byteOffset":36,"byteLength":36},
                       {"buffer":0,"byteOffset":72,"byteLength":24}],
        "accessors":[{"bufferView":0,"componentType":5126,"count":3,"type":"VEC3","min":[0,0,0],"max":[1,1,0]},
                     {"bufferView":1,"componentType":5126,"count":3,"type":"VEC3"},
                     {"bufferView":2,"componentType":5126,"count":3,"type":"VEC2"}]
    })");
}

void createInputs(const gltf_import_contract::FixtureDirectory& fixture) {
    const std::array floats{
        0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 1.f, 0.f,
        0.f, 0.f, 1.f, 0.f, 0.f, 1.f, 0.f, 0.f, 1.f,
        0.f, 0.f, 1.f, 0.f, 0.f, 1.f
    };
    std::vector<std::uint8_t> bytes;
    for (const float value : floats) {
        const auto bits = std::bit_cast<std::uint32_t>(value);
        for (unsigned shift = 0; shift < 32; shift += 8) {
            bytes.push_back(static_cast<std::uint8_t>(bits >> shift));
        }
    }
    require(fixture.writeBytes("triangle.bin", bytes) &&
            fixture.writeBytes("base.png", gltf_texture_contract::kPngCBytes) &&
            fixture.writeText("triangle.gltf", sceneDocument().dump()), "Could not prepare the test model.");
    auto blend = sceneDocument();
    blend["materials"][0]["alphaMode"] = "BLEND";
    require(fixture.writeText("blend.gltf", blend.dump()), "Could not prepare the unsupported test model.");
}

void verify() {
    gltf_import_contract::FixtureDirectory fixture("static-model-import");
    require(fixture.ready(), fixture.error());
    createInputs(fixture);
    const auto project = fixture.path() / "first-project";
    const auto repeat = fixture.path() / "relocated-project";
    fs::create_directories(project);
    fs::create_directories(repeat);
    ProjectDescriptor descriptor;
    descriptor.contentMounts = {{.id = "project", .root = "content", .assetBrowserExcludePatterns = {}},
        {.id = "library", .root = "library", .assetBrowserExcludePatterns = {}, .required = false}};
    const AssetBrowserSources sources{.workspace = "Drafts", .libraryMounts = {"library"}};
    require(staticModelImportMounts(descriptor, sources) == std::vector<std::string>{"project"} &&
            suggestStaticModelImportId("  Sluice Gate_002  ") == "sluice-gate-002", "Incorrect import choices.");

    StaticModelImportResult result;
    std::string error;
    const auto inputs = fixture.file("triangle.gltf");
    StaticModelCandidate candidate;
    require(inspectStaticModel(inputs, candidate, &error), error);
    require(candidate.suggestedAssetId == "triangle" && candidate.vertices == 6 && candidate.triangles == 2 &&
            candidate.materialSlots == 2 && candidate.textureBindings == 2 && candidate.sources.size() == 3 &&
            candidate.boundsMin == std::array{1.f, 2.f, 1.f} && candidate.boundsMax == std::array{6.f, 3.f, 1.f} &&
            fs::is_empty(project), "Candidate review did not describe the proposed cooked model without writing.");
    const auto sourceDirectory = fixture.path() / fs::path(u8"Authoring \u5834\u666f");
    fs::create_directory(sourceDirectory);
    const auto bufferName = fs::path(u8"mesh \u7db2\u683c.bin");
    fs::copy_file(fixture.file("triangle.bin"), sourceDirectory / bufferName);
    fs::copy_file(fixture.file("base.png"), sourceDirectory / "base.png");
    const auto unicodeModel = sourceDirectory / fs::path(u8"\u71c3\u6599 Pump.gltf");
    auto unicodeDocument = sceneDocument();
    unicodeDocument["buffers"][0]["uri"] = engine::paths::toUtf8(bufferName);
    std::ofstream(unicodeModel, std::ios::binary) << unicodeDocument.dump();
    StaticModelCandidate unicodeCandidate;
    require(inspectStaticModel(unicodeModel, unicodeCandidate, &error), error);
    require(unicodeCandidate.vertices == candidate.vertices && unicodeCandidate.suggestedAssetId == "pump" &&
            std::ranges::find(unicodeCandidate.sources, engine::paths::toUtf8(bufferName),
                              &engine::models::ModelCookSource::path) != unicodeCandidate.sources.end(),
            "Source file names and sidecar provenance must preserve Unicode.");

    StaticModelImportRequest request{.mountId = "project", .assetId = "inspection-prop", .source = inputs,
        .expectedCookedHash = {}, .expectedSourceHash = candidate.sourceHash};
    const auto buffer = read(fixture.file("triangle.bin"));
    const std::vector<std::uint8_t> originalBuffer(buffer.begin(), buffer.end());
    auto revisedBuffer = originalBuffer;
    revisedBuffer.back() ^= 1;
    require(fixture.writeBytes("triangle.bin", revisedBuffer), "Could not revise the binary source dependency.");
    require(!importStaticModel(project, descriptor, sources, request, result, &error) && fs::is_empty(project) &&
            error.find("changed since inspection") != std::string::npos, "The import accepted an unreviewed source revision.");
    require(fixture.writeBytes("triangle.bin", originalBuffer), "Could not restore the reviewed source dependency.");
    require(importStaticModel(project, descriptor, sources, request, result, &error), error);
    require(result.assetPath.starts_with("content/Imported/objects/") && result.vertices == 6 &&
            result.triangles == 2 && result.bytes.textureCount == 1, "Incorrect static import report.");
    const auto path = project / result.assetPath;
    const auto accepted = read(path);
    engine::models::MeshData mesh;
    require(engine::models::loadModelObject(path.string(), mesh, &error), error);
    require(mesh.boundsMin == glm::vec3(1, 2, 1) && mesh.boundsMax == glm::vec3(6, 3, 1) &&
            mesh.indices == std::vector<std::uint32_t>{0, 1, 2, 3, 5, 4},
            "Baked transforms or mirrored winding changed. Min " + gltf_import_contract::vecText(mesh.boundsMin) +
            ", max " + gltf_import_contract::vecText(mesh.boundsMax) + ", indices " + json(mesh.indices).dump());
    require(mesh.hasVertexColor && mesh.vertices.front().color == glm::vec4(0.5f, 0.75f, 1.f, 1.f) &&
            mesh.vertices.front().normal == glm::vec3(0, 0, 1) && mesh.vertices.front().tangent.w == -1,
            "Vertex color or transformed normal basis changed.");
    require(mesh.submeshBaseTextures.size() == 2 &&
            mesh.submeshBaseTextures.front().rgba == gltf_texture_contract::kPngCFixture.rgba &&
            mesh.submeshRoughnessFactor.front() == 0.8f, "Cooked PBR inputs changed.");

    scene::CookedStaticScene placed;
    require(scene::loadCookedStaticScene(path, placed, &error), error);
    const auto surfaces = placed.slotGeometry;
    require(surfaces.size() == 2 && surfaces[0] != surfaces[1],
            "Different geometry needs distinct material slot fingerprints.");
    const auto original = placed.asset;
    const auto& first = original->primitives.at(0);
    require(original->primitives.size() == 2 && first.vertices.size() == 3 && first.vertices[0].r == 0.5f &&
            first.vertices[0].tw == -1.f && first.boundsValid && placed.minimum == mesh.boundsMin &&
            placed.maximum == mesh.boundsMax && original->materials[0].baseColorFactor[0] == 1.f &&
            original->materials[0].baseColor.rgba == mesh.submeshBaseTextures[0].rgba &&
            original->materials[0].roughnessFactor == 0.8f, "Cooked scene changed the baked model.");
    scene::GltfScenePose pose;
    require(scene::sampleGltfScenePose(original, 0, scene::kBindPoseClip, pose, &error), error);
    scene::PaintMeshView view{original.get(), pose.global, glm::mat4(1), {}};
    require(scene::meshSurfaceIntersectsBox(view, {5.1f, 2.1f, .9f}, {5.2f, 2.2f, 1.1f}) &&
            !scene::meshSurfaceIntersectsBox(view, {5.8f, 2.8f, .9f}, {5.9f, 2.9f, 1.1f}) &&
            !scene::meshSurfaceIntersectsBox(view, {5.1f, 2.1f, 1.f}, {5.2f, 2.2f, 1.f}),
            "Placement check confused the triangle bounds with the surface.");
    std::array<scene::PaintSurfaceRay, 5> rays{{
        {{5.1f, 2.1f, 4}, {5.1f, 2.1f, 0}}, {{5.9f, 2.9f, 3}, {5.9f, 2.9f, 0}},
        {{2, 2.1f, -1}, {2, 2.1f, 2}}, {{5, 2, 1}, {5, 2, 1}}, {{4, 2, 3}, {6.2f, 2.2f, 0}}
    }};
    const auto compareRays = [&](const scene::PaintMeshView& target) {
        scene::pickPaintSurfaces(target, rays);
        for (const auto& ray : rays) {
            const auto single = scene::pickPaintSurface(target, ray.start, ray.end);
            require(ray.hit.has_value() == single.has_value() && (!single ||
                (ray.hit->position == single->position && ray.hit->normal == single->normal &&
                 ray.hit->fraction == single->fraction && ray.hit->nodeIndex == single->nodeIndex)),
                "Batch and single picks disagree.");
        }
    };
    compareRays(view);
    require(rays[0].hit && !rays[1].hit && rays[2].hit && !rays[3].hit, "Invalid test pick geometry.");
    scene::GltfSceneAsset mixedBounds;
    mixedBounds.primitives = original->primitives;
    mixedBounds.materials.resize(original->materials.size());
    mixedBounds.primitives.back().boundsValid = false;
    compareRays({&mixedBounds, pose.global, glm::mat4(1), {}});
    require(rays[0].hit && rays[2].hit, "A primitive without bounds inherited the previous ray filter.");
    for (auto& material : mixedBounds.materials) material.alphaMode = 2;
    const scene::PaintMeshView glass{&mixedBounds, pose.global, glm::mat4(1), {}};
    require(!scene::pickPaintSurface(glass, rays[0].start, rays[0].end) &&
            !scene::pickPaintSurface(glass, rays[2].start, rays[2].end) &&
            scene::pickRigidSurface(glass, rays[2].start, rays[2].end) &&
            scene::pickRigidSurface(glass, rays[0].start, rays[0].end) &&
            !scene::pickRigidSurface(glass, rays[1].start, rays[1].end),
            "Glass should be selectable without becoming a paint or snap target.");
    compareRays({});
    require(!rays[0].hit && !rays[2].hit, "A miss reused the previous hit.");
    scene::pickPaintSurfaces(view, std::span(rays).first(1));
    require(rays[0].hit.has_value(), "Lost a single ray.");
    auto crossing = view;
    crossing.placement[1] = {0, 0, 1, 0};
    crossing.placement[2] = {0, -1, 0, 0};
    crossing.placement[3] = {0, 3.25f, -1.25f, 1};
    require(scene::meshSurfacesCross(view, crossing) && scene::meshSurfacesCross(crossing, view) &&
            !scene::meshSurfacesCross(view, view) && !scene::meshSurfacesCross({}, view),
            "Surface check lost a crossing or counted a coplanar triangle.");
    // Place the same two triangles on both sides of several tree splits.
    // Query the snapshot after the source and pose have been released.
    const auto index = [&]() {
        scene::GltfSceneAsset repeated;
        repeated.materials.resize(original->materials.size());
        for (auto& material : repeated.materials) material.alphaMode = 2;
        std::vector<glm::mat4> transforms;
        for (int i = -18; i <= 18; ++i) {
            for (const auto& part : original->primitives) {
                auto& copy = repeated.primitives.emplace_back(part);
                copy.nodeIndex = static_cast<int>(transforms.size());
                auto transform = pose.global[part.nodeIndex];
                transform[3].x += 12.f * i;
                transforms.push_back(transform);
            }
        }
        return scene::MeshSurfaceIndex({&repeated, transforms, glm::mat4(1), {}});
    }();
    for (int i = -18; i <= 18; ++i) {
        auto probe = crossing;
        probe.placement[3].x = 12.f * i;
        require(index.crosses(probe), "Lost a crossing on a transparent indexed surface.");
        probe.placement[3].x += 1.65f;
        require(!index.crosses(probe), "Indexed bounds reported a false crossing.");
        probe = view;
        probe.placement[3].x = 12.f * i;
        require(!index.crosses(probe), "Indexed coplanar triangles reported a crossing.");
    }
    // With no primitive bounds, every face is a candidate. A crossing on
    // the far side of the tree must survive the small-list fallback.
    for (auto& part : mixedBounds.primitives) part.boundsValid = false;
    auto unbounded = crossing;
    unbounded.asset = &mixedBounds;
    unbounded.placement[3].x = 216.f;
    require(index.crosses(unbounded), "Crowded query discarded later faces.");
    unbounded.placement[3].x -= 6.f;
    require(!index.crosses(unbounded), "Unbounded primitive skipped exact crossing tests.");
    require(!index.crosses({}) && !scene::MeshSurfaceIndex(scene::PaintMeshView{}).crosses(view), "Empty surface index reported a crossing.");
    crossing.placement[3].x = 1.65f;
    require(!scene::meshSurfacesCross(view, crossing), "Separated triangle tips counted as a crossing.");
    crossing.placement[3] = {0, 3.f, -1.f, 1};
    require(!scene::meshSurfacesCross(view, crossing), "Touching triangle edges counted as a crossing.");
    compareRays(crossing);
    // The vertical batch fast path must agree at edges, on sloped supports,
    // and when an oblique ray forces the general path for this primitive.
    crossing.placement[3] = {0, 3, -2, 1};
    for (float incline : {0.f, .25f}) {
        crossing.placement[0].y = incline;
        rays = {{
            {{5.1f, 8, .1f}, {5.1f, 0, .1f}}, {{5.9f, 8, .9f}, {5.9f, 0, .9f}},
            {{5, 8, 0}, {5, 0, 0}}, {{5.25f, 0, .75f}, {5.25f, 8, .75f}},
            {{5.5f, 8, .1f}, {5.5f, 0, .1f}}
        }};
        compareRays(crossing);
        require(rays[0].hit && !rays[1].hit && rays[2].hit && rays[3].hit && rays[4].hit,
                "Vertical batch lost an edge or accepted an empty corner.");
        rays.back().end.x += .1f;
        compareRays(crossing);
    }
    view.placement[3].y = 1.f;
    require(!scene::meshSurfaceIntersectsBox(view, {5.1f, 2.1f, .9f}, {5.2f, 2.2f, 1.1f}) &&
            scene::meshSurfaceIntersectsBox(view, {5.1f, 3.1f, .9f}, {5.2f, 3.2f, 1.1f}),
            "Placement check ignored the instance transform.");
    auto catalog = discoverCookedAssets(project, descriptor, sources);
    const auto imported = std::ranges::find(catalog, result.assetPath, &WorkspaceAsset::id);
    require(imported != catalog.end() && imported->typeName == "Static Mesh", "Imported model missing from the catalog.");
    TestProject runtime;
    require(!imported->sceneInstantiable, "Placement must be opt-in.");
    updateWorkspaceAssetContext(runtime, [](const IEditorProjectRuntime*, std::string* records) {
        *records = R"({"placeable_static_mounts":["project"]})";
    }, catalog);
    require(imported->sceneInstantiable && std::ranges::count(catalog, true, &WorkspaceAsset::sceneInstantiable) == 1,
            "The project must be able to opt in only cooked static imports.");
    updateWorkspaceAssetContext(runtime, nullptr, catalog);
    require(!imported->sceneInstantiable, "Placement leaked across scene changes.");
    const auto model = inspectWorkspaceAsset(project, *imported).at("cooked_model");
    const auto& provenance = model.at("import_sources");
    require(provenance.size() == 3 && provenance[0].at("path") == "base.png" &&
            provenance[1].at("path") == "triangle.bin" && provenance[2].at("path") == "triangle.gltf",
            "Source provenance includes missing or host-specific paths.");
    require(model.at("material_references").at(0).at("status") == "verified", "Cooked texture failed inspection.");

    StaticModelImportResult second;
    require(importStaticModel(repeat, descriptor, sources, request, second, &error), error);
    require(second.assetPath == result.assetPath && read(repeat / second.assetPath) == accepted,
        "A second project path changed the cook bytes.");
    request.expectedSourceHash.reset();
    second.assetPath = "unchanged";
    require(!importStaticModel(project, descriptor, sources, request, second, &error) &&
            second.assetPath == "unchanged" && error.find("already exists") != std::string::npos &&
            read(path) == accepted, "A duplicate import replaced the accepted model.");
    require(!importStaticModel(project, descriptor, sources, {"library", "candidate", inputs, {}}, second, &error) &&
            !fs::exists(project / "library"), "The importer wrote into a shared library.");
    require(!importStaticModel(project, descriptor, sources, {"project", "../candidate", inputs, {}}, second, &error),
            "The importer accepted a nonportable asset ID.");
    require(!importStaticModel(project, descriptor, sources, {"project", "blend", fixture.file("blend.gltf"), {}}, second, &error) &&
            error.find("alpha-cutout") != std::string::npos, "Unsupported blend material was accepted.");

    const auto slots = [](const std::vector<WorkspaceAsset>& assets) {
        std::vector<std::string> ids;
        for (const auto& asset : assets) if (asset.typeName == "Material") ids.push_back(asset.id);
        return ids;
    };
    const auto beforeSlots = slots(catalog);
    require(beforeSlots.size() == 2, "The model needs two stable material slot IDs.");
    request.expectedCookedHash = parseStaticModelHash(model.at("content_hash").get<std::string>());
    require(request.expectedCookedHash.has_value(), "The inspected model has no usable guard.");
    auto changed = sceneDocument();
    changed["materials"][0]["pbrMetallicRoughness"]["baseColorFactor"] = {1.f, 0.25f, 0.5f, 1.f};
    require(fixture.writeText("update.gltf", changed.dump()), "Could not write a model revision.");
    request.source = fixture.file("update.gltf");
    require(importStaticModel(project, descriptor, sources, request, second, &error) && second.assetPath == result.assetPath,
            "Reimport failed to keep the existing asset path. " + error);
    require(read(path) != accepted, "Reimport did not replace the root.");
    require(engine::models::loadModelObject(path.string(), mesh, &error) &&
            mesh.vertices.front().color == glm::vec4(1.f, 0.25f, 0.5f, 1.f), "The new root did not load the revised model.");
    require(scene::loadCookedStaticScene(path, placed, &error), error);
    require(placed.slotGeometry == surfaces, "Baked color changes invalidated material assignments.");
    const auto revised = placed.asset;
    require(revised->materials[0].bindKey != original->materials[0].bindKey &&
            revised->primitives[0].geometryKey != first.geometryKey &&
            revised->primitives[0].vertices[0].g == 0.25f && first.vertices[0].g == 0.75f,
            "Reimport reused stale bindings or mutated the published snapshot.");
    require(!scene::loadCookedStaticScene(project / "missing.phlo", placed, &error) && placed.asset == revised,
            "Failed refresh discarded the current revision.");
    const auto previous = path.parent_path() / "old-reader.phlo";
    {
        std::ofstream saved(previous, std::ios::binary);
        saved << accepted;
    }
    require(engine::models::loadModelObject(previous.string(), mesh, &error) &&
            mesh.vertices.front().color == glm::vec4(0.5f, 0.75f, 1.f, 1.f),
            "An existing reader lost the child files cited by its root.");
    fs::remove(previous);
    require(!importStaticModel(project, descriptor, sources, request, second, &error) &&
            error.find("since inspection") != std::string::npos, "A stale guard overwrote the new model.");
    catalog = discoverCookedAssets(project, descriptor, sources);
    require(slots(catalog) == beforeSlots, "Reimport changed the material slot IDs.");
    const auto reimported = std::ranges::find(catalog, result.assetPath, &WorkspaceAsset::id);
    require(reimported != catalog.end(), "Reimported model disappeared from the catalog.");
    const auto after = inspectWorkspaceAsset(project, *reimported).at("cooked_model");
    request.expectedCookedHash = parseStaticModelHash(after.at("content_hash").get<std::string>());
    require(request.expectedCookedHash.has_value(), "The revised root has no usable guard.");

    changed["materials"][0]["pbrMetallicRoughness"]["baseColorFactor"] = {0.25f, 1.f, 0.5f, 1.f};
    require(fixture.writeText("competing.gltf", changed.dump()), "Could not write the competing revision.");
    auto competing = request;
    competing.source = fixture.file("competing.gltf");
    request.source = inputs;
    const auto publish = [&](const StaticModelImportRequest& proposal) {
        StaticModelImportResult outcome;
        return importStaticModel(project, descriptor, sources, proposal, outcome);
    };
    auto left = std::async(std::launch::async, publish, request);
    auto right = std::async(std::launch::async, publish, competing);
    const bool firstWon = left.get();
    require(firstWon != right.get(), "Competing reimports did not publish exactly one root.");
    const auto validation = validateCookedAssets(project, descriptor, sources);
    require(validation.assetCount == 1 && validation.issues.empty(),
            "Versioned children, internal locks or temporary packages leaked into the cooked asset catalog.");
}

} // namespace

int main() {
    try {
        verify();
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
