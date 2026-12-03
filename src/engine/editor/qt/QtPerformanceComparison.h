#pragma once

#include <QString>

class QWidget;

namespace engine::editor::qt {

void comparePerformanceRecordings(QWidget& parent, const QString& folder, const QString& lastRecording);

} // namespace engine::editor::qt
