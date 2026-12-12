#include "engine/render/gltf/GltfSceneAsset.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>
#include <limits>
#include <set>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <stdexcept>
#include <string_view>
#include <vector>

#include <nlohmann/json.hpp>

namespace {
namespace fs = std::filesystem;
using Json = nlohmann::json;
using namespace engine::render::gltf::scene;
static_assert(std::endian::native == std::endian::little);

struct Mesh {
    std::vector<std::size_t> primitives;
    std::size_t vertices = 0, triangles = 0;
};

Mesh lookupMesh(const GltfSceneAsset& asset, const std::string& name) {
    const auto node = std::ranges::find(asset.nodes, name, &GltfSceneNode::name);
    if (name.empty() || node == asset.nodes.end() ||
        std::ranges::find(std::next(node), asset.nodes.end(), name, &GltfSceneNode::name) != asset.nodes.end())
        throw std::runtime_error("Expected a unique scene node named " + name);
    const auto index = std::distance(asset.nodes.begin(), node);
    Mesh result;
    for (std::size_t i = 0; i < asset.primitives.size(); ++i) {
        const auto& primitive = asset.primitives[i];
        if (primitive.nodeIndex != index) continue;
        result.primitives.push_back(i);
        result.vertices += primitive.vertices.size();
        result.triangles += primitive.indices.size() / 3;
    }
    if (result.primitives.empty()) throw std::runtime_error("The selected node has no mesh: " + name);
    return result;
}

void writeTopology(const GltfSceneAsset& asset, const Mesh& mesh, std::ostream& stream) {
    std::uint32_t firstVertex = 0;
    for (const auto part : mesh.primitives) {
        const auto& primitive = asset.primitives[part];
        for (const auto index : primitive.indices) {
            const std::uint32_t absolute = firstVertex + index;
            stream.write(reinterpret_cast<const char*>(&absolute), sizeof(absolute));
        }
        firstVertex += static_cast<std::uint32_t>(primitive.vertices.size());
    }
}

std::array<float, 3> posedPosition(const WorldMeshVertex& vertex, const glm::mat4& transform,
                                 std::span<const glm::mat4> palette) {
    const glm::vec4 original(vertex.x, vertex.y, vertex.z, 1.f);
    auto position = original;
    if (!palette.empty()) {
        const std::array weights{vertex.weight0, vertex.weight1, vertex.weight2, vertex.weight3};
        const std::array joints{vertex.joint0, vertex.joint1, vertex.joint2, vertex.joint3};
        float totalWeight = 0.f;
        glm::vec4 skinned(0.f);
        for (std::size_t i = 0; i < weights.size(); ++i) {
            if (weights[i] <= .00001f) continue;
            skinned += (palette[static_cast<std::size_t>(joints[i])] * original) * weights[i];
            totalWeight += weights[i];
        }
        if (totalWeight > .00001f) {
            if (totalWeight < .999f) skinned += original * (1.f - totalWeight);
            position = glm::vec4(glm::vec3(skinned), 1.f);
        }
    }
    const auto world = transform * position;
    return {world.x, world.y, world.z};
}

void writePose(const GltfSceneAsset& asset, const GltfScenePose& pose, const Mesh& mesh, std::ostream& stream) {
    for (const auto part : mesh.primitives) {
        const auto& primitive = asset.primitives[part];
        const auto& transform = pose.global.at(primitive.nodeIndex);
        const auto& palette = pose.palettes[part];
        std::vector<std::array<float, 3>> positions;
        positions.reserve(primitive.vertices.size());
        for (const auto& vertex : primitive.vertices) {
            const auto position = posedPosition(vertex, transform, palette);
            if (!std::ranges::all_of(position, [](float value) { return std::isfinite(value); }))
                throw std::runtime_error("The selected pose contains a non-finite vertex");
            positions.push_back(position);
        }
        static_assert(sizeof(positions[0]) == 3 * sizeof(float));
        stream.write(reinterpret_cast<const char*>(positions.data()), positions.size() * sizeof(positions[0]));
    }
}
}

int main(int argc, char** argv) try {
    if (argc != 4) throw std::runtime_error("Expected an input GLB, an audit profile and a new output directory");
    std::ifstream input(argv[2]);
    if (!input) throw std::runtime_error("Could not open the mesh clearance profile");
    const auto request = Json::parse(input);
    if (request.at("schema") != "phlosion-mesh-clearance-v1") throw std::runtime_error("Unknown mesh clearance profile");
    const int fps = request.value("samples_per_second", 30);
    if (fps < 1 || fps > 240) throw std::runtime_error("Sample rate must be between 1 and 240 Hz");
    std::shared_ptr<const GltfSceneAsset> asset;
    std::string error;
    if (!loadGltfSceneAsset(argv[1], asset, &error)) throw std::runtime_error(error);

    std::map<std::string, Mesh> meshes;
    const auto& pairs = request.at("pairs");
    if (!pairs.is_array() || pairs.empty()) throw std::runtime_error("The profile needs at least one mesh pair");
    for (const auto& pair : pairs) {
        const auto subject = pair.at("subject").get<std::string>();
        const auto against = pair.at("against").get<std::string>();
        const auto excludedHeight = pair.value("exclude_top_m", 0.f);
        if (subject == against || !std::isfinite(excludedHeight) || excludedHeight < 0.f)
            throw std::runtime_error("A pair needs distinct nodes and a finite nonnegative seam exclusion");
        for (const auto& node : {subject, against}) {
            if (!meshes.contains(node)) meshes.emplace(node, lookupMesh(*asset, node));
        }
    }
    struct Clip { int index; float duration; };
    const auto findClip = [&](const std::string& name) {
        const auto matches = [&](const auto& clip) { return clip.name == name; };
        const auto clip = std::ranges::find_if(asset->animations, matches);
        if (name.empty() || clip == asset->animations.end() ||
            std::ranges::find_if(std::next(clip), asset->animations.end(), matches) != asset->animations.end())
            throw std::runtime_error("Expected a unique animation named " + name);
        return Clip{static_cast<int>(std::distance(asset->animations.begin(), clip)), clip->durationSec};
    };
    struct ClipSamples { std::string name; int index, samples; };
    std::vector<ClipSamples> clips;
    std::set<std::string> sampleNames{"Bind pose"};
    for (const auto& name : request.at("clips").get<std::vector<std::string>>()) {
        if (!sampleNames.insert(name).second) throw std::runtime_error("Duplicate audit sample name: " + name);
        const auto clip = findClip(name);
        const double count = std::max(1., std::ceil(static_cast<double>(clip.duration) * fps));
        if (!std::isfinite(count) || count > std::numeric_limits<int>::max())
            throw std::runtime_error("Clip sample count exceeds the supported range: " + name);
        clips.push_back({name, clip.index, static_cast<int>(count)});
    }
    struct BlendSamples {
        std::string name, baseName, targetName;
        Clip base, target;
        int phaseSamples;
        std::vector<float> weights;
    };
    std::vector<BlendSamples> blends;
    const auto blendRequests = request.value("blends", Json::array());
    if (!blendRequests.is_array()) throw std::runtime_error("Blend audit requests must be an array");
    for (const auto& blend : blendRequests) {
        const auto name = blend.at("name").get<std::string>();
        const auto base = blend.at("base").get<std::string>();
        const auto target = blend.at("target").get<std::string>();
        const auto phases = blend.at("phase_samples").get<int>();
        auto weights = blend.at("weights").get<std::vector<float>>();
        if (name.empty() || !sampleNames.insert(name).second)
            throw std::runtime_error("Expected a unique blend audit name: " + name);
        if (base == target || phases < 1 || weights.empty() ||
            !std::ranges::all_of(weights, [](float weight) { return std::isfinite(weight) && weight >= 0.f && weight <= 1.f; }))
            throw std::runtime_error("A blend needs distinct clips, positive phase samples and weights from 0 to 1: " + name);
        blends.push_back({name, base, target, findClip(base), findClip(target), phases, std::move(weights)});
    }
    using engine::render::animation::PoseBlendRequest;
    struct SkinOffset {
        std::size_t primitive, slot;
        glm::vec3 translation;
    };
    struct ExactPose {
        PoseBlendRequest pose;
        Json row;
        std::vector<SkinOffset> offsets;
    };
    std::map<std::pair<std::string, std::string>, std::pair<std::size_t, std::size_t>> offsetSlots;
    const auto findSlot = [&](const std::string& nodeName, const std::string& jointName) {
        const auto key = std::pair{nodeName, jointName};
        if (const auto cached = offsetSlots.find(key); cached != offsetSlots.end()) return cached->second;
        const auto mesh = lookupMesh(*asset, nodeName);
        if (mesh.primitives.size() != 1) throw std::runtime_error("A clearance skin offset needs one skinned primitive");
        const auto part = mesh.primitives.front();
        const auto skinIndex = asset->primitives[part].skinIndex;
        if (skinIndex < 0) throw std::runtime_error("A clearance skin offset needs a skinned primitive");
        const auto& skin = asset->skins[skinIndex];
        const auto matches = [&](int node) { return asset->nodes[node].name == jointName; };
        const auto joint = std::ranges::find_if(skin.joints, matches);
        if (jointName.empty() || joint == skin.joints.end() || std::find_if(std::next(joint), skin.joints.end(), matches) != skin.joints.end())
            throw std::runtime_error("Expected a unique clearance skin joint named " + jointName);
        return offsetSlots.emplace(key, std::pair{part, static_cast<std::size_t>(joint - skin.joints.begin())}).first->second;
    };
    std::vector<ExactPose> exactPoses;
    const auto sequences = request.value("sequences", Json::array());
    if (!sequences.is_array()) throw std::runtime_error("Pose sequences must be an array");
    for (const auto& sequence : sequences) {
        const auto name = sequence.at("name").get<std::string>();
        if (name.empty() || !sampleNames.insert(name).second)
            throw std::runtime_error("Expected a unique pose sequence name: " + name);
        const auto& frames = sequence.at("poses");
        if (!frames.is_array() || frames.empty())
            throw std::runtime_error("A pose sequence needs at least one frame: " + name);
        int lastFrame = -1;
        for (const auto& frame : frames) {
            const auto number = frame.at("frame").get<std::int64_t>();
            const auto base = frame.at("base").get<std::string>();
            const float time = frame.at("seconds").get<float>();
            if (!frame.at("frame").is_number_integer() || number <= lastFrame || number > std::numeric_limits<int>::max() ||
                !std::isfinite(time) || time < 0.f)
                throw std::runtime_error("A pose sequence needs increasing frame numbers and finite nonnegative times: " + name);
            lastFrame = static_cast<int>(number);
            PoseBlendRequest pose{findClip(base).index, time, -1, 0.f, 0.f, {}};
            Json row{{"clip", name}, {"frame", number}, {"base", base}, {"seconds", time}};
            if (frame.contains("target")) {
                const auto target = frame.at("target").get<std::string>();
                const auto targetTime = frame.at("target_seconds").get<float>();
                const auto weight = frame.at("weight").get<float>();
                if (!std::isfinite(targetTime) || targetTime < 0.f || !std::isfinite(weight) || weight < 0.f || weight > 1.f)
                    throw std::runtime_error("A sampled blend needs a finite nonnegative target time and a weight from 0 to 1: " + name);
                pose.targetClipIndex = findClip(target).index;
                pose.targetTimeSec = targetTime;
                pose.crossfadeWeight = weight;
                row["blend"] = {{"base", base}, {"target", target}, {"target_seconds", targetTime}, {"weight", weight}};
            } else if (frame.contains("target_seconds") || frame.contains("weight")) {
                throw std::runtime_error("Blend times and weights require a target clip: " + name);
            }
            const auto inputs = frame.value("skin_offsets", Json::array());
            if (!inputs.is_array() || inputs.size() > 1024)
                throw std::runtime_error("Invalid clearance skin offset list");
            std::vector<SkinOffset> offsets;
            std::set<std::pair<std::size_t, std::size_t>> seen;
            for (const auto& offset : inputs) {
                const auto [primitive, slot] = findSlot(offset.at("node").get<std::string>(), offset.at("joint").get<std::string>());
                const auto translation = offset.at("translation").get<std::array<float, 3>>();
                if (!std::ranges::all_of(translation, [](float x) { return std::isfinite(x) && std::abs(x) <= 1000.f; }) ||
                    !seen.emplace(primitive, slot).second)
                    throw std::runtime_error("Invalid or repeated clearance skin offset");
                offsets.push_back({primitive, slot, {translation[0], translation[1], translation[2]}});
            }
            if (!offsets.empty()) row["skin_offset_count"] = offsets.size();
            exactPoses.push_back({std::move(pose), std::move(row), std::move(offsets)});
        }
    }
    const fs::path output(argv[3]);
    if (!fs::create_directory(output)) throw std::runtime_error("The output directory must be new");
    std::ofstream indices(output / "indices.u32", std::ios::binary);
    std::ofstream positions(output / "positions.f32", std::ios::binary);
    Json report{{"profile", request}, {"meshes", Json::array()}, {"frames", Json::array()}};
    for (const auto& [name, mesh] : meshes) {
        writeTopology(*asset, mesh, indices);
        report["meshes"].push_back({{"node", name}, {"vertices", mesh.vertices}, {"triangles", mesh.triangles}});
    }
    const auto record = [&](const GltfScenePose& pose, Json row) {
        for (const auto& [node, mesh] : meshes) writePose(*asset, pose, mesh, positions);
        report["frames"].push_back(std::move(row));
    };
    const auto sample = [&](int clip, float time, std::string_view name) {
        GltfScenePose pose;
        if (!sampleGltfScenePose(asset, time, clip, pose, &error)) throw std::runtime_error(error);
        record(pose, {{"clip", name}, {"seconds", time}});
    };
    sample(kBindPoseClip, 0.f, "Bind pose");
    for (const auto& clip : clips) {
        for (int i = 0; i < clip.samples; ++i) sample(clip.index, static_cast<float>(i) / fps, clip.name);
    }
    const auto sampleBlend = [&](const PoseBlendRequest& request, Json metadata, std::span<const SkinOffset> offsets = {}) {
        GltfScenePose pose;
        if (!sampleGltfSceneBlendedPose(asset, request, pose, &error)) throw std::runtime_error(error);
        for (const auto& offset : offsets)
            pose.palettes[offset.primitive][offset.slot][3] += glm::vec4(offset.translation, 0.f);
        record(pose, std::move(metadata));
    };
    for (const auto& blend : blends) {
        for (int i = 0; i < blend.phaseSamples; ++i) {
            const float phase = static_cast<float>(i) / blend.phaseSamples;
            const float baseTime = phase * blend.base.duration;
            const float targetTime = phase * blend.target.duration;
            for (const float weight : blend.weights) {
                sampleBlend({blend.base.index, baseTime, blend.target.index, targetTime, weight, {}},
                    {{"clip", blend.name}, {"seconds", baseTime}, {"blend", {
                    {"base", blend.baseName}, {"target", blend.targetName}, {"phase", phase},
                    {"target_seconds", targetTime}, {"weight", weight}}}});
            }
        }
    }
    for (auto& exact : exactPoses) sampleBlend(exact.pose, std::move(exact.row), exact.offsets);
    indices.close();
    positions.close();
    std::ofstream manifest(output / "samples.json");
    manifest << report.dump(2) << '\n';
    if (!indices || !positions || !manifest) throw std::runtime_error("Could not write all sampled mesh data");
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
