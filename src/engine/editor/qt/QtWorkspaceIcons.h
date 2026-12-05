#pragma once

#include <QIcon>
#include <QPainter>
#include <QPainterPath>
#include <QPixmapCache>
#include <QString>
#include <utility>

namespace engine::editor::qt {

enum class WorkspaceIcon {
    Folder, Scene, Model, Texture, Material, Light, Camera, Effect, Audio, Animation, Skeleton, Marker, Data,
    Actor, Character, PlayerStart, DirectionalLight, PointLight, SpotLight, AreaLight, SkyLight,
    CameraZone, Volume, Trigger, Weather, Door, Vegetation, Sky, Clock,
    World, TreeFolder, TreeFolderOpen, PlayerCharacter, CharacterStart, SkeletalMesh, AnimatedActor,
    SpawnGroup, BattleArea, BattleController, BattleCharacter, BattleMarker, Boundary, MarkerPost,
    Collision, WaterBasin, PostProcess, Exposure, AmbientSound, EnvironmentController,
    Moon, Moonlight, Terrain, Road, Rock, Building, FuelPump, Sign, Window, LightFixture, TriggerSphere,
    Favorite, Recent, ClassCatalog, Media, Shapes, Cube, Sphere, Cylinder, Cone, Plane, Ramp
};

inline WorkspaceIcon primitiveIconKind(QStringView id, WorkspaceIcon fallback) {
    if (id == u"primitive/cube") return WorkspaceIcon::Cube;
    if (id == u"primitive/sphere") return WorkspaceIcon::Sphere;
    if (id == u"primitive/cylinder") return WorkspaceIcon::Cylinder;
    if (id == u"primitive/cone") return WorkspaceIcon::Cone;
    if (id == u"primitive/plane") return WorkspaceIcon::Plane;
    if (id == u"primitive/ramp") return WorkspaceIcon::Ramp;
    return fallback;
}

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

inline WorkspaceIcon outlinerIconKind(const QString& type, QStringView role = {}) {
    constexpr std::pair<QStringView, WorkspaceIcon> roles[]{
        {u"player-character", WorkspaceIcon::PlayerCharacter},
        {u"moon", WorkspaceIcon::Moon},
        {u"moonlight", WorkspaceIcon::Moonlight},
        {u"terrain", WorkspaceIcon::Terrain},
        {u"road", WorkspaceIcon::Road},
        {u"rock", WorkspaceIcon::Rock},
        {u"building", WorkspaceIcon::Building},
        {u"fuel-pump", WorkspaceIcon::FuelPump},
        {u"sign", WorkspaceIcon::Sign},
        {u"window", WorkspaceIcon::Window},
        {u"light-fixture", WorkspaceIcon::LightFixture},
    };
    for (const auto& [name, icon] : roles) {
        if (role == name) return icon;
    }
    const auto name = type.simplified().toLower();
    if (name == u"player start" || name == u"player spawn") return WorkspaceIcon::PlayerStart;
    if (name == u"character start") return WorkspaceIcon::CharacterStart;
    if (name == u"overworld spawns") return WorkspaceIcon::SpawnGroup;
    if (name == u"battle character") return WorkspaceIcon::BattleCharacter;
    if (name == u"battle controller") return WorkspaceIcon::BattleController;
    if (name == u"battle area") return WorkspaceIcon::BattleArea;
    if (name == u"battle marker") return WorkspaceIcon::BattleMarker;
    if (name.contains(u"skeletal")) return WorkspaceIcon::SkeletalMesh;
    if (name == u"animated model") return WorkspaceIcon::AnimatedActor;
    if (name.contains(u"character") || name == u"pawn") return WorkspaceIcon::Character;
    if (name.contains(u"directional light")) return WorkspaceIcon::DirectionalLight;
    if (name.contains(u"point light")) return WorkspaceIcon::PointLight;
    if (name.contains(u"spot light")) return WorkspaceIcon::SpotLight;
    if (name.contains(u"area light") || name.contains(u"rect light")) return WorkspaceIcon::AreaLight;
    if (name.contains(u"sky light")) return WorkspaceIcon::SkyLight;
    if (name == u"sky atmosphere" || name == u"sky") return WorkspaceIcon::Sky;
    if (name == u"day/night controller") return WorkspaceIcon::Clock;
    if (name == u"world environment") return WorkspaceIcon::EnvironmentController;
    if (name == u"exposure settings") return WorkspaceIcon::Exposure;
    if (name.contains(u"weather") || name.contains(u"wind") || name.contains(u"fog")) return WorkspaceIcon::Weather;
    if (name.contains(u"ambient") && (name.contains(u"sound") || name.contains(u"audio"))) return WorkspaceIcon::AmbientSound;
    if (name.contains(u"camera") && (name.contains(u"zone") || name.contains(u"volume"))) return WorkspaceIcon::CameraZone;
    if (name == u"trigger sphere") return WorkspaceIcon::TriggerSphere;
    if (name == u"npc start") return WorkspaceIcon::CharacterStart;
    if (name.contains(u"trigger")) return WorkspaceIcon::Trigger;
    if (name.contains(u"post process") || name.contains(u"postprocess")) return WorkspaceIcon::PostProcess;
    if (name == u"surface volume" || name == u"water volume") return WorkspaceIcon::WaterBasin;
    if (name.contains(u"collision") || name.contains(u"collider")) return WorkspaceIcon::Collision;
    if (name.contains(u"volume")) return WorkspaceIcon::Volume;
    if (name == u"boundary point") return WorkspaceIcon::Boundary;
    if (name == u"marker post") return WorkspaceIcon::MarkerPost;
    if (name.contains(u"fuel pump")) return WorkspaceIcon::FuelPump;
    if (name.contains(u"door")) return WorkspaceIcon::Door;
    if (name.contains(u"vegetation") || name.contains(u"foliage")) return WorkspaceIcon::Vegetation;
    const auto kind = workspaceIconKind(name);
    return kind == WorkspaceIcon::Data ? WorkspaceIcon::Actor : kind;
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
    const auto fill = [&](QColor color, int alpha = 255) {
        color.setAlpha(muted ? alpha * 120 / 255 : alpha);
        painter.setBrush(color);
    };
    switch (kind) {
    case WorkspaceIcon::World:
        pen(QColor(118, 224, 195));
        fill(QColor(66, 170, 154), 65);
        painter.drawEllipse(QRectF(1.8, 1.8, 12.4, 12.4));
        painter.setBrush(Qt::NoBrush);
        painter.drawEllipse(QRectF(5, 1.8, 6, 12.4));
        painter.drawLine(QPointF(2, 8), QPointF(14, 8));
        break;
    case WorkspaceIcon::TreeFolder:
    case WorkspaceIcon::TreeFolderOpen: {
        const QColor color(238, 190, 100);
        pen(color);
        fill(color, kind == WorkspaceIcon::TreeFolderOpen ? 70 : 108);
        painter.drawPolygon(QPolygonF{{1.5, 13}, {1.5, 3.5}, {6.2, 3.5}, {7.7, 5.1}, {13, 5.1}, {13, 13}});
        if (kind == WorkspaceIcon::TreeFolderOpen) {
            fill(color, 158);
            painter.drawPolygon(QPolygonF{{1.5, 13}, {4.1, 7.5}, {15, 7.5}, {12.8, 13}});
        } else {
            painter.drawLine(QPointF(2, 7.3), QPointF(12.5, 7.3));
        }
        break;
    }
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
    case WorkspaceIcon::Actor:
        pen(QColor(171, 187, 201));
        painter.drawPolygon(QPolygonF{{8, 2}, {14, 8}, {8, 14}, {2, 8}});
        painter.drawEllipse(QPointF(8, 8), 1.5, 1.5);
        break;
    case WorkspaceIcon::Character:
    case WorkspaceIcon::PlayerCharacter: {
        const bool player = kind == WorkspaceIcon::PlayerCharacter;
        const QColor color = player ? QColor(113, 224, 231) : QColor(198, 166, 244);
        const qreal x = player ? 6 : 8;
        pen(color);
        fill(color, 148);
        painter.drawEllipse(QPointF(x, 4), 2.15, 2.15);
        fill(color, 92);
        painter.drawRoundedRect(QRectF(x - 4.2, 8, 8.4, 5.7), 2, 2);
        if (player) {
            fill(color, 220);
            painter.drawPolygon(QPolygonF{{11.5, 4.5}, {15, 7}, {11.5, 9.5}});
        }
        break;
    }
    case WorkspaceIcon::PlayerStart:
    case WorkspaceIcon::CharacterStart: {
        const bool player = kind == WorkspaceIcon::PlayerStart;
        const QColor color = player ? QColor(145, 241, 160) : QColor(203, 160, 249);
        pen(color);
        painter.drawLine(QPointF(3, 2), QPointF(3, 13));
        painter.drawEllipse(QRectF(1.5, 12, 4.5, 2.3));
        fill(color, 190);
        if (player) {
            painter.drawPolygon(QPolygonF{{3, 2.5}, {9, 2.5}, {8, 5}, {9, 7}, {3, 7}});
        } else {
            painter.drawEllipse(QPointF(6.5, 4.2), 1.7, 1.7);
        }
        painter.setBrush(Qt::NoBrush);
        painter.drawPolyline(QPolygonF{{6, 10}, {14.5, 10}, {11.3, 7}});
        painter.drawLine(QPointF(14.5, 10), QPointF(11.3, 13));
        break;
    }
    case WorkspaceIcon::DirectionalLight:
        pen(QColor(245, 194, 99));
        painter.drawEllipse(QPointF(8, 8), 3.1, 3.1);
        for (const auto& ray : QPolygonF{{0, 1}, {1, 0}, {0, -1}, {-1, 0}, {.7, .7}, {.7, -.7}, {-.7, .7}, {-.7, -.7}}) {
            painter.drawLine(QPointF(8, 8) + ray * 5, QPointF(8, 8) + ray * 7);
        }
        break;
    case WorkspaceIcon::PointLight:
        pen(QColor(245, 194, 99));
        painter.drawEllipse(QPointF(8, 8), 6, 6);
        painter.drawEllipse(QPointF(8, 8), 2.3, 2.3);
        break;
    case WorkspaceIcon::SpotLight:
        pen(QColor(245, 194, 99));
        painter.drawPolyline(QPolygonF{{2, 10.5}, {2, 5.5}, {6, 5.5}, {14.5, 1.5}, {14.5, 14.5}, {6, 10.5}, {2, 10.5}});
        painter.drawLine(QPointF(6, 5.5), QPointF(6, 10.5));
        break;
    case WorkspaceIcon::AreaLight:
        pen(QColor(245, 194, 99));
        painter.drawRoundedRect(QRectF(2, 3, 12, 5), 1, 1);
        painter.drawLine(QPointF(4, 10.5), QPointF(2, 13.5));
        painter.drawLine(QPointF(8, 10.5), QPointF(8, 14));
        painter.drawLine(QPointF(12, 10.5), QPointF(14, 13.5));
        break;
    case WorkspaceIcon::SkyLight:
        pen(QColor(245, 194, 99));
        painter.drawArc(QRectF(3, 8, 10, 9), 0, 180 * 16);
        painter.drawLine(QPointF(1.5, 12.5), QPointF(14.5, 12.5));
        painter.drawLine(QPointF(8, 2), QPointF(8, 5.5));
        painter.drawLine(QPointF(2.2, 4.2), QPointF(4.5, 6.5));
        painter.drawLine(QPointF(13.8, 4.2), QPointF(11.5, 6.5));
        break;
    case WorkspaceIcon::CameraZone:
        pen(QColor(166, 203, 242));
        painter.drawRoundedRect(QRectF(1.3, 1.3, 13.4, 13.4), 2, 2);
        painter.drawRect(QRectF(3.7, 5.5, 5.2, 5));
        painter.drawPolyline(QPolygonF{{8.9, 7}, {12.3, 5.5}, {12.3, 10.5}, {8.9, 9}});
        break;
    case WorkspaceIcon::Volume:
        pen(QColor(221, 162, 247));
        painter.drawPolyline(QPolygonF{{2, 5}, {6, 1.5}, {14, 1.5}, {14, 10}, {10, 14.5}});
        painter.drawRect(QRectF(2, 5, 8, 9.5));
        painter.drawLine(QPointF(10, 5), QPointF(14, 1.5));
        break;
    case WorkspaceIcon::Favorite:
        pen(QColor(245, 194, 99));
        fill(QColor(245, 194, 99), 65);
        painter.drawPolygon(QPolygonF{{8, 1.25}, {10, 5.5}, {14.75, 6.25}, {11.4, 9.5}, {12.2, 14.25},
            {8, 12}, {3.8, 14.25}, {4.6, 9.5}, {1.25, 6.25}, {6, 5.5}});
        break;
    case WorkspaceIcon::Recent:
        pen(QColor(165, 199, 237));
        painter.drawArc(QRectF(2.4, 2.2, 11.4, 11.4), 120 * 16, -310 * 16);
        painter.drawPolyline(QPolygonF{{1.8, 2}, {1.8, 6.3}, {5.6, 6.3}});
        painter.drawPolyline(QPolygonF{{8.1, 4.6}, {8.1, 8}, {10.5, 9.5}});
        break;
    case WorkspaceIcon::ClassCatalog:
        pen(QColor(165, 199, 237));
        for (int row = 0; row < 3; ++row) {
            const auto y = 3.75 + row * 4.25;
            painter.drawEllipse(QPointF(3, y), 0.65, 0.65);
            painter.drawLine(QPointF(6.25, y), QPointF(13.5, y));
        }
        break;
    case WorkspaceIcon::Media:
        pen(QColor(159, 194, 245));
        painter.drawRoundedRect(QRectF(1.75, 3, 12.5, 10), 1, 1);
        painter.drawPolygon(QPolygonF{{6.25, 5.35}, {10.55, 8}, {6.25, 10.65}});
        break;
    case WorkspaceIcon::Shapes:
        pen(QColor(121, 209, 212));
        painter.drawPolygon(QPolygonF{{8, 1.6}, {14, 5}, {14, 11}, {8, 14.5}, {2, 11}, {2, 5}});
        painter.drawPolyline(QPolygonF{{2, 5}, {8, 8.5}, {14, 5}});
        painter.drawLine(QPointF(8, 8.5), QPointF(8, 14.5));
        break;
    case WorkspaceIcon::Cube:
        pen(QColor(121, 209, 212));
        fill(QColor(121, 209, 212), 78);
        painter.drawPolygon(QPolygonF{{8, 1.6}, {14, 4.9}, {8, 8.2}, {2, 4.9}});
        fill(QColor(121, 209, 212), 26);
        painter.drawPolygon(QPolygonF{{2, 4.9}, {8, 8.2}, {8, 14.5}, {2, 11.2}});
        fill(QColor(121, 209, 212), 48);
        painter.drawPolygon(QPolygonF{{8, 8.2}, {14, 4.9}, {14, 11.2}, {8, 14.5}});
        break;
    case WorkspaceIcon::Sphere:
        pen(QColor(121, 209, 212));
        fill(QColor(121, 209, 212), 42);
        painter.drawEllipse(QRectF(2, 2, 12, 12));
        painter.setBrush(Qt::NoBrush);
        painter.drawEllipse(QRectF(5.15, 2, 5.7, 12));
        painter.drawArc(QRectF(2, 5.1, 12, 5.8), 180 * 16, 180 * 16);
        break;
    case WorkspaceIcon::Cylinder: {
        pen(QColor(121, 209, 212));
        QPainterPath shell;
        shell.moveTo(3, 4.3);
        shell.lineTo(3, 11.8);
        shell.cubicTo(3, 15, 13, 15, 13, 11.8);
        shell.lineTo(13, 4.3);
        fill(QColor(121, 209, 212), 32);
        painter.drawPath(shell);
        fill(QColor(121, 209, 212), 72);
        painter.drawEllipse(QRectF(3, 1.65, 10, 5.3));
        break;
    }
    case WorkspaceIcon::Cone: {
        pen(QColor(121, 209, 212));
        QPainterPath shell;
        shell.moveTo(8, 1.5);
        shell.lineTo(2.7, 11.9);
        shell.cubicTo(1.4, 15, 14.6, 15, 13.3, 11.9);
        shell.closeSubpath();
        fill(QColor(121, 209, 212), 43);
        painter.drawPath(shell);
        painter.setBrush(Qt::NoBrush);
        painter.drawArc(QRectF(2.7, 9.65, 10.6, 4.4), 18 * 16, 144 * 16);
        break;
    }
    case WorkspaceIcon::Ramp:
        pen(QColor(173, 196, 249));
        fill(QColor(173, 196, 249), 70);
        painter.drawPolygon(QPolygonF{{1.5, 11.5}, {8.2, 5}, {13.9, 5}, {13.9, 12.1}, {7.4, 14}, {1.5, 11.5}});
        painter.drawPolyline(QPolygonF{{7.4, 14}, {7.4, 8}, {13.9, 5}});
        break;
    case WorkspaceIcon::Plane:
        pen(QColor(121, 209, 212));
        fill(QColor(121, 209, 212), 54);
        painter.drawPolygon(QPolygonF{{5.2, 4.5}, {14.5, 4.5}, {10.8, 11.5}, {1.5, 11.5}});
        painter.drawLine(QPointF(9.85, 4.5), QPointF(6.15, 11.5));
        painter.drawLine(QPointF(3.35, 8), QPointF(12.65, 8));
        break;
    case WorkspaceIcon::TriggerSphere:
        pen(QColor(221, 162, 247));
        painter.drawEllipse(QRectF(2, 2, 12, 12));
        painter.drawEllipse(QRectF(5, 2, 6, 12));
        painter.drawLine(QPointF(2, 8), QPointF(14, 8));
        break;
    case WorkspaceIcon::Trigger:
        pen(QColor(221, 162, 247));
        painter.drawRoundedRect(QRectF(2, 2, 12, 12), 2, 2);
        painter.drawPolyline(QPolygonF{{8.5, 4}, {6, 8}, {10, 8}, {7.5, 12}});
        break;
    case WorkspaceIcon::Weather:
        pen(QColor(135, 199, 245));
        painter.drawPolyline(QPolygonF{{4.5, 9}, {2, 9}, {1.5, 6.5}, {3, 4.5}, {5, 4.5},
            {6.5, 2.5}, {9.5, 2.5}, {11.5, 5.5}, {13.5, 5.5}, {14.5, 7}, {14, 9}, {10.5, 9}});
        painter.drawLine(QPointF(6, 10.5), QPointF(4.5, 13.5));
        painter.drawLine(QPointF(9.5, 11), QPointF(8, 14));
        break;
    case WorkspaceIcon::Door:
        pen(QColor(233, 183, 100));
        painter.drawPolyline(QPolygonF{{3, 14.5}, {3, 2}, {12.5, 2}, {12.5, 14.5}});
        painter.drawPolygon(QPolygonF{{3, 2}, {10, 4.5}, {10, 14.5}, {3, 13}});
        painter.drawPoint(QPointF(7.5, 8.5));
        break;
    case WorkspaceIcon::Vegetation:
        pen(QColor(131, 215, 156));
        painter.drawPolyline(QPolygonF{{3, 14}, {11.5, 5.5}});
        painter.drawPolygon(QPolygonF{{5.5, 11.5}, {4.5, 7.5}, {8, 3.5}, {14, 2}, {12.5, 8.5}, {9, 11.5}});
        break;
    case WorkspaceIcon::Sky:
        pen(QColor(151, 212, 245));
        painter.drawArc(QRectF(2, 4, 12, 14), 0, 180 * 16);
        painter.drawArc(QRectF(5, 7, 6, 8), 0, 180 * 16);
        painter.drawLine(QPointF(1.5, 12), QPointF(14.5, 12));
        break;
    case WorkspaceIcon::Clock:
        pen(QColor(230, 183, 105));
        painter.drawEllipse(QPointF(8, 8), 6, 6);
        painter.drawPolyline(QPolygonF{{8, 4}, {8, 8}, {11, 9.5}});
        break;
    case WorkspaceIcon::SkeletalMesh:
        pen(QColor(192, 161, 246));
        painter.drawPolyline(QPolygonF{{3.5, 12.5}, {8, 8}, {12.5, 3.5}});
        painter.drawPolyline(QPolygonF{{4, 3}, {8, 8}, {12, 13}});
        fill(QColor(192, 161, 246), 200);
        for (const auto& joint : QPolygonF{{3.5, 12.5}, {12.5, 3.5}, {4, 3}, {12, 13}, {8, 8}}) {
            painter.drawEllipse(joint, 1, 1);
        }
        break;
    case WorkspaceIcon::AnimatedActor:
        pen(QColor(195, 165, 247));
        painter.drawArc(QRectF(2, 2, 12, 12), 19 * 16, 289 * 16);
        painter.drawPolyline(QPolygonF{{13.7, 4.7}, {13.7, 8}, {10.7, 6.4}});
        fill(QColor(195, 165, 247), 185);
        painter.drawPolygon(QPolygonF{{6, 5.4}, {10.3, 8}, {6, 10.6}});
        break;
    case WorkspaceIcon::SpawnGroup:
        pen(QColor(139, 224, 174));
        painter.drawPolyline(QPolygonF{{3, 12.5}, {8, 7.5}, {13, 12.5}});
        painter.drawLine(QPointF(8, 7.5), QPointF(8, 3.5));
        fill(QColor(139, 224, 174), 190);
        for (const auto& marker : QPolygonF{{3, 12.5}, {8, 3}, {13, 12.5}}) {
            painter.drawEllipse(marker, 1.4, 1.4);
        }
        break;
    case WorkspaceIcon::BattleArea:
        pen(QColor(247, 143, 131));
        painter.drawPolyline(QPolygonF{{5.5, 2}, {2, 2}, {2, 5.5}});
        painter.drawPolyline(QPolygonF{{10.5, 2}, {14, 2}, {14, 5.5}});
        painter.drawPolyline(QPolygonF{{14, 10.5}, {14, 14}, {10.5, 14}});
        painter.drawPolyline(QPolygonF{{5.5, 14}, {2, 14}, {2, 10.5}});
        painter.drawLine(QPointF(2, 8), QPointF(14, 8));
        painter.drawEllipse(QPointF(8, 8), 2.3, 2.3);
        break;
    case WorkspaceIcon::BattleController:
        pen(QColor(248, 132, 146));
        fill(QColor(248, 132, 146), 88);
        painter.drawRoundedRect(QRectF(2, 2.5, 12, 11), 1, 1);
        painter.setBrush(Qt::NoBrush);
        painter.drawLine(QPointF(5.5, 3), QPointF(5.5, 13));
        painter.drawLine(QPointF(9.7, 3), QPointF(9.7, 13));
        fill(QColor(248, 132, 146), 220);
        painter.drawEllipse(QPointF(5.5, 6), 1.2, 1.2);
        painter.drawEllipse(QPointF(9.7, 9.5), 1.2, 1.2);
        break;
    case WorkspaceIcon::BattleCharacter:
        pen(QColor(239, 158, 185));
        fill(QColor(239, 158, 185), 82);
        painter.drawPolygon(QPolygonF{{8, 1.8}, {13.8, 4}, {13, 10.5}, {8, 14.4}, {3, 10.5}, {2.2, 4}});
        fill(QColor(239, 158, 185), 180);
        painter.drawEllipse(QPointF(8, 6.3), 1.5, 1.5);
        painter.drawRoundedRect(QRectF(5.5, 9, 5, 2), .8, .8);
        break;
    case WorkspaceIcon::BattleMarker:
        pen(QColor(250, 156, 157));
        painter.drawEllipse(QPointF(8, 8), 4.8, 4.8);
        painter.drawLine(QPointF(8, 1.3), QPointF(8, 4.6));
        painter.drawLine(QPointF(8, 11.4), QPointF(8, 14.7));
        painter.drawLine(QPointF(1.3, 8), QPointF(4.6, 8));
        painter.drawLine(QPointF(11.4, 8), QPointF(14.7, 8));
        fill(QColor(250, 156, 157), 220);
        painter.drawEllipse(QPointF(8, 8), 1.3, 1.3);
        break;
    case WorkspaceIcon::Boundary:
        pen(QColor(234, 181, 109));
        painter.drawPolyline(QPolygonF{{1.8, 12}, {8, 5.8}, {14.2, 12}});
        fill(QColor(234, 181, 109), 180);
        painter.drawPolygon(QPolygonF{{8, 3.1}, {10.7, 5.8}, {8, 8.5}, {5.3, 5.8}});
        break;
    case WorkspaceIcon::MarkerPost:
        pen(QColor(234, 181, 109));
        fill(QColor(234, 181, 109), 100);
        painter.drawRoundedRect(QRectF(6, 1.6, 4, 12), 1, 1);
        painter.drawLine(QPointF(6, 6), QPointF(10, 6));
        painter.drawLine(QPointF(4, 13.8), QPointF(12, 13.8));
        break;
    case WorkspaceIcon::Collision:
        pen(QColor(242, 177, 115));
        fill(QColor(242, 177, 115), 72);
        painter.drawRoundedRect(QRectF(2, 2, 12, 12), 1.4, 1.4);
        painter.drawLine(QPointF(3, 7), QPointF(7, 3));
        painter.drawLine(QPointF(3, 12), QPointF(12, 3));
        painter.drawLine(QPointF(8.5, 13), QPointF(13, 8.5));
        break;
    case WorkspaceIcon::WaterBasin:
        pen(QColor(104, 209, 244));
        fill(QColor(104, 209, 244), 78);
        painter.drawPolygon(QPolygonF{{1.8, 7}, {14.2, 7}, {11.5, 13}, {4.5, 13}});
        painter.drawPolyline(QPolygonF{{2, 6}, {4, 4.8}, {6, 6}, {8, 4.8}, {10, 6}, {12, 4.8}, {14, 6}});
        break;
    case WorkspaceIcon::PostProcess:
        pen(QColor(201, 167, 239));
        painter.drawRoundedRect(QRectF(1.7, 2, 12.6, 12), 1, 1);
        painter.drawPolyline(QPolygonF{{4.4, 10.7}, {6.4, 8.2}, {9, 8.2}, {11.6, 5.2}});
        break;
    case WorkspaceIcon::Exposure:
        pen(QColor(230, 190, 244));
        painter.drawEllipse(QPointF(8, 8), 6, 6);
        fill(QColor(230, 190, 244), 113);
        painter.drawPolygon(QPolygonF{{8, 4.8}, {10.8, 6.4}, {10.8, 9.6}, {8, 11.2}, {5.2, 9.6}, {5.2, 6.4}});
        painter.drawLine(QPointF(1.9, 8), QPointF(5.2, 8));
        painter.drawLine(QPointF(10.8, 8), QPointF(14.1, 8));
        break;
    case WorkspaceIcon::AmbientSound:
        pen(QColor(139, 224, 192));
        fill(QColor(139, 224, 192), 120);
        painter.drawPolygon(QPolygonF{{1.6, 6.2}, {4.6, 6.2}, {8, 3.5}, {8, 12.5}, {4.6, 9.8}, {1.6, 9.8}});
        painter.setBrush(Qt::NoBrush);
        painter.drawArc(QRectF(7, 5.3, 5, 5.4), -64 * 16, 128 * 16);
        painter.drawArc(QRectF(6, 2.8, 8.6, 10.4), -55 * 16, 110 * 16);
        break;
    case WorkspaceIcon::EnvironmentController:
        pen(QColor(122, 207, 235));
        painter.drawEllipse(QPointF(8, 8), 6, 6);
        painter.drawArc(QRectF(5, 2, 6, 12), 90 * 16, 180 * 16);
        painter.drawLine(QPointF(2.5, 6), QPointF(13.5, 6));
        painter.drawLine(QPointF(3, 10), QPointF(12.8, 10));
        fill(QColor(122, 207, 235), 212);
        painter.drawEllipse(QPointF(10, 6), 1.35, 1.35);
        painter.drawEllipse(QPointF(6, 10), 1.35, 1.35);
        break;
    case WorkspaceIcon::Moon:
    case WorkspaceIcon::Moonlight: {
        const bool light = kind == WorkspaceIcon::Moonlight;
        const QColor color(172, 190, 246);
        pen(color);
        fill(color, 165);
        QPainterPath crescent;
        crescent.moveTo(11.8, 2.6);
        crescent.cubicTo(3.5, .5, .8, 9.9, 6.5, 12.3);
        crescent.cubicTo(8.5, 13.2, 10.8, 12.2, 12.2, 10.5);
        crescent.cubicTo(6.5, 11.4, 6.2, 4.7, 11.8, 2.6);
        painter.drawPath(crescent);
        if (light) {
            painter.drawLine(QPointF(10, 12.1), QPointF(11.2, 14.8));
            painter.drawLine(QPointF(12.5, 10.1), QPointF(15, 12.2));
            painter.drawLine(QPointF(12.8, 7), QPointF(15, 7));
        }
        break;
    }
    case WorkspaceIcon::Terrain:
        pen(QColor(220, 186, 130));
        fill(QColor(220, 186, 130), 96);
        painter.drawPolygon(QPolygonF{{1.5, 9}, {7, 6}, {14.6, 9.2}, {9, 12.2}});
        painter.setBrush(Qt::NoBrush);
        painter.drawPolyline(QPolygonF{{1.5, 9}, {1.5, 11.5}, {9, 14.2}, {14.6, 11.4}, {14.6, 9.2}});
        painter.drawPolyline(QPolygonF{{3.3, 9.7}, {7, 8.4}, {11.6, 10}});
        break;
    case WorkspaceIcon::Road:
        pen(QColor(152, 187, 227));
        fill(QColor(152, 187, 227), 85);
        painter.drawPolygon(QPolygonF{{1.6, 14}, {5.6, 2}, {10.4, 2}, {14.4, 14}});
        painter.drawLine(QPointF(8, 4), QPointF(8, 6));
        painter.drawLine(QPointF(8, 8), QPointF(8, 10));
        painter.drawLine(QPointF(8, 12), QPointF(8, 13.8));
        break;
    case WorkspaceIcon::Rock:
        pen(QColor(210, 174, 138));
        fill(QColor(210, 174, 138), 125);
        painter.drawPolygon(QPolygonF{{1.5, 10}, {4.2, 5.2}, {8.7, 3}, {13, 6.3}, {14.5, 10.6}, {11, 13}, {4.7, 13}});
        painter.setBrush(Qt::NoBrush);
        painter.drawPolyline(QPolygonF{{4.2, 5.2}, {7, 8.8}, {13, 6.3}});
        painter.drawLine(QPointF(7, 8.8), QPointF(5.7, 12.5));
        break;
    case WorkspaceIcon::Building:
        pen(QColor(230, 190, 145));
        fill(QColor(230, 190, 145), 83);
        painter.drawRect(QRectF(3, 6, 10, 7.8));
        painter.drawPolygon(QPolygonF{{1.5, 6}, {8, 2}, {14.5, 6}});
        painter.setBrush(Qt::NoBrush);
        painter.drawPolyline(QPolygonF{{6.5, 13.7}, {6.5, 9.1}, {9.7, 9.1}, {9.7, 13.7}});
        break;
    case WorkspaceIcon::FuelPump:
        pen(QColor(134, 207, 239));
        fill(QColor(134, 207, 239), 82);
        painter.drawRoundedRect(QRectF(2.2, 2.3, 7.6, 11.5), 1, 1);
        painter.setBrush(Qt::NoBrush);
        painter.drawRect(QRectF(4, 4.1, 4, 2.8));
        painter.drawPolyline(QPolygonF{{9.8, 10.5}, {11.5, 12}, {13.6, 11}, {13.6, 6.3}, {12, 4.8}});
        painter.drawLine(QPointF(1.3, 14.4), QPointF(10.7, 14.4));
        break;
    case WorkspaceIcon::Sign:
        pen(QColor(254, 165, 185));
        fill(QColor(254, 165, 185), 72);
        painter.drawRoundedRect(QRectF(1.5, 3.5, 13, 7.5), 1.4, 1.4);
        painter.drawLine(QPointF(5, 7.2), QPointF(11, 7.2));
        painter.drawLine(QPointF(8, 11), QPointF(8, 14.5));
        break;
    case WorkspaceIcon::Window:
        pen(QColor(140, 210, 239));
        fill(QColor(140, 210, 239), 96);
        painter.drawRoundedRect(QRectF(2, 2.2, 12, 11.6), 1, 1);
        painter.drawLine(QPointF(8, 2.5), QPointF(8, 13.5));
        painter.drawLine(QPointF(2.4, 7.9), QPointF(13.6, 7.9));
        break;
    case WorkspaceIcon::LightFixture:
        pen(QColor(241, 195, 119));
        fill(QColor(241, 195, 119), 88);
        painter.drawPolygon(QPolygonF{{4, 3.8}, {12, 3.8}, {14, 9}, {2, 9}});
        painter.drawLine(QPointF(8, 1.5), QPointF(8, 3.8));
        painter.drawArc(QRectF(6, 8, 4, 4), 180 * 16, 180 * 16);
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
