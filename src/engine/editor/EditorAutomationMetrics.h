#pragma once

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <numeric>
#include <span>
#include <vector>

namespace engine::editor {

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
