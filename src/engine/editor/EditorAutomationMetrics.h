#pragma once

#include "engine/render/IRenderBackendFrame.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <numeric>
#include <span>
#include <vector>

namespace engine::editor {

inline nlohmann::json automationFrameStats(const IRenderBackendFrame& renderer) {
    IRenderBackendFrame::BackendFrameStats stats{};
    const bool valid = renderer.getLastFrameStats(stats);
    return {
        {"valid", valid}, {"draw_calls", stats.drawCalls}, {"triangles", stats.triangles},
        {"indexed_opaque_draws", stats.indexedOpaqueDraws}, {"indexed_blend_draws", stats.indexedBlendDraws},
        {"indexed_cached_draws", stats.indexedCachedDraws}, {"indexed_dynamic_draws", stats.indexedDynamicDraws},
        {"indexed_instanced_draws", stats.indexedInstancedDraws}, {"geometry_switches", stats.indexedGeometrySwitches},
        {"material_switches", stats.indexedMaterialSwitches}, {"texture_switches", stats.indexedTextureSwitches},
        {"fast_scene_instances", stats.fastSceneInstances}, {"fast_scene_draw_classes", stats.fastSceneDrawClasses},
        {"fast_scene_visible_skeletons", stats.fastSceneVisibleSkeletons},
        {"fast_scene_palette_upload_bytes", stats.fastScenePaletteUploadBytes}
    };
}

inline nlohmann::json automationMetricSummary(std::span<const double> samples, std::size_t skip = 0) {
    if (skip >= samples.size()) {
        return {{"sample_count", 0}};
    }
    const auto retained = samples.subspan(skip);
    std::vector<double> sorted(retained.begin(), retained.end());
    std::sort(sorted.begin(), sorted.end());
    const auto count = sorted.size();
    const auto percentile = static_cast<std::size_t>(std::ceil(count * 0.95)) - 1;
    return {
        {"sample_count", count}, {"mean_ms", std::accumulate(sorted.begin(), sorted.end(), 0.0) / count},
        {"min_ms", sorted.front()}, {"max_ms", sorted.back()}, {"p95_ms", sorted[percentile]}
    };
}

} // namespace engine::editor
