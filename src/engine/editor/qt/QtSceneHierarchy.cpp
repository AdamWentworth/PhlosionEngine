#include "QtSceneHierarchy.h"

#include "engine/editor/EditorProjectPlugin.h"

#include <QLineEdit>
#include <QSignalBlocker>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace engine::editor::qt {
namespace {

constexpr int kFolderPathRole = Qt::UserRole + 1;
constexpr int kSearchTextRole = Qt::UserRole + 2;
constexpr int kLayoutIndexRole = Qt::UserRole + 3;

QString categoryPath(const EditorProjectLayoutObject& object) {
    return object.categoryPath
        ? QString::fromUtf8(object.categoryPath).split(u'/', Qt::SkipEmptyParts).join(u'/')
        : QString{};
}

void updateObject(QTreeWidgetItem& item, const EditorProjectLayoutObject& object) {
    const auto name = QString::fromUtf8(object.displayName ? object.displayName : object.stableId);
    item.setText(0, object.suppressed ? QStringLiteral("%1 (disabled)").arg(name) : name);
    item.setData(0, kSearchTextRole, QStringLiteral("%1\n%2\n%3")
        .arg(item.text(0), QString::fromUtf8(object.stableId), QString::fromUtf8(object.typeName)));
}

} // namespace

SceneHierarchy::SceneHierarchy(const IEditorProjectRuntime& runtime, QWidget* parent)
    : QWidget(parent), runtime_(runtime) {
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    filter_ = new QLineEdit(this);
    filter_->setPlaceholderText(QStringLiteral("Filter scene objects"));
    filter_->setAccessibleName(filter_->placeholderText());
    filter_->setClearButtonEnabled(true);
    layout->addWidget(filter_);
    tree_ = new QTreeWidget(this);
    tree_->setAccessibleName(QStringLiteral("Scene objects"));
    tree_->setHeaderHidden(true);
    tree_->setUniformRowHeights(true);
    tree_->setMinimumWidth(200);
    layout->addWidget(tree_, 1);
    connect(filter_, &QLineEdit::textChanged, this, &SceneHierarchy::applyFilter);
    connect(tree_, &QTreeWidget::itemExpanded, this, [this](QTreeWidgetItem* item) { rememberExpansion(*item, true); });
    connect(tree_, &QTreeWidget::itemCollapsed, this, [this](QTreeWidgetItem* item) { rememberExpansion(*item, false); });
}

void SceneHierarchy::setScene(const QString& title) {
    const QSignalBlocker block(tree_);
    tree_->clear();
    collapsedFolders_.clear();
    root_ = new QTreeWidgetItem(tree_, {title});
    rebuildObjects();
    applyFilter();
}

QByteArray SceneHierarchy::refresh(const QByteArray& selectedId, bool reveal) {
    if (!root_) {
        return {};
    }
    const QSignalBlocker block(tree_);
    const auto count = runtime_.layoutObjectCount();
    bool unchanged = static_cast<std::size_t>(objects_.size()) == count;
    for (std::size_t index = 0; unchanged && index < count; ++index) {
        const auto object = runtime_.layoutObject(index);
        auto* item = object.stableId ? objects_.value(QByteArray(object.stableId)) : nullptr;
        unchanged = item && item->data(0, kLayoutIndexRole).toULongLong() == index
            && item->data(0, kFolderPathRole).toString() == categoryPath(object);
        if (unchanged) {
            updateObject(*item, object);
        }
    }
    if (!unchanged) {
        qDeleteAll(root_->takeChildren());
        rebuildObjects();
    }
    applyFilter();
    auto* item = objects_.value(selectedId);
    if (item && reveal) {
        revealItem(*item);
    }
    if (tree_->currentItem() != item) {
        tree_->setCurrentItem(item);
    }
    if (item && reveal) {
        tree_->scrollToItem(item);
    }
    return item ? selectedId : QByteArray{};
}

void SceneHierarchy::selectObject(const QByteArray& id) {
    auto* item = objects_.value(id);
    if (item) {
        revealItem(*item);
    }
    tree_->setCurrentItem(item);
    if (item) {
        tree_->scrollToItem(item);
    }
}

void SceneHierarchy::rebuildObjects() {
    objects_.clear();
    folders_.clear();
    folders_.insert(QString{}, root_);
    const auto count = runtime_.layoutObjectCount();
    for (std::size_t index = 0; index < count; ++index) {
        const auto object = runtime_.layoutObject(index);
        if (!object.stableId || !*object.stableId || objects_.contains(QByteArray(object.stableId))) {
            continue;
        }
        const auto path = categoryPath(object);
        auto* item = new QTreeWidgetItem(folder(path));
        item->setData(0, Qt::UserRole, QString::fromUtf8(object.stableId));
        item->setData(0, kFolderPathRole, path);
        item->setData(0, kLayoutIndexRole, static_cast<qulonglong>(index));
        updateObject(*item, object);
        objects_.insert(QByteArray(object.stableId), item);
    }
}

QTreeWidgetItem* SceneHierarchy::folder(const QString& path) {
    if (auto* item = folders_.value(path)) {
        return item;
    }
    const auto slash = path.lastIndexOf(u'/');
    const auto parent = slash < 0 ? QString{} : path.left(slash);
    auto* item = new QTreeWidgetItem(folder(parent), {path.mid(slash + 1)});
    item->setData(0, kFolderPathRole, path);
    item->setData(0, kSearchTextRole, path);
    folders_.insert(path, item);
    return item;
}

void SceneHierarchy::applyFilter() {
    if (!root_) {
        return;
    }
    const QSignalBlocker block(tree_);
    auto* selected = tree_->currentItem();
    filterBranch(*root_, filter_->text().trimmed(), false);
    if (tree_->currentItem() != selected) {
        tree_->setCurrentItem(selected);
    }
}

bool SceneHierarchy::filterBranch(QTreeWidgetItem& item, const QString& query, bool ancestorMatches) {
    const bool matches = ancestorMatches || query.isEmpty()
        || (&item != root_ && item.data(0, kSearchTextRole).toString().contains(query, Qt::CaseInsensitive));
    bool childMatches = false;
    for (int index = 0; index < item.childCount(); ++index) {
        childMatches |= filterBranch(*item.child(index), query, matches);
    }
    const bool visible = matches || childMatches || &item == root_;
    item.setHidden(!visible);
    if (item.childCount() > 0) {
        item.setExpanded(!query.isEmpty() || !collapsedFolders_.contains(item.data(0, kFolderPathRole).toString()));
    }
    return visible;
}

void SceneHierarchy::revealItem(QTreeWidgetItem& item) {
    if (item.isHidden()) {
        filter_->clear();
    }
    for (auto* parent = item.parent(); parent; parent = parent->parent()) {
        collapsedFolders_.remove(parent->data(0, kFolderPathRole).toString());
        parent->setExpanded(true);
    }
}

void SceneHierarchy::rememberExpansion(QTreeWidgetItem& item, bool expanded) {
    if (!filter_->text().trimmed().isEmpty() || item.data(0, Qt::UserRole).isValid()) {
        return;
    }
    const auto path = item.data(0, kFolderPathRole).toString();
    if (expanded) {
        collapsedFolders_.remove(path);
    } else {
        collapsedFolders_.insert(path);
    }
}

} // namespace engine::editor::qt
