#include "QtSceneHierarchy.h"
#include "QtWorkspaceIcons.h"

#include "engine/editor/EditorProjectPlugin.h"

#include <QDrag>
#include <QDropEvent>
#include <QLineEdit>
#include <QMimeData>
#include <QPersistentModelIndex>
#include <QSignalBlocker>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <algorithm>

namespace engine::editor::qt {
namespace {

constexpr int kFolderPathRole = Qt::UserRole + 1;
constexpr int kSearchTextRole = Qt::UserRole + 2;
constexpr int kLayoutIndexRole = Qt::UserRole + 3;
constexpr auto kHierarchyDrag = "application/x-phlosion-hierarchy-object";

class HierarchyTree final : public QTreeWidget {
public:
    explicit HierarchyTree(QWidget* parent) : QTreeWidget(parent) {
        setDragDropMode(QAbstractItemView::DragDrop);
        setDefaultDropAction(Qt::MoveAction);
        setDropIndicatorShown(false);
    }

    std::function<bool(const QByteArray&, const QString&)> moveObject;

private:
    void startDrag(Qt::DropActions) override {
        auto* item = currentItem();
        if (!moveObject || !item || selectedItems().size() != 1 || !item->flags().testFlag(Qt::ItemIsDragEnabled)) return;
        auto* mime = new QMimeData;
        mime->setData(QString::fromLatin1(kHierarchyDrag), item->data(0, Qt::UserRole).toByteArray());
        auto* drag = new QDrag(this);
        drag->setMimeData(mime);
        drag->exec(Qt::MoveAction);
    }

    void dragEnterEvent(QDragEnterEvent* event) override {
        if (accepts(*event)) event->acceptProposedAction();
    }

    void dragMoveEvent(QDragMoveEvent* event) override {
        auto* item = folderAt(*event);
        highlight(item ? indexFromItem(item) : QModelIndex{});
        if (item) event->acceptProposedAction();
        else event->ignore();
    }

    void dragLeaveEvent(QDragLeaveEvent* event) override {
        highlight({});
        event->accept();
    }

    void dropEvent(QDropEvent* event) override {
        auto* folder = folderAt(*event);
        highlight({});
        if (folder && moveObject(event->mimeData()->data(QString::fromLatin1(kHierarchyDrag)),
                                 folder->data(0, kFolderPathRole).toString())) {
            event->acceptProposedAction();
        } else {
            event->ignore();
        }
    }

    bool accepts(const QDropEvent& event) const {
        return moveObject && event.source() == this && event.mimeData()->hasFormat(QString::fromLatin1(kHierarchyDrag));
    }

    QTreeWidgetItem* folderAt(const QDropEvent& event) const {
        if (!accepts(event)) return nullptr;
        auto* item = itemAt(event.position().toPoint());
        return item && !item->data(0, Qt::UserRole).isValid() ? item : nullptr;
    }

    void highlight(const QModelIndex& index) {
        if (index == target_) return;
        if (auto* old = itemFromIndex(target_)) old->setBackground(0, QBrush{});
        target_ = index;
        if (auto* item = itemFromIndex(index)) item->setBackground(0, palette().highlight());
    }

    QPersistentModelIndex target_;
};

QString categoryPath(const EditorProjectLayoutObject& object) {
    return object.categoryPath
        ? QString::fromUtf8(object.categoryPath).split(u'/', Qt::SkipEmptyParts).join(u'/')
        : QString{};
}

void updateObject(QTreeWidgetItem& item, const EditorProjectLayoutObject& object) {
    const auto name = QString::fromUtf8(object.displayName ? object.displayName : object.stableId);
    item.setText(0, object.suppressed ? QStringLiteral("%1 (disabled)").arg(name) : name);
    item.setFlags(item.flags().setFlag(Qt::ItemIsDragEnabled, (object.capabilities & EditorProjectLayoutReparent) != 0));
    item.setIcon(0, workspaceIcon(workspaceIconKind(QString::fromUtf8(object.typeName)), object.suppressed));
    item.setToolTip(0, QString::fromUtf8(object.typeName));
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
    tree_ = new HierarchyTree(this);
    tree_->setAccessibleName(QStringLiteral("Scene objects"));
    tree_->setHeaderHidden(true);
    tree_->setSelectionMode(QAbstractItemView::ExtendedSelection);
    tree_->setUniformRowHeights(true);
    tree_->setMinimumWidth(200);
    layout->addWidget(tree_, 1);
    connect(filter_, &QLineEdit::textChanged, this, &SceneHierarchy::applyFilter);
    connect(tree_, &QTreeWidget::itemExpanded, this, [this](QTreeWidgetItem* item) { rememberExpansion(*item, true); });
    connect(tree_, &QTreeWidget::itemCollapsed, this, [this](QTreeWidgetItem* item) { rememberExpansion(*item, false); });
}

void SceneHierarchy::setFolderMoveHandler(std::function<bool(const QByteArray&, const QString&)> handler) {
    static_cast<HierarchyTree*>(tree_)->moveObject = std::move(handler);
}

void SceneHierarchy::setScene(const QString& title) {
    const QSignalBlocker block(tree_);
    tree_->clear();
    collapsedFolders_.clear();
    root_ = new QTreeWidgetItem(tree_, {title});
    root_->setIcon(0, workspaceIcon(WorkspaceIcon::Scene));
    root_->setFlags(root_->flags() & ~Qt::ItemIsSelectable);
    rebuildObjects();
    applyFilter();
}

QList<QByteArray> SceneHierarchy::refresh(const QList<QByteArray>& selectedIds, bool reveal) {
    if (!root_) {
        return {};
    }
    const QSignalBlocker block(tree_);
    const auto* current = tree_->currentItem();
    const auto currentId = current ? current->data(0, Qt::UserRole).toByteArray() : QByteArray{};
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
    QList<QByteArray> remaining;
    QItemSelection selection;
    QTreeWidgetItem* active = nullptr;
    for (const auto& id : selectedIds) {
        if (auto* item = objects_.value(id)) {
            const auto index = tree_->indexFromItem(item);
            selection.select(index, index);
            remaining.push_back(id);
            if (!active || id == currentId) {
                active = item;
            }
        }
    }
    if (active && reveal) {
        for (const auto& id : remaining) revealItem(*objects_.value(id));
    }
    tree_->setCurrentItem(active, 0, QItemSelectionModel::NoUpdate);
    tree_->selectionModel()->select(selection, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
    if (active && reveal) {
        tree_->scrollToItem(active);
    }
    return remaining;
}

QList<QByteArray> SceneHierarchy::selectedObjectIds() const {
    QList<QByteArray> ids;
    for (const auto& index : tree_->selectionModel()->selectedRows(0)) {
        const auto id = index.data(Qt::UserRole).toByteArray();
        if (!id.isEmpty()) {
            ids.push_back(id);
        }
    }
    std::ranges::sort(ids);
    return ids;
}

void SceneHierarchy::selectObject(const QByteArray& id, bool toggle) {
    auto* item = objects_.value(id);
    if (!item) {
        if (!toggle) {
            tree_->clearSelection();
            tree_->setCurrentItem(nullptr, 0, QItemSelectionModel::NoUpdate);
        }
        return;
    }
    const auto index = tree_->indexFromItem(item);
    auto* model = tree_->selectionModel();
    QItemSelection selection(index, index);
    if (toggle) {
        auto updated = model->selection();
        updated.merge(selection, QItemSelectionModel::Toggle);
        selection = std::move(updated);
    }
    revealItem(*item);
    tree_->setCurrentItem(item, 0, QItemSelectionModel::NoUpdate);
    model->select(selection, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
    tree_->scrollToItem(item);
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
    item->setIcon(0, workspaceIcon(WorkspaceIcon::Folder));
    item->setFlags(item->flags() & ~Qt::ItemIsSelectable);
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
        tree_->setCurrentItem(selected, 0, QItemSelectionModel::NoUpdate);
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
