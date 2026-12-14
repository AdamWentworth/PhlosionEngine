#pragma once

#include <QColor>
#include <QIcon>
#include <QPixmap>

#include <array>
#include <cmath>

namespace engine::editor::qt {

inline QColor displayColor(const std::array<float, 3>& color) {
    const auto encode = [](float x) {
        return x <= .0031308f ? x * 12.92f : 1.055f * std::pow(x, 1.f / 2.4f) - .055f;
    };
    return QColor::fromRgbF(encode(color[0]), encode(color[1]), encode(color[2]));
}

inline std::array<float, 3> linearColor(QColor color) {
    const auto decode = [](float x) {
        return x <= .04045f ? x / 12.92f : std::pow((x + .055f) / 1.055f, 2.4f);
    };
    return {decode(color.redF()), decode(color.greenF()), decode(color.blueF())};
}

inline QIcon swatch(QColor color) {
    if (!color.isValid()) return {};
    QPixmap icon(18, 18);
    icon.fill(color);
    return QIcon(icon);
}

} // namespace engine::editor::qt
