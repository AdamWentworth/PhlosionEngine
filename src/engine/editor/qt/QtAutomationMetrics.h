#pragma once

#include "engine/editor/EditorPerformance.h"

#include <QSize>
#include <QString>

#include <optional>
#include <string>
#include <vector>

class IRenderBackendFrame;

namespace engine::editor::qt {

class AutomationMetrics {
public:
    AutomationMetrics(QString output, std::size_t warmupSamples);
    void add(EditorPerformanceSample sample, const IRenderBackendFrame& renderer);
    void write(const IRenderBackendFrame& renderer, QSize viewport, const std::string& projectId,
               const std::string& sceneId, const QString& previewId, std::optional<float> fixedDelta) const;

private:
    struct Frame {
        EditorPerformanceSample sample;
        bool hasTimings;
    };

    QString output_;
    std::size_t warmupSamples_;
    std::vector<Frame> frames_;
};

} // namespace engine::editor::qt
