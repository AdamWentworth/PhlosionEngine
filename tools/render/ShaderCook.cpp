#include "engine/render/d3d12/D3D12RenderBackendPipelineCompile.h"
#include "engine/render/PreparationBatch.h"
#include "engine/render/ShaderCacheStorage.h"

#include <nlohmann/json.hpp>
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string_view>
#include <vector>

#ifdef _WIN32
namespace {
namespace pipeline = engine::render::d3d12_pipeline_compile;
namespace cache = engine::render::shader_cache;
using nlohmann::json;

constexpr std::string_view usage =
    "Usage: PhlosionShaderCook <recipe-directory> <output-directory>\n"
    "       PhlosionShaderCook --add-missing <recipe-directory> <output-directory>\n"
    "       PhlosionShaderCook --verify <recipe-directory> <package-directory>";

struct Recipe {
    std::string source;
    std::string entry;
    std::string target;
    UINT flags1;
    UINT flags2;
    pipeline::HlslCompiler compiler;
    std::uint64_t key;

    bool operator==(const Recipe&) const = default;
};

std::vector<Recipe> readRecipes(const std::filesystem::path& directory) {
    constexpr std::size_t maxRecipeBytes = cache::maxShaderBytes + 65536;
    constexpr std::size_t maxTotalBytes = 256u * 1024u * 1024u;
    std::size_t totalBytes = 0;
    std::vector<Recipe> recipes;
    for (const auto& item : std::filesystem::directory_iterator(directory)) {
        if (item.path().extension() != ".json") continue;
        const auto size = item.file_size();
        if (size > maxRecipeBytes || recipes.size() == 4096 || totalBytes + size > maxTotalBytes) {
            throw std::runtime_error("Shader recipes exceed the preparation limits");
        }
        totalBytes += static_cast<std::size_t>(size);
        const auto document = json::parse(std::ifstream(item.path()));
        const auto policy = document.at("compiler_policy").get<std::string>();
        if (document.at("schema") != 1 || (policy != "fxc-sm5-v1" && policy != "dxc-sm6-hv2016-gec-v1")) {
            throw std::runtime_error("Unsupported shader recipe schema or compiler policy");
        }
        Recipe recipe{
            .source = document.at("source").get<std::string>(),
            .entry = document.at("entry").get<std::string>(),
            .target = document.at("target").get<std::string>(),
            .flags1 = document.at("flags1").get<UINT>(), .flags2 = document.at("flags2").get<UINT>(),
            .compiler = policy == "fxc-sm5-v1" ? pipeline::HlslCompiler::Legacy : pipeline::HlslCompiler::Modern,
            .key = 0
        };
        recipe.key = pipeline::shaderRequestKey(recipe.source.data(), recipe.source.size(), recipe.entry.c_str(),
            recipe.target.c_str(), recipe.flags1, recipe.flags2, recipe.compiler);
        if (document.at("key").get<std::string>() != cache::name(recipe.key)) {
            throw std::runtime_error("Shader recipe identity is stale or changed: " + item.path().filename().string());
        }
        recipes.push_back(std::move(recipe));
    }
    if (recipes.empty()) throw std::runtime_error("Shader recipe directory is empty");
    std::ranges::sort(recipes, {}, &Recipe::key);
    for (std::size_t i = 1; i < recipes.size(); ++i) {
        if (recipes[i - 1].key == recipes[i].key && recipes[i - 1] != recipes[i]) {
            throw std::runtime_error("Different recipes share a shader key: " + cache::name(recipes[i].key));
        }
    }
    recipes.erase(std::unique(recipes.begin(), recipes.end()), recipes.end());
    return recipes;
}

std::filesystem::path shaderFile(const std::filesystem::path& root, std::uint64_t key) {
    return root / "d3d12" / (cache::name(key) + ".shader");
}

int verify(const std::vector<Recipe>& recipes, const std::filesystem::path& directory) {
    auto missing = json::array();
    auto invalid = json::array();
    for (const auto& recipe : recipes) {
        const auto path = shaderFile(directory, recipe.key);
        if (!cache::read(path, 1, recipe.key, cache::maxShaderBytes).empty()) continue;
        std::error_code error;
        auto& failures = std::filesystem::exists(path, error) || error ? invalid : missing;
        failures.push_back(cache::name(recipe.key));
    }
    const auto valid = recipes.size() - missing.size() - invalid.size();
    std::cout << json{{"schema", "phlosion-prepared-hlsl-check-v1"}, {"required", recipes.size()},
        {"valid", valid}, {"missing", missing}, {"invalid", invalid}}.dump() << '\n';
    return valid == recipes.size() ? 0 : 1;
}

void cook(const std::vector<Recipe>& recipes, const std::filesystem::path& output, bool addMissing) {
    if (_putenv_s("PHLOSION_PREPARED_SHADER_DIR", (output / "no-input-package").string().c_str()) ||
        _putenv_s("PHLOSION_SHADER_RECIPE_DIR", "") || _putenv_s("PHLOSION_REQUIRE_PREPARED_SHADERS", "") ||
        _putenv_s("PHLOSION_REQUIRE_SHADER_CACHE_WRITES", "1")) {
        throw std::runtime_error("Cannot configure shader preparation output");
    }
    engine::render::PreparationBatch jobs;
    for (const auto& recipe : recipes) {
        if (addMissing) {
            const auto file = shaderFile(output, recipe.key);
            if (std::filesystem::exists(file)) {
                if (cache::read(file, 1, recipe.key, cache::maxShaderBytes).empty())
                    throw std::runtime_error("Invalid inherited shader: " + cache::name(recipe.key));
                continue;
            }
        }
        jobs.add([&recipe, &output] {
            Microsoft::WRL::ComPtr<ID3DBlob> code, error;
            if (!pipeline::compileHlslWithCache(recipe.source.data(), recipe.source.size(), recipe.entry.c_str(),
                recipe.target.c_str(), recipe.flags1, recipe.flags2, code, error, recipe.compiler)) {
                throw std::runtime_error("Shader preparation failed: " + pipeline::d3dCompileErrorMessage(error.Get()));
            }
            if (!cache::write(shaderFile(output, recipe.key), 1, recipe.key,
                {static_cast<const std::uint8_t*>(code->GetBufferPointer()), code->GetBufferSize()})) {
                throw std::runtime_error("Prepared shader package is not writable");
            }
        });
    }
    jobs.run();
    std::cout << "Prepared " << recipes.size() << " HLSL shaders; no GPU/device or game assets required.\n";
}

} // namespace
#endif

int main(int argc, char** argv) try {
#ifdef _WIN32
    if (argc == 2 && std::string_view(argv[1]) == "--help") {
        std::cout << usage << '\n';
        return 0;
    }
    const bool verifying = argc > 1 && std::string_view(argv[1]) == "--verify";
    const bool addMissing = argc > 1 && std::string_view(argv[1]) == "--add-missing";
    const int first = verifying || addMissing ? 2 : 1;
    if (argc != first + 2) throw std::runtime_error(std::string(usage));
    const auto recipes = readRecipes(argv[first]);
    const std::filesystem::path directory = argv[first + 1];
    if (verifying) return verify(recipes, directory);
    cook(recipes, directory, addMissing);
    return 0;
#else
    (void)argc;
    (void)argv;
    throw std::runtime_error("HLSL preparation requires Windows");
#endif
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
