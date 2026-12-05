#include "engine/editor/EditorPerformanceReport.h"

#include <cmath>
#include <fstream>
#include <stdexcept>
#include <string_view>

namespace engine::editor {
namespace {

double frameTiming(const nlohmann::json& frame, const char* name) {
    const auto& value = frame.at(name);
    if (!value.is_number()) {
        throw std::runtime_error(std::string("Missing numeric frame timing ") + name + ".");
    }
    const auto milliseconds = value.get<double>();
    if (!std::isfinite(milliseconds) || milliseconds < 0) {
        throw std::runtime_error(std::string("Invalid frame timing ") + name + ".");
    }
    return milliseconds;
}

const nlohmann::json* objectMember(const nlohmann::json* group, std::string_view member) {
    if (!group) return nullptr;
    const auto value = group->find(member);
    return value != group->end() && value->is_object() ? &*value : nullptr;
}

std::optional<double> optionalTiming(const nlohmann::json* group, std::string_view field) {
    if (!group) return std::nullopt;
    const auto value = group->find(field);
    if (value == group->end() || !value->is_number()) return std::nullopt;
    const double milliseconds = value->get<double>();
    return std::isfinite(milliseconds) && milliseconds >= 0 ? std::optional{milliseconds} : std::nullopt;
}

std::optional<RecordedGamePreparation> readGamePreparation(const nlohmann::json* group) {
    const auto duration = optionalTiming(group, "prepare_ms");
    if (!duration) return std::nullopt;
    const auto initialized = group->find("initialize_ms");
    const auto initialization = optionalTiming(group, "initialize_ms");
    const auto scene = group->find("scene");
    const auto scenario = group->find("scenario");
    if (initialized == group->end() || (!initialized->is_null() && !initialization) || initialization > duration ||
        scene == group->end() || !scene->is_string() || scenario == group->end() || !scenario->is_string()) {
        return std::nullopt;
    }
    const auto& sceneId = scene->get_ref<const std::string&>();
    const auto& scenarioId = scenario->get_ref<const std::string&>();
    if (sceneId.empty() || scenarioId.empty()) return std::nullopt;
    return RecordedGamePreparation{sceneId, scenarioId, *duration, initialization};
}

} // namespace

std::optional<double> performanceTiming(const EditorPerformanceSample& sample, PerformanceChannel channel) {
    switch (channel) {
    case PerformanceChannel::Frame: return sample.frameMs;
    case PerformanceChannel::Viewport: return sample.viewportMs;
    case PerformanceChannel::Simulation: return sample.simulationMs;
    case PerformanceChannel::Gpu: return sample.gpuValid ? std::optional{sample.gpuMs} : std::nullopt;
    case PerformanceChannel::Present: return sample.presentMs;
    case PerformanceChannel::Count: return std::nullopt;
    }
    return std::nullopt;
}

PerformanceReport readPerformanceReport(const std::filesystem::path& path) {
    constexpr std::uintmax_t maxBytes = 64 * 1024 * 1024;
    std::error_code fileError;
    const auto bytes = std::filesystem::file_size(path, fileError);
    if (fileError || bytes > maxBytes) {
        throw std::runtime_error("Could not read a performance recording up to 64 MiB.");
    }
    std::ifstream stream(path, std::ios::binary);
    std::string contents(static_cast<std::size_t>(bytes), '\0');
    if (!stream.read(contents.data(), static_cast<std::streamsize>(contents.size())) || stream.peek() != std::ifstream::traits_type::eof()) {
        throw std::runtime_error("The performance recording could not be read in full.");
    }
    const auto document = nlohmann::json::parse(contents, [](int depth, nlohmann::json::parse_event_t, nlohmann::json&) {
        if (depth > 24) {
            throw std::runtime_error("The performance recording has unexpected nested data.");
        }
        return true;
    });
    if (!document.is_object() || document.value("schema", "") != std::string_view("phlosion-performance-recording-v1")) {
        throw std::runtime_error("Choose a Phlosion viewport performance recording.");
    }
    const auto& frames = document.at("frames");
    const auto& context = document.at("context");
    if (!frames.is_array() || frames.empty() || frames.size() > 100'000 || !context.is_object()) {
        throw std::runtime_error("The performance recording needs a viewport context and up to 100,000 frames.");
    }

    PerformanceReport report;
    report.context = context;
    report.startingSetup = document.value("starting_setup", nlohmann::json::object());
    const auto* startup = objectMember(&document, "startup");
    const auto* catalog = objectMember(startup, "content_catalog");
    report.firstPresentMs = optionalTiming(objectMember(startup, "first_present"), "elapsed_ms");
    report.rendererInitMs = optionalTiming(startup, "renderer_init_ms");
    report.scenePrewarmMs = optionalTiming(startup, "scene_prewarm_ms");
    report.catalogDiscoveryMs = optionalTiming(catalog, "discovery_ms");
    report.catalogPublishMs = optionalTiming(catalog, "publish_ms");
    report.gamePreparation = readGamePreparation(objectMember(&document, "last_game_preparation"));
    report.frames.reserve(frames.size());
    for (const auto& frame : frames) {
        EditorPerformanceSample sample;
        sample.frameMs = frameTiming(frame, "frame_ms");
        sample.viewportMs = frameTiming(frame, "viewport_cpu_ms");
        sample.simulationMs = frameTiming(frame, "simulation_cpu_ms");
        sample.presentMs = frameTiming(frame, "present_wait_ms");
        if (const auto gpu = frame.find("gpu_ms"); gpu != frame.end() && !gpu->is_null()) {
            sample.gpuMs = frameTiming(frame, "gpu_ms");
            sample.gpuValid = true;
        }
        if (sample.frameMs == 0) {
            throw std::runtime_error("Recorded frame durations must be positive.");
        }
        report.seconds += sample.frameMs / 1000;
        report.frames.push_back(sample);
    }
    if (!std::isfinite(report.seconds)) {
        throw std::runtime_error("The recording duration is invalid.");
    }
    for (std::size_t index = 0; index < report.summaries.size(); ++index) {
        std::vector<double> values;
        values.reserve(report.frames.size());
        for (const auto& sample : report.frames) {
            if (const auto timing = performanceTiming(sample, static_cast<PerformanceChannel>(index))) {
                values.push_back(*timing);
            }
        }
        report.summaries[index] = summarizePerformance(std::move(values));
    }
    return report;
}

} // namespace engine::editor
