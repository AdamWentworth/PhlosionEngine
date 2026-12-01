#include "FixtureCookedScene.h"
#include "FixtureScenePlacement.h"

#include "engine/editor/ProjectDescriptor.h"

#include <algorithm>
#include <iostream>
#include <stdexcept>
#include <string_view>

int main(int argc, char** argv) {
    using namespace engine::editor;
    using namespace engine::fixture;

    if (argc != 3) {
        std::cerr << "Run PublicAssetFixtureCook <project.json> <output-directory>\n";
        return argc == 2 && std::string_view(argv[1]) == "--help" ? 0 : 1;
    }
    try {
        if (!argv[1][0] || !argv[2][0]) {
            throw std::runtime_error("Project and output directory paths must be nonempty.");
        }
        const std::filesystem::path projectPath(argv[1]);
        const std::filesystem::path output = std::filesystem::absolute(argv[2]);
        ProjectDescriptor project;
        std::string error;
        if (!loadProjectDescriptor(projectPath, project, &error)) {
            throw std::runtime_error(error);
        }
        const auto startup = std::ranges::find(project.scenes, project.startupSceneId, &ProjectScene::sceneId);
        if (startup == project.scenes.end() || startup->sceneId != kFixtureSceneId || startup->authoredScenePath.empty()) {
            throw std::runtime_error("The project must start in the public fixture scene and declare an authored scene path.");
        }
        std::filesystem::path authored;
        if (!resolveAuthoredScenePath(projectPath, *startup, authored, &error)) {
            throw std::runtime_error(error);
        }
        auto bundle = buildFixtureBundle(FixtureContentVariant::A);
        const auto marker = std::ranges::find(bundle.meshes,
            fixtureMeshAssetId(kFixtureMarkerId, bundle.contentId), &FixtureMeshResource::assetId);
        if (marker == bundle.meshes.end()) {
            throw std::runtime_error("The source fixture has no marker to cook.");
        }
        FixtureScenePlacement placement;
        if (!placement.open(authored, startup->sceneId, startup->environmentAssetId,
                static_cast<std::uint32_t>(marker - bundle.meshes.begin()), &error)) {
            throw std::runtime_error(error);
        }
        if (placement.hasOverride()) {
            bundle = buildFixtureBundle(FixtureContentVariant::A, placement.translation());
        }
        const auto overlapsInput = [&](const std::string& resource) {
            const auto destination = output / resource;
            std::error_code ignored;
            return std::filesystem::equivalent(destination, projectPath, ignored)
                || std::filesystem::equivalent(destination, authored, ignored);
        };
        if (overlapsInput(bundle.virtualPath) || overlapsInput(bundle.dependencyVirtualPath)
            || std::ranges::any_of(bundle.meshes,
                [&](const FixtureMeshResource& mesh) { return overlapsInput(mesh.virtualPath); })) {
            throw std::runtime_error("The cooked output overlaps a project input.");
        }
        if (!writeCookedFixture(bundle, output, &error)) {
            throw std::runtime_error(error);
        }
        std::cout << "Cooked " << (output / bundle.virtualPath).generic_string()
                  << " with " << bundle.meshes.size() + 1 << " loose dependencies\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "[PublicAssetFixture][Cook] " << error.what() << '\n';
        return 1;
    }
}
