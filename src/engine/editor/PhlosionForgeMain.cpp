#include "StaticModelImport.h"

#include <nlohmann/json.hpp>

#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string_view>

namespace {

constexpr auto kUsage = "PhlosionForge import-static --project=<descriptor> --mount=<id> "
                        "--source=<model.gltf-or-glb> [--asset-id=<id>]\n"
                        "PhlosionForge reimport-static --project=<descriptor> --mount=<id> "
                        "--source=<model.gltf-or-glb> --asset-id=<id> --expected-content-hash=<hex>";

struct Options {
    std::filesystem::path project;
    engine::editor::StaticModelImportRequest request;
};

Options parse(int count, char** args) {
    if (count < 2) throw std::runtime_error(kUsage);
    const std::string_view command(args[1]);
    const bool reimport = command == "reimport-static";
    if (!reimport && command != "import-static") throw std::runtime_error(kUsage);
    Options result;
    auto& request = result.request;
    for (int i = 2; i < count; ++i) {
        const auto arg = std::string_view(args[i]);
        const auto equals = arg.find('=');
        if (equals == std::string_view::npos || equals + 1 == arg.size()) {
            throw std::runtime_error("Expected a named option and value.");
        }
        const auto option = arg.substr(0, equals);
        const auto value = arg.substr(equals + 1);
        if (option == "--project" && result.project.empty()) result.project = value;
        else if (option == "--mount" && request.mountId.empty()) request.mountId = value;
        else if (option == "--source" && request.source.empty()) request.source = value;
        else if (option == "--asset-id" && request.assetId.empty()) request.assetId = value;
        else if (option == "--expected-content-hash" && reimport && !request.expectedCookedHash) {
            request.expectedCookedHash = engine::editor::parseStaticModelCookedHash(value);
            if (!request.expectedCookedHash) throw std::runtime_error("Enter a hexadecimal cooked content hash.");
        }
        else throw std::runtime_error("Unknown or repeated option " + std::string(option));
    }
    if (result.project.empty() || request.source.empty() || request.mountId.empty() ||
        (reimport && (request.assetId.empty() || !request.expectedCookedHash))) throw std::runtime_error(kUsage);
    if (request.assetId.empty()) request.assetId = engine::editor::suggestStaticModelImportId(request.source.stem().string());
    return result;
}

} // namespace

int main(int argc, char** argv) {
    if (argc == 2 && std::string_view(argv[1]) == "--help") {
        std::cout << kUsage << '\n';
        return 0;
    }
    try {
        const auto options = parse(argc, argv);
        const auto descriptor = std::filesystem::absolute(options.project);
        engine::editor::ProjectDescriptor project;
        engine::editor::AssetBrowserSources sources;
        std::string error;
        if (!engine::editor::loadProjectDescriptor(descriptor, project, &error, &sources)) throw std::runtime_error(error);
        engine::editor::StaticModelImportResult result;
        if (!engine::editor::importStaticModel(descriptor.parent_path(), project, sources,
                options.request, result, &error)) throw std::runtime_error(error);
        const nlohmann::json report{
            {"schema", "phlosion-static-model-import-v1"}, {"project_id", project.projectId},
            {"asset_path", result.assetPath}, {"vertices", result.vertices}, {"triangles", result.triangles},
            {"source_bytes", result.bytes.sourceBytes}, {"cooked_bytes", result.bytes.cookedBytes},
            {"textures", result.bytes.textureCount}
        };
        std::cout << "[PhlosionForge] " << report.dump() << '\n';
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "[PhlosionForge] " << error.what() << '\n';
        return 1;
    }
}
