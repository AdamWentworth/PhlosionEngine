#pragma once

#include "engine/editor/EditorScenePick.h"

#include <QMenu>
#include <algorithm>
#include <optional>

namespace engine::editor::qt {

struct GameStartChoice {
    SceneGameStart request;
    bool chosen = false;
};

// A cancelled menu keeps the current selection. A click in empty space clears it.
inline std::optional<QByteArray> pickSceneEntry(std::span<const ScenePick> hits, bool choose,
                                               QPoint global, QWidget* parent,
                                               GameStartChoice* play = nullptr) {
    if (play) play->chosen = false;
    if (hits.empty() && (!choose || !play)) return choose ? std::nullopt : std::optional{QByteArray{}};
    const auto solid = std::ranges::find_if(hits, [](const auto& hit) {
        return hit.kind != ScenePickKind::PassThrough;
    });
    const auto* preferred = solid != hits.end() ? &*solid : hits.data();
    if (!choose) return QByteArray::fromStdString(preferred->id);

    QMenu menu(parent);
    menu.setToolTipsVisible(true);
    if (!hits.empty()) menu.addSection(QStringLiteral("Pick Object"));
    for (const auto& hit : hits) {
        auto name = QString::fromStdString(hit.name.empty() ? hit.id : hit.name);
        name.replace(QStringLiteral("&"), QStringLiteral("&&"));
        if (hit.kind == ScenePickKind::PassThrough) name += QStringLiteral("  (see-through)");
        if (hit.kind == ScenePickKind::Marker) name += QStringLiteral("  (marker)");
        auto* entry = menu.addAction(name);
        entry->setData(QByteArray::fromStdString(hit.id));
        entry->setToolTip(QString::fromStdString(hit.id));
        if (&hit == preferred) menu.setDefaultAction(entry);
    }
    QAction* start = nullptr;
    if (play) {
        if (!hits.empty()) menu.addSeparator();
        start = menu.addAction(QString::fromStdString(play->request.label));
        if (!play->request.blockedReason.empty()) {
            start->setEnabled(false);
            start->setToolTip(QString::fromStdString(play->request.blockedReason));
        }
    }
    if (const auto* chosen = menu.exec(global)) {
        if (chosen != start) return chosen->data().toByteArray();
        play->chosen = true;
    }
    return std::nullopt;
}

} // namespace engine::editor::qt
