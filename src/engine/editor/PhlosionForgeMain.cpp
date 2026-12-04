#include "StaticModelImport.h"
#include "engine/core/Paths.h"

#include <nlohmann/json.hpp>

#include <filesystem>
#include <format>
#include <iostream>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace {

constexpr auto kUsage = "PhlosionForge inspect-static --source=<model.gltf-or-glb>\n"
                        "PhlosionForge import-static --project=<descriptor> --mount=<id> "
                        "--source=<model.gltf-or-glb> [--asset-id=<id>] [--expected-source-hash=<hex>]\n"
                        "PhlosionForge reimport-static --project=<descriptor> --mount=<id> "
                        "--source=<model.gltf-or-glb> --asset-id=<id> --expected-content-hash=<hex> "
                        "[--expected-source-hash=<hex>]";

struct Options {
    std::filesystem::path project;
    bool inspect = false;
    engine::editor::StaticModelImportRequest request;
};

Options parse(int count, const char* const* args) {
    if (count < 2) throw std::runtime_error(kUsage);
    const std::string_view command(args[1]);
    const bool reimport = command == "reimport-static";
    const bool inspect = command == "inspect-static";
    if (!reimport && !inspect && command != "import-static") throw std::runtime_error(kUsage);
    Options result{.project = {}, .inspect = inspect, .request = {}};
    auto& request = result.request;
    for (int i = 2; i < count; ++i) {
        const auto arg = std::string_view(args[i]);
        const auto equals = arg.find('=');
        if (equals == std::string_view::npos || equals + 1 == arg.size()) {
            throw std::runtime_error("Expected a named option and value.");
        }
        const auto option = arg.substr(0, equals);
        const auto value = arg.substr(equals + 1);
        if (option == "--source" && request.source.empty()) {
            request.source = engine::paths::fromUtf8(value);
            continue;
        }
        if (inspect) throw std::runtime_error(kUsage);
        if (option == "--project" && result.project.empty()) result.project = engine::paths::fromUtf8(value);
        else if (option == "--mount" && request.mountId.empty()) request.mountId = value;
        else if (option == "--asset-id" && request.assetId.empty()) request.assetId = value;
        else if (option == "--expected-content-hash" && reimport && !request.expectedCookedHash) {
            request.expectedCookedHash = engine::editor::parseStaticModelHash(value);
            if (!request.expectedCookedHash) throw std::runtime_error("Enter a hexadecimal cooked content hash.");
        } else if (option == "--expected-source-hash" && !request.expectedSourceHash) {
            request.expectedSourceHash = engine::editor::parseStaticModelHash(value);
            if (!request.expectedSourceHash) throw std::runtime_error("Enter a hexadecimal source content hash.");
        } else throw std::runtime_error("Unknown or repeated option " + std::string(option));
    }
    if (request.source.empty()) throw std::runtime_error(kUsage);
    if (inspect) return result;
    if (result.project.empty() || request.mountId.empty() ||
        (reimport && (request.assetId.empty() || !request.expectedCookedHash))) throw std::runtime_error(kUsage);
    if (request.assetId.empty()) request.assetId = engine::editor::suggestStaticModelImportId(engine::paths::toUtf8(request.source.stem()));
    return result;
}

nlohmann::json describeCandidate(const engine::editor::StaticModelCandidate& candidate) {
    auto sources = nlohmann::json::array();
    for (const auto& file : candidate.sources) {
        sources.push_back({{"path", file.path}, {"bytes", file.bytes}, {"content_hash", std::format("{:016x}", file.contentHash)}});
    }
    return {{"schema", "phlosion-static-model-candidate-v1"}, {"suggested_asset_id", candidate.suggestedAssetId},
        {"vertices", candidate.vertices}, {"triangles", candidate.triangles}, {"material_slots", candidate.materialSlots},
        {"texture_bindings", candidate.textureBindings}, {"bounds_min", candidate.boundsMin}, {"bounds_max", candidate.boundsMax},
        {"source_hash", std::format("{:016x}", candidate.sourceHash)}, {"sources", std::move(sources)}};
}

int runForge(int argc, const char* const* argv) {
    if (argc == 2 && std::string_view(argv[1]) == "--help") {
        std::cout << kUsage << '\n';
        return 0;
    }
    try {
        const auto options = parse(argc, argv);
        if (options.inspect) {
            engine::editor::StaticModelCandidate candidate;
            std::string error;
            if (!engine::editor::inspectStaticModel(options.request.source, candidate, &error)) throw std::runtime_error(error);
            std::cout << "[PhlosionForge] " << describeCandidate(candidate).dump() << '\n';
            return 0;
        }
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

} // namespace

#ifdef _WIN32
int wmain(int argc, wchar_t** argv) {
    std::vector<std::u8string> arguments;
    arguments.reserve(argc);
    for (int index = 0; index < argc; ++index) {
        arguments.push_back(std::filesystem::path(argv[index]).u8string());
    }
    std::vector<const char*> values;
    values.reserve(argc);
    for (const auto& argument : arguments) values.push_back(reinterpret_cast<const char*>(argument.c_str()));
    return runForge(argc, values.data());
}
#else
int main(int argc, char** argv) {
    return runForge(argc, argv);
}
#endif
