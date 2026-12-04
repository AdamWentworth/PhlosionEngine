#pragma once

#include <QIcon>
#include <QPainter>
#include <QPixmapCache>
#include <QString>

namespace engine::editor::qt {

enum class WorkspaceIcon { Folder, Scene, Model, Texture, Material, Light, Camera, Effect, Audio, Animation, Skeleton, Marker, Data };

inline WorkspaceIcon workspaceIconKind(const QString& type) {
    const auto name = type.toLower();
    if (name.contains(u"light")) return WorkspaceIcon::Light;
    if (name.contains(u"camera")) return WorkspaceIcon::Camera;
    if (name.contains(u"texture") || name.contains(u"image")) return WorkspaceIcon::Texture;
    if (name.contains(u"material")) return WorkspaceIcon::Material;
    if (name.contains(u"audio") || name.contains(u"sound")) return WorkspaceIcon::Audio;
    if (name.contains(u"effect") || name.contains(u"vfx")) return WorkspaceIcon::Effect;
    if (name.contains(u"skeleton")) return WorkspaceIcon::Skeleton;
    if (name.contains(u"animation")) return WorkspaceIcon::Animation;
    if (name.contains(u"scene") || name.contains(u"world") || name.contains(u"terrain")) return WorkspaceIcon::Scene;
    if (name.contains(u"marker") || name.contains(u"spawn") || name.contains(u"point")) return WorkspaceIcon::Marker;
    if (name.contains(u"prefab") || name.contains(u"mesh") || name.contains(u"model") || name.contains(u"prop")) {
        return WorkspaceIcon::Model;
    }
    return WorkspaceIcon::Data;
}

inline QIcon workspaceIcon(WorkspaceIcon kind, bool muted = false) {
    const auto key = QStringLiteral("PhlosionWorkspaceIcon/%1/%2").arg(static_cast<int>(kind)).arg(muted);
    QPixmap cached;
    if (QPixmapCache::find(key, &cached)) return QIcon(cached);
    QPixmap pixmap(64, 64);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.scale(4.0, 4.0);
    const auto pen = [&](QColor color) {
        if (muted) color.setAlpha(120);
        painter.setPen(QPen(color, 1.2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    };
    switch (kind) {
    case WorkspaceIcon::Folder:
        pen(QColor(233, 183, 100));
        painter.drawPolygon(QPolygonF{{1.5, 13}, {1.5, 4}, {6, 4}, {7.5, 5.5}, {14.5, 5.5}, {14.5, 13}});
        painter.drawLine(QPointF(2, 7.5), QPointF(14, 7.5));
        break;
    case WorkspaceIcon::Model:
        pen(QColor(106, 200, 227));
        painter.drawPolygon(QPolygonF{{8, 1.5}, {14, 5}, {14, 11.5}, {8, 15}, {2, 11.5}, {2, 5}});
        painter.drawPolyline(QPolygonF{{2, 5}, {8, 8.4}, {14, 5}});
        painter.drawLine(QPointF(8, 8.4), QPointF(8, 15));
        break;
    case WorkspaceIcon::Scene:
    case WorkspaceIcon::Texture:
        pen(kind == WorkspaceIcon::Scene ? QColor(111, 213, 182) : QColor(148, 181, 243));
        painter.drawRoundedRect(QRectF(1.5, 2.5, 13, 11), 1, 1);
        painter.drawPolyline(QPolygonF{{2, 11}, {6, 7}, {10, 11}, {12, 9}, {14, 11}});
        painter.drawEllipse(QPointF(11, 6), 1, 1);
        break;
    case WorkspaceIcon::Light:
        pen(QColor(245, 194, 99));
        painter.drawEllipse(QPointF(8, 7), 3, 3);
        painter.drawLine(QPointF(6.5, 12), QPointF(9.5, 12));
        painter.drawLine(QPointF(7, 14), QPointF(9, 14));
        painter.drawLine(QPointF(2, 7), QPointF(3.5, 7));
        painter.drawLine(QPointF(12.5, 7), QPointF(14, 7));
        painter.drawLine(QPointF(8, 1), QPointF(8, 2.5));
        break;
    case WorkspaceIcon::Camera:
        pen(QColor(166, 203, 242));
        painter.drawRoundedRect(QRectF(1.5, 4, 9, 8), 1, 1);
        painter.drawPolyline(QPolygonF{{10.5, 7}, {14.5, 4.5}, {14.5, 11.5}, {10.5, 9}});
        break;
    case WorkspaceIcon::Material:
        pen(QColor(233, 158, 124));
        painter.drawEllipse(QRectF(2, 2, 12, 12));
        painter.drawArc(QRectF(3.5, 5, 9, 6), 195 * 16, 155 * 16);
        break;
    case WorkspaceIcon::Effect:
        pen(QColor(222, 153, 231));
        painter.drawPolygon(QPolygonF{{8, 1.5}, {9.8, 6.2}, {14.5, 8}, {9.8, 9.8}, {8, 14.5},
                                      {6.2, 9.8}, {1.5, 8}, {6.2, 6.2}});
        break;
    case WorkspaceIcon::Audio:
        pen(QColor(141, 215, 174));
        painter.drawPolyline(QPolygonF{{1, 8}, {4, 8}, {6, 4}, {8, 12}, {10.5, 5.5}, {12, 8}, {15, 8}});
        break;
    case WorkspaceIcon::Animation:
        pen(QColor(198, 166, 244));
        painter.drawRoundedRect(QRectF(1.5, 3, 13, 10), 1, 1);
        painter.drawPolygon(QPolygonF{{6.5, 5.5}, {10.5, 8}, {6.5, 10.5}});
        break;
    case WorkspaceIcon::Skeleton:
        pen(QColor(198, 166, 244));
        painter.drawLine(QPointF(8, 4), QPointF(8, 10));
        painter.drawPolyline(QPolygonF{{3, 13}, {8, 10}, {13, 13}});
        painter.drawEllipse(QPointF(8, 2.7), 1.3, 1.3);
        painter.drawEllipse(QPointF(3, 13), 1.1, 1.1);
        painter.drawEllipse(QPointF(13, 13), 1.1, 1.1);
        break;
    case WorkspaceIcon::Marker:
        pen(QColor(233, 183, 100));
        painter.drawEllipse(QRectF(4, 1.5, 8, 8));
        painter.drawEllipse(QPointF(8, 5.5), 1.2, 1.2);
        painter.drawPolyline(QPolygonF{{4.5, 7.5}, {8, 14.5}, {11.5, 7.5}});
        break;
    case WorkspaceIcon::Data:
        pen(QColor(162, 174, 197));
        painter.drawPolygon(QPolygonF{{3.5, 1.5}, {9.5, 1.5}, {13, 5}, {13, 14.5}, {3.5, 14.5}});
        painter.drawPolyline(QPolygonF{{9.5, 1.5}, {9.5, 5}, {13, 5}});
        painter.drawLine(QPointF(6, 8.5), QPointF(10.5, 8.5));
        painter.drawLine(QPointF(6, 11), QPointF(10.5, 11));
        break;
    }
    painter.end();
    QPixmapCache::insert(key, pixmap);
    return QIcon(pixmap);
}

} // namespace engine::editor::qt
