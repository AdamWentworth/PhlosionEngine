#pragma once

#include <QImage>

class QWidget;

namespace engine::editor::qt {

struct ViewportImageDifference {
    QImage amplified;
    quint64 changedPixels = 0;
    unsigned maximumChannelError = 0;
    double meanChannelError = 0;
};

QImage readViewportPng(const QString& path);
ViewportImageDifference compareViewportImagePixels(const QImage& reference, const QImage& candidate);
void showViewportImageComparison(QWidget& parent, const QString& folder);

} // namespace engine::editor::qt
