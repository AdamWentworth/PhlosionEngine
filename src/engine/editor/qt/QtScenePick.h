#pragma once

#include "engine/editor/EditorScenePick.h"

#include <QMenu>
#include <algorithm>
#include <optional>

namespace engine::editor::qt {

// A cancelled menu keeps the current selection. A click in empty space clears it.
inline std::optional<QByteArray> pickSceneEntry(std::span<const ScenePick> hits, bool choose,
                                               QPoint global, QWidget* parent) {
    if (hits.empty()) return choose ? std::nullopt : std::optional{QByteArray{}};
    const auto solid = std::ranges::find_if(hits, [](const auto& hit) {
        return hit.kind != ScenePickKind::PassThrough;
    });
    const auto& preferred = solid != hits.end() ? *solid : hits.front();
    if (!choose) return QByteArray::fromStdString(preferred.id);

    QMenu menu(parent);
    menu.setToolTipsVisible(true);
    menu.addSection(QStringLiteral("Pick Object"));
    for (const auto& hit : hits) {
        auto name = QString::fromStdString(hit.name.empty() ? hit.id : hit.name);
        name.replace(QStringLiteral("&"), QStringLiteral("&&"));
        if (hit.kind == ScenePickKind::PassThrough) name += QStringLiteral("  (see-through)");
        if (hit.kind == ScenePickKind::Marker) name += QStringLiteral("  (marker)");
        auto* entry = menu.addAction(name);
        entry->setData(QByteArray::fromStdString(hit.id));
        entry->setToolTip(QString::fromStdString(hit.id));
        if (&hit == &preferred) menu.setDefaultAction(entry);
    }
    if (const auto* chosen = menu.exec(global)) return chosen->data().toByteArray();
    return std::nullopt;
}

} // namespace engine::editor::qt
