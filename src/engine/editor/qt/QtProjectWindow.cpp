#include "QtProjectWindow.h"
#include "QtPlaceActors.h"

#include "engine/editor/ProjectDescriptor.h"

#include <QCloseEvent>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QDockWidget>
#include <QEventLoop>
#include <QFileDialog>
#include <QFileInfo>
#include <QFontMetrics>
#include <QIcon>
#include <QKeyEvent>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenuBar>
#include <QMessageBox>
#include <QPainter>
#include <QPixmap>
#include <QPointer>
#include <QProcess>
#include <QProcessEnvironment>
#include <QProgressDialog>
#include <QPushButton>
#include <QSet>
#include <QSettings>
#include <QStatusBar>
#include <QStyle>
#include <QStyledItemDelegate>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace engine::editor::qt {
namespace {

struct ProjectEntry {
    QString path;
    QString name;
    qint64 lastOpened = 0;
};

QString canonicalProjectPath(const QString& path) {
    const QFileInfo file(path);
    const auto canonical = file.canonicalFilePath();
    return canonical.isEmpty() ? file.absoluteFilePath() : canonical;
}

QString workspaceSettingsPath(const QString& directory) {
    return QDir(directory).filePath(QStringLiteral("workspace.ini"));
}

QString settingsDigest(const QString& value) {
    const auto hash = QCryptographicHash::hash(value.toUtf8(), QCryptographicHash::Sha256);
    return QString::fromLatin1(hash.toHex());
}

QString projectKey(const QString& path) {
#ifdef _WIN32
    const auto key = path.toCaseFolded();
#else
    const auto& key = path;
#endif
    return QStringLiteral("projects/") + settingsDigest(key);
}

QString sceneCameraKey(const QString& scene) {
    return QStringLiteral("sceneCamera/") + settingsDigest(scene);
}

QString sceneBookmarksGroup(const QString& project, const QString& scene) {
    return project + QStringLiteral("/sceneBookmarks/") + settingsDigest(scene);
}

QString sceneSelectionSetsGroup(const QString& project, const QString& scene) {
    return project + QStringLiteral("/sceneSelectionSets/") + settingsDigest(scene);
}

void canonicalizeObjectIds(QList<QByteArray>& ids) {
    ids.removeAll(QByteArray{});
    std::ranges::sort(ids);
    const auto duplicates = std::ranges::unique(ids);
    ids.erase(duplicates.begin(), duplicates.end());
}

QVariantList cameraCoordinates(const EditorSceneCameraPose& pose) {
    return {pose.position[0], pose.position[1], pose.position[2], pose.target[0], pose.target[1], pose.target[2]};
}

std::optional<EditorSceneCameraPose> readCameraCoordinates(const QVariantList& coordinates) {
    if (coordinates.size() != 6) {
        return std::nullopt;
    }
    EditorSceneCameraPose pose;
    for (qsizetype axis = 0; axis < 3; ++axis) {
        bool positionValid = false;
        bool targetValid = false;
        pose.position[axis] = coordinates[axis].toFloat(&positionValid);
        pose.target[axis] = coordinates[axis + 3].toFloat(&targetValid);
        if (!positionValid || !targetValid || !std::isfinite(pose.position[axis]) || !std::isfinite(pose.target[axis])) {
            return std::nullopt;
        }
    }
    return pose;
}

std::vector<ProjectEntry> recentProjects(const QString& directory) {
    QSettings settings(workspaceSettingsPath(directory), QSettings::IniFormat);
    settings.beginGroup(QStringLiteral("projects"));
    std::vector<ProjectEntry> recent;
    for (const auto& project : settings.childGroups()) {
        settings.beginGroup(project);
        const auto path = settings.value(QStringLiteral("descriptor")).toString();
        if (QFileInfo(path).isFile()) {
            recent.push_back({canonicalProjectPath(path),
                settings.value(QStringLiteral("name"), QFileInfo(path).fileName()).toString(),
                settings.value(QStringLiteral("lastOpened")).toLongLong()});
        }
        settings.endGroup();
    }
    std::sort(recent.begin(), recent.end(), [](const ProjectEntry& left, const ProjectEntry& right) {
        return left.lastOpened != right.lastOpened ? left.lastOpened > right.lastOpened : left.path < right.path;
    });
    return recent;
}

std::vector<ProjectEntry> availableProjects(const ProjectBrowserPaths& paths, const QString& currentDescriptor) {
    QSet<QString> seen;
    const auto sampleKey = paths.sampleDescriptor.isEmpty() ? QString{}
        : projectKey(canonicalProjectPath(paths.sampleDescriptor));
    if (!sampleKey.isEmpty()) {
        seen.insert(sampleKey);
    }
    if (!currentDescriptor.isEmpty()) {
        seen.insert(projectKey(canonicalProjectPath(currentDescriptor)));
    }
    std::vector<ProjectEntry> projects;
    for (auto& entry : recentProjects(paths.stateDirectory)) {
        const auto key = projectKey(entry.path);
        if (!seen.contains(key)) {
            seen.insert(key);
            projects.push_back(std::move(entry));
        }
    }
    const auto addDescriptor = [&](const QString& path) {
        if (!QFileInfo(path).isFile()) {
            return;
        }
        const auto canonical = canonicalProjectPath(path);
        const auto key = projectKey(canonical);
        ProjectDescriptor descriptor;
        if (!seen.contains(key) && loadProjectDescriptor(QFileInfo(canonical).filesystemFilePath(), descriptor)) {
            seen.insert(key);
            projects.push_back({canonical, QString::fromStdString(descriptor.displayName)});
        }
    };
    if (!paths.projectsDirectory.isEmpty()) {
        const QDir root(paths.projectsDirectory);
        const auto descriptorName = QStringLiteral("phlosion.project.json");
        addDescriptor(root.filePath(descriptorName));
        for (const auto& child : root.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name | QDir::IgnoreCase)) {
            addDescriptor(QDir(child.absoluteFilePath()).filePath(descriptorName));
        }
    }
    if (projects.empty() && currentDescriptor.isEmpty() && !sampleKey.isEmpty()) {
        seen.remove(sampleKey);
        addDescriptor(paths.sampleDescriptor);
    }
    return projects;
}

class ProjectCardDelegate final : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex&) const override {
        return {0, std::max(62, 2 * option.fontMetrics.height() + 20)};
    }

    void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override {
        const bool selected = option.state.testFlag(QStyle::State_Selected);
        const bool hovered = option.state.testFlag(QStyle::State_MouseOver);
        const auto orange = QColor(QStringLiteral("#ff5a00"));
        const auto card = option.rect.adjusted(0, 0, -1, -1);
        painter->save();
        painter->setClipRect(option.rect);
        painter->setPen(selected ? orange : QColor(QStringLiteral("#284059")));
        painter->setBrush(QColor(selected || hovered ? QStringLiteral("#14273a") : QStringLiteral("#0b1826")));
        painter->drawRect(card);
        if (selected) {
            painter->fillRect(QRect(card.left() + 1, card.top() + 1, 4, card.height() - 1), orange);
        }

        auto titleFont = option.font;
        titleFont.setPointSizeF(std::max(10.0, titleFont.pointSizeF() + 2.0));
        titleFont.setWeight(QFont::DemiBold);
        const QFontMetrics titleMetrics(titleFont);
        const QFontMetrics detailMetrics(option.font);
        const auto baseline = card.center().y() - (titleMetrics.height() + detailMetrics.height() + 3) / 2;
        const auto left = card.left() + 18;
        const auto textWidth = std::max(0, card.width() - 36);
        painter->setFont(titleFont);
        painter->setPen(QColor(QStringLiteral("#f7efd9")));
        painter->drawText(left, baseline + titleMetrics.ascent(),
            titleMetrics.elidedText(index.data().toString(), Qt::ElideRight, textWidth));
        painter->setFont(option.font);
        painter->setPen(QColor(QStringLiteral("#a5b7c6")));
        painter->drawText(left, baseline + titleMetrics.height() + 3 + detailMetrics.ascent(),
            detailMetrics.elidedText(index.data(Qt::AccessibleDescriptionRole).toString(), Qt::ElideMiddle, textWidth));
        painter->restore();
    }
};

QString commandLabel(const QString& menuText) {
    QString label;
    for (qsizetype index = 0; index < menuText.size(); ++index) {
        const auto character = menuText[index];
        if (character != u'&') {
            label.append(character);
        } else if (index + 1 < menuText.size() && menuText[index + 1] == u'&') {
            label.append(character);
            ++index;
        }
    }
    return label;
}

struct WorkspaceCommand {
    QPointer<QAction> action;
    QString path;
    QString shortcut;
};

void collectWorkspaceCommands(const QList<QAction*>& actions, const QString& menuPath,
                              const QAction* palette, std::vector<WorkspaceCommand>& commands) {
    for (auto* action : actions) {
        if (action == palette || !action->isEnabled() || !action->isVisible() || action->isSeparator()) {
            continue;
        }
        const auto label = commandLabel(action->text());
        if (label.isEmpty()) {
            continue;
        }
        const auto path = menuPath.isEmpty() ? label : menuPath + QStringLiteral(" › ") + label;
        if (const auto* menu = action->menu()) {
            collectWorkspaceCommands(menu->actions(), path, palette, commands);
        } else {
            commands.push_back({action, path, action->shortcut().toString(QKeySequence::NativeText)});
        }
    }
}

class CommandSearch final : public QLineEdit {
public:
    CommandSearch(QListWidget& results, QWidget& parent) : QLineEdit(&parent), results_(results) {}

protected:
    void keyPressEvent(QKeyEvent* event) override {
        if (event->modifiers() == Qt::NoModifier && results_.count() > 0 &&
            (event->key() == Qt::Key_Up || event->key() == Qt::Key_Down)) {
            const int step = event->key() == Qt::Key_Up ? -1 : 1;
            results_.setCurrentRow(std::clamp(results_.currentRow() + step, 0, results_.count() - 1));
            event->accept();
            return;
        }
        QLineEdit::keyPressEvent(event);
    }

private:
    QListWidget& results_;
};

void findWorkspaceCommand(ProjectWindow& window, const QAction& palette) {
    std::vector<WorkspaceCommand> commands;
    collectWorkspaceCommands(window.menuBar()->actions(), {}, &palette, commands);
    QDialog dialog(&window);
    dialog.setWindowTitle(QStringLiteral("Find Command"));
    dialog.resize(580, 390);
    QVBoxLayout layout(&dialog);
    auto* results = new QListWidget(&dialog);
    results->setAccessibleName(QStringLiteral("Available commands"));
    results->setUniformItemSizes(true);
    auto* search = new CommandSearch(*results, dialog);
    search->setAccessibleName(QStringLiteral("Search commands"));
    search->setPlaceholderText(QStringLiteral("Search commands"));
    search->setClearButtonEnabled(true);
    auto* empty = new QLabel(QStringLiteral("No matching commands."), &dialog);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    auto* run = buttons->button(QDialogButtonBox::Ok);
    run->setText(QStringLiteral("Run"));
    layout.addWidget(search);
    layout.addWidget(results, 1);
    layout.addWidget(empty);
    layout.addWidget(buttons);
    const auto filter = [&](const QString& query) {
        const auto words = query.simplified().split(u' ', Qt::SkipEmptyParts);
        results->clear();
        for (std::size_t index = 0; index < commands.size(); ++index) {
            const auto& command = commands[index];
            const auto text = command.path + u' ' + command.shortcut;
            if (!std::ranges::all_of(words, [&](const auto& word) { return text.contains(word, Qt::CaseInsensitive); })) {
                continue;
            }
            auto* item = new QListWidgetItem(command.path, results);
            item->setData(Qt::UserRole, static_cast<qulonglong>(index));
            item->setToolTip(command.shortcut);
        }
        results->setCurrentRow(results->count() > 0 ? 0 : -1);
        empty->setVisible(results->count() == 0);
        run->setEnabled(results->count() > 0);
    };
    const auto accept = [&] {
        if (results->currentItem()) {
            dialog.accept();
        }
    };
    QObject::connect(search, &QLineEdit::textChanged, &dialog, filter);
    QObject::connect(search, &QLineEdit::returnPressed, &dialog, accept);
    QObject::connect(results, &QListWidget::itemActivated, &dialog, accept);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    filter({});
    search->setFocus();
    if (dialog.exec() == QDialog::Accepted) {
        const auto index = results->currentItem()->data(Qt::UserRole).toULongLong();
        const auto& selected = commands.at(static_cast<std::size_t>(index)).action;
        if (selected && selected->isEnabled() && selected->isVisible()) {
            selected->trigger();
        }
    }
}

} // namespace

ProjectWindow::ProjectWindow(QString descriptor, QString projectName, ProjectBrowserPaths browserPaths, bool rememberWorkspace)
    : descriptor_(canonicalProjectPath(descriptor)), projectName_(std::move(projectName)),
      browserPaths_(std::move(browserPaths)), settingsPath_(workspaceSettingsPath(browserPaths_.stateDirectory)),
      projectKey_(projectKey(descriptor_)), rememberWorkspace_(rememberWorkspace) {
    auto* file = menuBar()->addMenu(QStringLiteral("&File"));
    auto* open = file->addAction(QStringLiteral("&Open Project…"));
    open->setShortcuts(QKeySequence::Open);
    connect(open, &QAction::triggered, this, &ProjectWindow::openProjectDialog);
    recentProjects_ = file->addMenu(QStringLiteral("Open &Recent"));
    recentProjects_->setToolTipsVisible(true);
    connect(recentProjects_, &QMenu::aboutToShow, this, &ProjectWindow::populateRecentProjects);
    reloadScene_ = file->addAction(QStringLiteral("&Reload Scene"));
    file->addSeparator();
    auto* closeProject = file->addAction(QStringLiteral("Close &Project"));
    closeProject->setObjectName(QStringLiteral("CloseProjectAction"));
    closeProject->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+W")));
    connect(closeProject, &QAction::triggered, this, [this] {
        returnToProjectBrowser_ = true;
        if (!close()) {
            returnToProjectBrowser_ = false;
        }
    });
    auto* close = file->addAction(QStringLiteral("&Close Window"));
    close->setShortcuts(QKeySequence::Close);
    connect(close, &QAction::triggered, this, &QWidget::close);
}

QAction& ProjectWindow::addResetDockLayoutAction(QMenu& view) {
    view.addSeparator();
    auto* reset = view.addAction(QStringLiteral("Reset &Dock Layout"));
    connect(reset, &QAction::triggered, this, [this, initialLayout = saveState(1)] {
        restoreState(initialLayout, 1);
    });
    return *reset;
}

QAction& ProjectWindow::addFocusAction(QMenu& menu, const QString& label, const QKeySequence& shortcut,
                                       QWidget& target, QDockWidget* dock) {
    auto* action = menu.addAction(label);
    action->setShortcut(shortcut);
    action->setAutoRepeat(false);
    connect(action, &QAction::triggered, &target, [&target, dock] {
        if (dock) {
            dock->show();
            dock->raise();
            if (dock->isFloating()) {
                dock->activateWindow();
            }
        }
        target.setFocus(Qt::ShortcutFocusReason);
    });
    workspaceShortcuts_.push_back(action);
    return *action;
}

QAction& ProjectWindow::addCommandPaletteAction(QMenu& view) {
    auto* action = view.addAction(QStringLiteral("Find &Command…"));
    action->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+P")));
    action->setAutoRepeat(false);
    connect(action, &QAction::triggered, this, [this, action] { findWorkspaceCommand(*this, *action); });
    workspaceShortcuts_.push_back(action);
    return *action;
}

bool ProjectWindow::triggerWorkspaceShortcut(const QKeyEvent& event) {
    const QKeySequence key(event.keyCombination());
    const auto match = std::ranges::find_if(workspaceShortcuts_, [&](const auto* action) {
        return action->isEnabled() && action->shortcut() == key;
    });
    if (match == workspaceShortcuts_.end()) {
        return false;
    }
    if (!event.isAutoRepeat()) {
        (*match)->trigger();
    }
    return true;
}

void ProjectWindow::addContentDrawer(QMenu& view, QDockWidget& dock) {
    auto* action = view.addAction(QStringLiteral("Content Drawer"));
    action->setShortcut(QKeySequence(QStringLiteral("Ctrl+Space")));
    action->setAutoRepeat(false);
    action->setCheckable(true);
    action->setChecked(!dock.isHidden());
    connect(&dock, &QDockWidget::visibilityChanged, action, &QAction::setChecked);
    connect(action, &QAction::triggered, &dock, [&dock](bool visible) {
        dock.setVisible(visible);
        if (visible) {
            dock.raise();
            if (dock.isFloating()) dock.activateWindow();
            dock.widget()->setFocus(Qt::ShortcutFocusReason);
        }
    });
    auto* button = new QToolButton(statusBar());
    button->setObjectName(QStringLiteral("ContentDrawer"));
    button->setDefaultAction(action);
    statusBar()->insertPermanentWidget(0, button);
    workspaceShortcuts_.push_back(action);
}

void ProjectWindow::restoreWorkspace() {
    if (!rememberWorkspace_) {
        return;
    }
    QSettings settings(settingsPath_, QSettings::IniFormat);
    settings.beginGroup(projectKey_);
    const auto geometry = settings.value(QStringLiteral("geometry")).toByteArray();
    const auto layout = settings.value(QStringLiteral("layout")).toByteArray();
    if (!geometry.isEmpty()) {
        restoreGeometry(geometry);
    }
    if (!layout.isEmpty()) {
        restoreState(layout, 1);
    }
}

void ProjectWindow::recordProjectOpened() {
    if (!rememberWorkspace_) {
        return;
    }
    projectOpened_ = true;
    QSettings settings(settingsPath_, QSettings::IniFormat);
    settings.beginGroup(projectKey_);
    settings.setValue(QStringLiteral("descriptor"), descriptor_);
    settings.setValue(QStringLiteral("name"), projectName_);
    settings.setValue(QStringLiteral("lastOpened"), QDateTime::currentMSecsSinceEpoch());
    settings.sync();
}

void ProjectWindow::recordScenePresented(const QString& scene) {
    if (!projectOpened_ || scene.isEmpty()) {
        return;
    }
    QSettings settings(settingsPath_, QSettings::IniFormat);
    settings.beginGroup(projectKey_);
    settings.setValue(QStringLiteral("activeScene"), scene);
    settings.sync();
}

std::optional<EditorSceneCameraPose> ProjectWindow::sceneCamera(const QString& scene) const {
    if (!rememberWorkspace_ || scene.isEmpty()) {
        return std::nullopt;
    }
    QSettings settings(settingsPath_, QSettings::IniFormat);
    settings.beginGroup(projectKey_);
    return readCameraCoordinates(settings.value(sceneCameraKey(scene)).toList());
}

void ProjectWindow::saveSceneCamera(const QString& scene, const EditorSceneCameraPose& pose) {
    if (!projectOpened_ || scene.isEmpty()) {
        return;
    }
    QSettings settings(settingsPath_, QSettings::IniFormat);
    settings.beginGroup(projectKey_);
    settings.setValue(sceneCameraKey(scene), cameraCoordinates(pose));
    settings.sync();
}

std::vector<SceneCameraBookmark> ProjectWindow::sceneCameraBookmarks(const QString& scene) const {
    if (!rememberWorkspace_ || scene.isEmpty()) {
        return {};
    }
    QSettings settings(settingsPath_, QSettings::IniFormat);
    settings.beginGroup(sceneBookmarksGroup(projectKey_, scene));
    std::vector<SceneCameraBookmark> bookmarks;
    for (const auto& key : settings.childGroups()) {
        settings.beginGroup(key);
        const auto name = settings.value(QStringLiteral("name")).toString().trimmed();
        const auto pose = readCameraCoordinates(settings.value(QStringLiteral("pose")).toList());
        if (!name.isEmpty() && pose && pose->position != pose->target) {
            bookmarks.push_back({name, *pose});
        }
        settings.endGroup();
    }
    std::ranges::sort(bookmarks, [](const auto& left, const auto& right) {
        return QString::localeAwareCompare(left.name, right.name) < 0;
    });
    return bookmarks;
}

bool ProjectWindow::saveSceneCameraBookmark(const QString& scene, const QString& name, const EditorSceneCameraPose& pose) {
    const auto label = name.trimmed();
    if (!projectOpened_ || scene.isEmpty() || label.isEmpty() || pose.position == pose.target) {
        return false;
    }
    const auto coordinates = cameraCoordinates(pose);
    if (!readCameraCoordinates(coordinates)) {
        return false;
    }
    QSettings settings(settingsPath_, QSettings::IniFormat);
    settings.beginGroup(sceneBookmarksGroup(projectKey_, scene));
    settings.beginGroup(settingsDigest(label.toCaseFolded()));
    settings.setValue(QStringLiteral("name"), label);
    settings.setValue(QStringLiteral("pose"), coordinates);
    settings.sync();
    return settings.status() == QSettings::NoError;
}

bool ProjectWindow::removeSceneCameraBookmark(const QString& scene, const QString& name) {
    const auto label = name.trimmed();
    if (!projectOpened_ || scene.isEmpty() || label.isEmpty()) {
        return false;
    }
    QSettings settings(settingsPath_, QSettings::IniFormat);
    settings.beginGroup(sceneBookmarksGroup(projectKey_, scene));
    const auto key = settingsDigest(label.toCaseFolded());
    if (!settings.contains(key + QStringLiteral("/name"))) {
        return false;
    }
    settings.remove(key);
    settings.sync();
    return settings.status() == QSettings::NoError;
}

std::vector<SceneSelectionSet> ProjectWindow::sceneSelectionSets(const QString& scene) const {
    if (!rememberWorkspace_ || scene.isEmpty()) {
        return {};
    }
    QSettings settings(settingsPath_, QSettings::IniFormat);
    settings.beginGroup(sceneSelectionSetsGroup(projectKey_, scene));
    std::vector<SceneSelectionSet> sets;
    for (const auto& key : settings.childGroups()) {
        settings.beginGroup(key);
        auto name = settings.value(QStringLiteral("name")).toString().trimmed();
        const auto values = settings.value(QStringLiteral("objectIds")).toList();
        settings.endGroup();
        QList<QByteArray> ids;
        ids.reserve(values.size());
        for (const auto& value : values) {
            ids.push_back(value.toByteArray());
        }
        canonicalizeObjectIds(ids);
        if (!name.isEmpty() && !ids.isEmpty()) {
            sets.push_back({std::move(name), std::move(ids)});
        }
    }
    std::ranges::sort(sets, [](const auto& left, const auto& right) {
        return QString::localeAwareCompare(left.name, right.name) < 0;
    });
    return sets;
}

bool ProjectWindow::saveSceneSelectionSet(const QString& scene, const QString& name, QList<QByteArray> objectIds) {
    const auto label = name.trimmed();
    canonicalizeObjectIds(objectIds);
    if (!projectOpened_ || scene.isEmpty() || label.isEmpty() || objectIds.isEmpty()) {
        return false;
    }
    QVariantList ids;
    ids.reserve(objectIds.size());
    for (const auto& id : objectIds) {
        ids.emplace_back(id);
    }
    QSettings settings(settingsPath_, QSettings::IniFormat);
    settings.beginGroup(sceneSelectionSetsGroup(projectKey_, scene));
    settings.beginGroup(settingsDigest(label.toCaseFolded()));
    settings.setValue(QStringLiteral("name"), label);
    settings.setValue(QStringLiteral("objectIds"), ids);
    settings.sync();
    return settings.status() == QSettings::NoError;
}

bool ProjectWindow::removeSceneSelectionSet(const QString& scene, const QString& name) {
    const auto label = name.trimmed();
    if (!projectOpened_ || scene.isEmpty() || label.isEmpty()) {
        return false;
    }
    QSettings settings(settingsPath_, QSettings::IniFormat);
    settings.beginGroup(sceneSelectionSetsGroup(projectKey_, scene));
    const auto key = settingsDigest(label.toCaseFolded());
    if (!settings.contains(key + QStringLiteral("/name"))) {
        return false;
    }
    settings.remove(key);
    settings.sync();
    return settings.status() == QSettings::NoError;
}

PlaceActorHistory ProjectWindow::placeActorHistory() const {
    if (!rememberWorkspace_) return {};
    QSettings settings(settingsPath_, QSettings::IniFormat);
    settings.beginGroup(projectKey_ + QStringLiteral("/placeActors"));
    return {settings.value(QStringLiteral("favorites")).toStringList(),
            settings.value(QStringLiteral("recent")).toStringList()};
}

void ProjectWindow::savePlaceActorHistory(const PlaceActorHistory& history) {
    if (!rememberWorkspace_) return;
    QSettings settings(settingsPath_, QSettings::IniFormat);
    settings.beginGroup(projectKey_ + QStringLiteral("/placeActors"));
    settings.setValue(QStringLiteral("favorites"), history.favorites);
    settings.setValue(QStringLiteral("recent"), history.recent);
}

QStringList ProjectWindow::favoriteAssets() const {
    if (!rememberWorkspace_) {
        return {};
    }
    QSettings settings(settingsPath_, QSettings::IniFormat);
    settings.beginGroup(projectKey_);
    return settings.value(QStringLiteral("favoriteAssets")).toStringList();
}

bool ProjectWindow::setAssetFavorite(const QString& id, bool favorite) {
    if (!projectOpened_ || id.isEmpty()) {
        return false;
    }
    QSettings settings(settingsPath_, QSettings::IniFormat);
    settings.beginGroup(projectKey_);
    auto ids = settings.value(QStringLiteral("favoriteAssets")).toStringList();
    ids.removeAll(id);
    if (favorite) {
        ids.push_back(id);
    }
    settings.setValue(QStringLiteral("favoriteAssets"), ids);
    settings.sync();
    return settings.status() == QSettings::NoError;
}

ContentBrowserLayout ProjectWindow::contentBrowserLayout() const {
    if (!rememberWorkspace_) return {};
    QSettings settings(settingsPath_, QSettings::IniFormat);
    settings.beginGroup(projectKey_ + QStringLiteral("/contentBrowser"));
    return {
        .listView = settings.value(QStringLiteral("listView"), false).toBool(),
        .tileSize = settings.value(QStringLiteral("tileSize"), 136).toInt(),
        .mountedFolders = settings.value(QStringLiteral("mountedFolders"), false).toBool(),
        .folderTree = settings.value(QStringLiteral("folderTree"), true).toBool(),
        .details = settings.value(QStringLiteral("details"), false).toBool(),
        .includeSubfolders = settings.value(QStringLiteral("includeSubfolders"), false).toBool(),
        .folder = settings.value(QStringLiteral("folder")).toString(),
    };
}

void ProjectWindow::saveContentBrowserLayout(const ContentBrowserLayout& layout) {
    if (!rememberWorkspace_) return;
    QSettings settings(settingsPath_, QSettings::IniFormat);
    settings.beginGroup(projectKey_ + QStringLiteral("/contentBrowser"));
    settings.setValue(QStringLiteral("listView"), layout.listView);
    settings.setValue(QStringLiteral("tileSize"), layout.tileSize);
    settings.setValue(QStringLiteral("mountedFolders"), layout.mountedFolders);
    settings.setValue(QStringLiteral("folderTree"), layout.folderTree);
    settings.setValue(QStringLiteral("details"), layout.details);
    settings.setValue(QStringLiteral("includeSubfolders"), layout.includeSubfolders);
    settings.setValue(QStringLiteral("folder"), layout.folder);
}

QString ProjectWindow::contentBrowserThumbnailCache() const {
    return rememberWorkspace_ ? QFileInfo(settingsPath_).dir().filePath(projectKey_ + QStringLiteral("/thumbnails")) : QString{};
}

QString ProjectWindow::lastReviewFolder() const {
    if (!rememberWorkspace_) {
        return {};
    }
    QSettings settings(settingsPath_, QSettings::IniFormat);
    settings.beginGroup(projectKey_);
    return settings.value(QStringLiteral("lastReviewFolder")).toString();
}

void ProjectWindow::saveReviewFolder(const QString& folder) {
    if (!projectOpened_ || !QFileInfo(folder).isAbsolute()) {
        return;
    }
    QSettings settings(settingsPath_, QSettings::IniFormat);
    settings.beginGroup(projectKey_);
    settings.setValue(QStringLiteral("lastReviewFolder"), folder);
    settings.sync();
}

void ProjectWindow::closeEvent(QCloseEvent* event) {
    QMainWindow::closeEvent(event);
    if (event->isAccepted() && beforeClose_) {
        beforeClose_();
    }
    if (event->isAccepted() && projectOpened_) {
        QSettings settings(settingsPath_, QSettings::IniFormat);
        settings.beginGroup(projectKey_);
        settings.setValue(QStringLiteral("geometry"), saveGeometry());
        settings.setValue(QStringLiteral("layout"), saveState(1));
        settings.sync();
    }
}

void ProjectWindow::setBeforeClose(std::function<void()> callback) {
    beforeClose_ = std::move(callback);
}

bool ProjectWindow::saveRendererPreference(const QString& renderer) {
    if (!rememberWorkspace_) {
        return false;
    }
    QSettings settings(settingsPath_, QSettings::IniFormat);
    settings.beginGroup(projectKey_);
    settings.setValue(QStringLiteral("renderer"), renderer);
    settings.sync();
    return settings.status() == QSettings::NoError;
}

QString savedRendererPreference(const QString& descriptor, const QString& stateDirectory) {
    QSettings settings(workspaceSettingsPath(stateDirectory), QSettings::IniFormat);
    settings.beginGroup(projectKey(canonicalProjectPath(descriptor)));
    return settings.value(QStringLiteral("renderer"), QStringLiteral("auto")).toString();
}

QString savedStartupScene(const QString& descriptor, const QString& stateDirectory) {
    QSettings settings(workspaceSettingsPath(stateDirectory), QSettings::IniFormat);
    settings.beginGroup(projectKey(canonicalProjectPath(descriptor)));
    return settings.value(QStringLiteral("activeScene")).toString();
}

void ProjectWindow::openProjectDialog() {
    const auto path = chooseProject(this, browserPaths_, descriptor_);
    if (!path.isEmpty()) {
        launchProject(path);
    }
}

void ProjectWindow::reportOpenError(const QString& error) {
    showProjectOpenError(this, descriptor_, error);
}

void ProjectWindow::populateRecentProjects() {
    const auto recent = recentProjects(browserPaths_.stateDirectory);

    recentProjects_->clear();
    if (recent.empty()) {
        recentProjects_->addAction(QStringLiteral("No recent projects"))->setEnabled(false);
    }
    for (std::size_t index = 0; index < std::min<std::size_t>(recent.size(), 10); ++index) {
        const auto& project = recent[index];
        auto label = project.name;
        label.replace(QStringLiteral("&"), QStringLiteral("&&"));
        auto* action = recentProjects_->addAction(label);
        action->setToolTip(QDir::toNativeSeparators(project.path));
        connect(action, &QAction::triggered, this, [this, path = project.path] { launchProject(path); });
    }
}

void ProjectWindow::launchProject(const QString& path) {
    const auto descriptor = canonicalProjectPath(path);
    if (projectKey(descriptor) == projectKey_) {
        return;
    }
    if (launchProjectSetup(this, descriptor, browserPaths_) != ProjectSetupResult::Unavailable) {
        return;
    }
    QStringList arguments{QStringLiteral("--project=") + descriptor,
        QStringLiteral("--state-directory=") + browserPaths_.stateDirectory, QStringLiteral("--show-open-error")};
    if (!browserPaths_.projectsDirectory.isEmpty()) {
        arguments.append(QStringLiteral("--projects-directory=") + browserPaths_.projectsDirectory);
    }
    if (!QProcess::startDetached(QCoreApplication::applicationFilePath(), arguments)) {
        showProjectOpenError(this, descriptor, QStringLiteral("The editor process could not be started."));
    }
}

#if defined(_WIN32) || defined(__linux__)
ProjectSetupResult launchProjectSetup(QWidget* parent, const QString& descriptor, const ProjectBrowserPaths& paths) {
    const QFileInfo project(descriptor);
    if (!project.isFile() || project.fileName().compare(QStringLiteral("phlosion.project.json"), Qt::CaseInsensitive) != 0) {
        return ProjectSetupResult::Unavailable;
    }
#ifdef _WIN32
    auto setup = project.dir().filePath(QStringLiteral("tools/Launch-QtEditor.ps1"));
    const bool usesQtSetup = QFileInfo(setup).isFile();
    if (!usesQtSetup) {
        setup = project.dir().filePath(QStringLiteral("tools/Launch-Editor.ps1"));
        if (!QFileInfo(setup).isFile()) {
            setup = project.dir().filePath(QStringLiteral("tools/launch_editor.ps1"));
            if (!QFileInfo(setup).isFile()) {
                return ProjectSetupResult::Unavailable;
            }
        }
    }
#else
    const auto setup = project.dir().filePath(QStringLiteral("tools/Launch-QtEditor.sh"));
    if (!QFileInfo(setup).isFile()) {
        return ProjectSetupResult::Unavailable;
    }
#endif

    QProgressDialog progress(QStringLiteral("Preparing %1…").arg(project.dir().dirName()), {}, 0, 0, parent);
    progress.setWindowTitle(QStringLiteral("Open Phlosion Project"));
    progress.setWindowModality(Qt::ApplicationModal);
    progress.setWindowFlag(Qt::WindowCloseButtonHint, false);
    progress.setCancelButton(nullptr);
    progress.setMinimumDuration(0);

    QProcess process;
    process.setWorkingDirectory(project.absolutePath());
#ifdef _WIN32
    process.setProgram(QStringLiteral("powershell.exe"));
    QStringList arguments{QStringLiteral("-NoProfile"), QStringLiteral("-NonInteractive")};
    if (usesQtSetup) {
        arguments.append({
            QStringLiteral("-File"), setup,
            QStringLiteral("-EditorExecutable"), QCoreApplication::applicationFilePath(),
            QStringLiteral("-Configuration"), QStringLiteral(PHLOSION_EDITOR_BUILD_CONFIGURATION),
            QStringLiteral("-StateDirectory"), paths.stateDirectory
        });
        if (!paths.projectsDirectory.isEmpty()) {
            arguments.append({QStringLiteral("-ProjectsDirectory"), paths.projectsDirectory});
        }
    } else {
        auto environment = QProcessEnvironment::systemEnvironment();
        environment.insert(QStringLiteral("PHLOSION_LEGACY_PROJECT_LAUNCHER"), QDir::toNativeSeparators(setup));
        process.setProcessEnvironment(environment);
        arguments.append({QStringLiteral("-Command"), QStringLiteral(
            "$ErrorActionPreference = 'Stop'; "
            "$launcher = Get-Command -Name $env:PHLOSION_LEGACY_PROJECT_LAUNCHER; "
            "$env:PHLOSION_LEGACY_PROJECT_LAUNCHER = $null; "
            "$options = @{}; "
            "if ($launcher.Parameters -and $launcher.Parameters.ContainsKey('Detached')) { $options.Detached = $true }; "
            "& $launcher @options; "
            "if (!$?) { if ($LASTEXITCODE) { exit $LASTEXITCODE }; exit 1 }"
        )});
    }
    process.setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments* args) {
        args->flags |= CREATE_NO_WINDOW;
    });
#else
    process.setProgram(setup);
    QStringList arguments{
        QStringLiteral("--editor-executable"), QCoreApplication::applicationFilePath(),
        QStringLiteral("--configuration"), QStringLiteral(PHLOSION_EDITOR_BUILD_CONFIGURATION),
        QStringLiteral("--state-directory"), paths.stateDirectory
    };
    if (!paths.projectsDirectory.isEmpty()) {
        arguments.append({QStringLiteral("--projects-directory"), paths.projectsDirectory});
    }
#endif
    process.setArguments(arguments);
    process.setProcessChannelMode(QProcess::MergedChannels);

    QByteArray output;
    QEventLoop wait;
    const auto collect = [&] { output = (output + process.readAll()).right(8000); };
    QObject::connect(&process, &QProcess::readyRead, &wait, collect);
    QObject::connect(&process, &QProcess::finished, &wait, &QEventLoop::quit);
    QObject::connect(&process, &QProcess::errorOccurred, &wait, [&](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) {
            wait.quit();
        }
    });
    process.start();
    if (process.state() != QProcess::NotRunning) {
        progress.show();
        wait.exec();
    }
    progress.close();
    collect();
    if (process.error() == QProcess::FailedToStart) {
        showProjectOpenError(parent, descriptor, process.errorString());
    } else if (process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0) {
        return ProjectSetupResult::Launched;
    } else {
        const auto diagnostic = QString::fromLocal8Bit(output.trimmed());
        showProjectOpenError(parent, descriptor, QStringLiteral("Project setup exited with code %1.")
            .arg(process.exitCode()), diagnostic);
    }
    return ProjectSetupResult::Failed;
}
#else
ProjectSetupResult launchProjectSetup(QWidget*, const QString&, const ProjectBrowserPaths&) {
    return ProjectSetupResult::Unavailable;
}
#endif

void showProjectOpenError(QWidget* parent, const QString& path, const QString& error, const QString& details) {
    QMessageBox message(QMessageBox::Critical, QStringLiteral("Could not open project"), {}, QMessageBox::Ok, parent);
    message.setTextFormat(Qt::PlainText);
    message.setText(QDir::toNativeSeparators(path));
    message.setInformativeText(error);
    if (!details.isEmpty()) {
        message.setDetailedText(details);
    }
    message.exec();
}

QString chooseProject(QWidget* parent, const ProjectBrowserPaths& paths, const QString& currentDescriptor) {
    QDialog dialog(parent);
    dialog.setWindowTitle(QStringLiteral("Open Phlosion Project"));
    dialog.setWindowIcon(QIcon(QStringLiteral(":/phlosion/branding/phlosion-mark-64.png")));
    dialog.setObjectName(QStringLiteral("projectPicker"));
    dialog.resize(760, 470);
    dialog.setMinimumSize(480, 350);
    const auto style = QStringLiteral(R"(
        #projectPicker { background: #050b13; }
        #projectPickerHeader { background: #081421; border-bottom: 1px solid #284059; }
        #projectPickerTitle { color: #f7efd9; }
        #projectPickerEmpty { color: #a5b7c6; }
        #projectPickerList { background: #050b13; color: #f7efd9; border: 1px solid transparent; }
        #projectPickerList:focus { border-color: #284059; }
        #projectPickerButtons QPushButton {
            color: #f7efd9; background: #0b1826; border: 1px solid #284059;
            min-height: 32px; padding: 0 18px; border-radius: 4px;
        }
        #projectPickerButtons QPushButton:hover { background: #14273a; }
        #projectPickerButtons QPushButton:focus { border-color: #ffb41f; }
        #projectPickerButtons #openProjectButton {
            color: #050b13; background: #ff5a00; min-width: 96px; font-weight: 600;
        }
        #projectPickerButtons #openProjectButton:hover { background: #ff7b32; }
        #projectPickerButtons #openProjectButton:disabled { color: #91a3b5; background: #14273a; }
    )");
    auto* layout = new QVBoxLayout(&dialog);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    auto* header = new QWidget(&dialog);
    header->setObjectName(QStringLiteral("projectPickerHeader"));
    auto* headerLayout = new QVBoxLayout(header);
    headerLayout->setContentsMargins(28, 10, 28, 10);
    const QPixmap logo(QStringLiteral(":/phlosion/branding/phlosion-lockup-cream-300.png"));
    if (!logo.isNull()) {
        auto* brand = new QLabel(header);
        brand->setPixmap(logo.scaledToWidth(268, Qt::SmoothTransformation));
        headerLayout->addWidget(brand);
    }
    layout->addWidget(header);

    auto* body = new QWidget(&dialog);
    auto* bodyLayout = new QVBoxLayout(body);
    bodyLayout->setContentsMargins(28, 18, 28, 20);
    bodyLayout->setSpacing(10);
    auto* heading = new QLabel(QStringLiteral("Choose a project"), body);
    heading->setObjectName(QStringLiteral("projectPickerTitle"));
    auto headingFont = heading->font();
    headingFont.setPointSizeF(std::max(15.0, headingFont.pointSizeF() + 7.0));
    headingFont.setWeight(QFont::DemiBold);
    heading->setFont(headingFont);
    bodyLayout->addWidget(heading);

    auto* projects = new QListWidget(body);
    projects->setObjectName(QStringLiteral("projectPickerList"));
    projects->setAccessibleName(QStringLiteral("Projects"));
    projects->setItemDelegate(new ProjectCardDelegate(projects));
    projects->setSpacing(3);
    projects->setUniformItemSizes(true);
    projects->setMouseTracking(true);
    projects->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    projects->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    const auto sample = paths.sampleDescriptor.isEmpty() ? QString{} : canonicalProjectPath(paths.sampleDescriptor);
    for (const auto& project : availableProjects(paths, currentDescriptor)) {
        auto* row = new QListWidgetItem(project.name, projects);
        row->setData(Qt::UserRole, project.path);
        row->setData(Qt::AccessibleDescriptionRole, project.path == sample
            ? QStringLiteral("Sample project for testing the editor")
            : QDir::toNativeSeparators(QFileInfo(project.path).absolutePath()));
        row->setToolTip(QDir::toNativeSeparators(project.path));
    }
    bodyLayout->addWidget(projects, 1);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Open | QDialogButtonBox::Cancel, body);
    buttons->setObjectName(QStringLiteral("projectPickerButtons"));
    auto* open = buttons->button(QDialogButtonBox::Open);
    open->setObjectName(QStringLiteral("openProjectButton"));
    open->setText(QStringLiteral("&Open Project"));
    auto* browse = buttons->addButton(QStringLiteral("&Browse…"), QDialogButtonBox::ActionRole);
    bodyLayout->addWidget(buttons);
    layout->addWidget(body, 1);
    open->setDefault(true);
    open->setEnabled(projects->count() > 0);
    if (open->isEnabled()) {
        projects->setCurrentRow(0);
        projects->setFocus();
    } else {
        auto* empty = new QLabel(QStringLiteral("No projects found. Browse to a project file."), body);
        empty->setObjectName(QStringLiteral("projectPickerEmpty"));
        projects->hide();
        bodyLayout->insertWidget(1, empty, 1, Qt::AlignTop);
        browse->setDefault(true);
        browse->setFocus();
    }
    QObject::connect(projects, &QListWidget::itemSelectionChanged, open, [projects, open] {
        open->setEnabled(!projects->selectedItems().isEmpty());
    });
    QString selected;
    const auto openProject = [&](QListWidgetItem* item) {
        if (item) {
            selected = item->data(Qt::UserRole).toString();
            dialog.accept();
        }
    };
    QObject::connect(projects, &QListWidget::itemActivated, &dialog, openProject);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, [&] { openProject(projects->currentItem()); });
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    QObject::connect(browse, &QPushButton::clicked, &dialog, [&] {
        const auto directory = !currentDescriptor.isEmpty() ? QFileInfo(currentDescriptor).absolutePath()
            : QDir(paths.projectsDirectory).exists() && !paths.projectsDirectory.isEmpty() ? paths.projectsDirectory
            : QDir::homePath();
        selected = QFileDialog::getOpenFileName(&dialog, QStringLiteral("Open Phlosion Project"), directory,
            QStringLiteral("Phlosion projects (*.phlosion.project.json phlosion.project.json);;JSON files (*.json)"));
        if (!selected.isEmpty()) {
            dialog.accept();
        }
    });
    dialog.setStyleSheet(style);
    return dialog.exec() == QDialog::Accepted ? selected : QString{};
}

} // namespace engine::editor::qt
