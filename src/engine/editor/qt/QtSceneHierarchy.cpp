#include "QtSceneHierarchy.h"
#include "QtWorkspaceIcons.h"

#include "engine/editor/EditorProjectPlugin.h"

#include <QDrag>
#include <QDropEvent>
#include <QHeaderView>
#include <QLineEdit>
#include <QMenu>
#include <QMimeData>
#include <QPersistentModelIndex>
#include <QResizeEvent>
#include <QSignalBlocker>
#include <QToolButton>
#include <QTreeWidget>
#include <QTreeWidgetItemIterator>
#include <QVBoxLayout>

#include <algorithm>

namespace engine::editor::qt {
namespace {

constexpr int kFolderPathRole = Qt::UserRole + 1;
constexpr int kSearchTextRole = Qt::UserRole + 2;
constexpr int kLayoutIndexRole = Qt::UserRole + 3;
constexpr int kParentIdRole = Qt::UserRole + 4;
constexpr int kSortNameRole = Qt::UserRole + 5;
constexpr int kMatchesFilterRole = Qt::UserRole + 6;
constexpr auto kHierarchyDrag = "application/x-phlosion-hierarchy-object";

bool isNameDigit(QChar character) {
    return character >= u'0' && character <= u'9';
}

QStringView nameNumber(QStringView name, qsizetype& offset) {
    auto first = offset;
    while (offset < name.size() && isNameDigit(name[offset])) ++offset;
    while (first + 1 < offset && name[first] == u'0') ++first;
    return name.mid(first, offset - first);
}

int compareNames(QStringView left, QStringView right) {
    qsizetype l = 0;
    qsizetype r = 0;
    while (l < left.size() && r < right.size()) {
        if (isNameDigit(left[l]) && isNameDigit(right[r])) {
            const auto a = nameNumber(left, l);
            const auto b = nameNumber(right, r);
            if (a.size() != b.size()) return a.size() < b.size() ? -1 : 1;
            if (const auto order = a.compare(b); order != 0) return order;
            continue;
        }
        if (left[l] != right[r]) return left[l] < right[r] ? -1 : 1;
        ++l;
        ++r;
    }
    if (l == left.size() && r == right.size()) return 0;
    return l == left.size() ? -1 : 1;
}

class HierarchyItem final : public QTreeWidgetItem {
public:
    using QTreeWidgetItem::QTreeWidgetItem;

    bool operator<(const QTreeWidgetItem& other) const override {
        const bool actor = data(0, Qt::UserRole).isValid();
        const bool otherActor = other.data(0, Qt::UserRole).isValid();
        if (actor != otherActor) return !actor;
        const auto left = data(0, kSortNameRole).toString();
        const auto right = other.data(0, kSortNameRole).toString();
        if (const auto order = compareNames(left, right); order != 0) return order < 0;
        const auto identity = actor ? Qt::UserRole : kFolderPathRole;
        return data(0, identity).toString() < other.data(0, identity).toString();
    }
};

class HierarchyTree final : public QTreeWidget {
public:
    explicit HierarchyTree(QWidget* parent) : QTreeWidget(parent) {
        setDragDropMode(QAbstractItemView::DragDrop);
        setDefaultDropAction(Qt::MoveAction);
        setDropIndicatorShown(false);
    }

    std::function<bool(const QByteArray&, const QString&)> moveObject;

private:
    void resizeEvent(QResizeEvent* event) override {
        QTreeWidget::resizeEvent(event);
        setColumnHidden(1, event->size().width() < 300);
    }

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

QString branchKey(const QTreeWidgetItem& item) {
    const auto id = item.data(0, Qt::UserRole).toString();
    return id.isEmpty() ? QStringLiteral("folder/") + item.data(0, kFolderPathRole).toString()
                        : QStringLiteral("object/") + id;
}

void updateFolderIcon(QTreeWidgetItem& item) {
    if (!item.data(0, Qt::UserRole).isValid() && !item.data(0, kFolderPathRole).toString().isEmpty()) {
        item.setIcon(0, workspaceIcon(item.isExpanded() ? WorkspaceIcon::TreeFolderOpen : WorkspaceIcon::TreeFolder));
    }
}

bool updateObject(QTreeWidgetItem& item, const EditorProjectLayoutObject& object) {
    const auto name = QString::fromUtf8(object.displayName ? object.displayName : object.stableId);
    const auto sortName = name.toCaseFolded();
    const bool renamed = item.data(0, kSortNameRole).toString() != sortName;
    if (renamed) item.setData(0, kSortNameRole, sortName);
    item.setText(0, object.suppressed ? QStringLiteral("%1 (disabled)").arg(name) : name);
    const auto type = QString::fromUtf8(object.typeName);
    item.setText(1, type);
    item.setFlags(item.flags().setFlag(Qt::ItemIsDragEnabled, (object.capabilities & EditorProjectLayoutReparent) != 0));
    item.setIcon(0, workspaceIcon(outlinerIconKind(type, QString::fromUtf8(object.targetKind)), object.suppressed));
    item.setToolTip(0, QStringLiteral("%1\n%2").arg(name, type));
    item.setToolTip(1, type);
    item.setData(0, kSearchTextRole, QStringLiteral("%1\n%2\n%3")
        .arg(item.text(0), QString::fromUtf8(object.stableId), type));
    return renamed;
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
    filter_->setToolTip(QStringLiteral("Search by name or folder, or use type: for actor types. Press Enter to select all matches."));
    auto* searchRow = new QHBoxLayout;
    searchRow->addWidget(filter_, 1);
    auto* branches = new QToolButton(this);
    branches->setText(QStringLiteral("Tree"));
    branches->setAccessibleName(QStringLiteral("Outliner tree actions"));
    branches->setPopupMode(QToolButton::InstantPopup);
    auto* branchMenu = new QMenu(branches);
    branchMenu->addAction(QStringLiteral("Expand All"), this, [this] { setBranchesExpanded(true); });
    branchMenu->addAction(QStringLiteral("Collapse All"), this, [this] { setBranchesExpanded(false); });
    branches->setMenu(branchMenu);
    searchRow->addWidget(branches);
    layout->addLayout(searchRow);
    tree_ = new HierarchyTree(this);
    tree_->setAccessibleName(QStringLiteral("Scene objects"));
    tree_->setHeaderLabels({QStringLiteral("Name"), QStringLiteral("Type")});
    tree_->header()->setStretchLastSection(false);
    tree_->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    tree_->header()->resizeSection(1, 126);
    tree_->setSelectionMode(QAbstractItemView::ExtendedSelection);
    tree_->setUniformRowHeights(true);
    tree_->setIconSize(QSize(18, 18));
    tree_->setExpandsOnDoubleClick(false);
    connect(tree_, &QTreeWidget::itemDoubleClicked, this, [](QTreeWidgetItem* item) {
        if (!item->data(0, Qt::UserRole).isValid() && item->childCount() > 0) {
            item->setExpanded(!item->isExpanded());
        }
    });
    tree_->setMinimumWidth(200);
    layout->addWidget(tree_, 1);
    connect(filter_, &QLineEdit::textChanged, this, &SceneHierarchy::applyFilter);
    connect(filter_, &QLineEdit::returnPressed, this, [this] {
        if (root_ && !filter_->text().trimmed().isEmpty()) selectMatches(matchingObjects(*root_));
    });
    connect(tree_, &QTreeWidget::itemExpanded, this, [this](QTreeWidgetItem* item) { rememberExpansion(*item, true); });
    connect(tree_, &QTreeWidget::itemCollapsed, this, [this](QTreeWidgetItem* item) { rememberExpansion(*item, false); });
}

void SceneHierarchy::setParentLookup(std::function<QByteArray(const char*)> lookup) {
    parentLookup_ = std::move(lookup);
}

void SceneHierarchy::setFolderMoveHandler(std::function<bool(const QByteArray&, const QString&)> handler) {
    static_cast<HierarchyTree*>(tree_)->moveObject = std::move(handler);
}

void SceneHierarchy::setScene(const QString& title) {
    const QSignalBlocker block(tree_);
    tree_->clear();
    collapsedBranches_.clear();
    root_ = new QTreeWidgetItem(tree_, {title, QStringLiteral("World")});
    root_->setIcon(0, workspaceIcon(WorkspaceIcon::World));
    root_->setFlags(root_->flags() & ~Qt::ItemIsSelectable);
    rebuildObjects();
    for (const auto* folder : folders_) {
        if (folder->parent() == root_) collapsedBranches_.insert(branchKey(*folder));
    }
    for (const auto* actor : objects_) {
        if (actor->childCount() >= 4) collapsedBranches_.insert(branchKey(*actor));
    }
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
    bool renamed = false;
    bool unchanged = static_cast<std::size_t>(objects_.size()) == count;
    for (std::size_t index = 0; unchanged && index < count; ++index) {
        const auto object = runtime_.layoutObject(index);
        auto* item = object.stableId ? objects_.value(QByteArray(object.stableId)) : nullptr;
        const auto parentId = item && parentLookup_ ? parentLookup_(object.stableId) : QByteArray{};
        unchanged = item && item->data(0, kLayoutIndexRole).toULongLong() == index
            && item->data(0, kFolderPathRole).toString() == categoryPath(object)
            && item->data(0, kParentIdRole).toByteArray() == parentId;
        if (unchanged) {
            renamed |= updateObject(*item, object);
        }
    }
    if (!unchanged) {
        qDeleteAll(root_->takeChildren());
        rebuildObjects();
    } else if (renamed) {
        tree_->sortItems(0, Qt::AscendingOrder);
    }
    applyFilter();
    QList<QByteArray> remaining;
    QItemSelection selection;
    QTreeWidgetItem* active = nullptr;
    for (const auto& id : selectedIds) {
        if (auto* item = objects_.value(id)) {
            const auto index = tree_->indexFromItem(item);
            selection.select(index, index.siblingAtColumn(tree_->columnCount() - 1));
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
    QItemSelection selection(index, index.siblingAtColumn(tree_->columnCount() - 1));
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

QList<QByteArray> SceneHierarchy::matchingObjects(const QTreeWidgetItem& branch) const {
    QList<QByteArray> ids;
    const auto collect = [&](auto& self, const QTreeWidgetItem& item) -> void {
        if (item.isHidden()) return;
        const auto id = item.data(0, Qt::UserRole).toByteArray();
        if (!id.isEmpty() && item.data(0, kMatchesFilterRole).toBool()) ids.push_back(id);
        for (int i = 0; i < item.childCount(); ++i) self(self, *item.child(i));
    };
    collect(collect, branch);
    return ids;
}

void SceneHierarchy::selectMatches(const QList<QByteArray>& ids) {
    QItemSelection selection;
    for (const auto& id : ids) {
        const auto* item = objects_.value(id);
        if (!item || !item->data(0, kMatchesFilterRole).toBool()) continue;
        const auto index = tree_->indexFromItem(item);
        selection.select(index, index.siblingAtColumn(tree_->columnCount() - 1));
    }
    if (selection.empty()) return;
    auto* model = tree_->selectionModel();
    model->setCurrentIndex(selection.first().topLeft(), QItemSelectionModel::NoUpdate);
    model->select(selection, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
}

void SceneHierarchy::addAttachmentSelectionActions(QMenu& menu, const QTreeWidgetItem& object) {
    if (const auto* parent = object.parent()) {
        const auto id = parent->data(0, Qt::UserRole).toByteArray();
        if (!id.isEmpty()) menu.addAction(QStringLiteral("Select Parent"), this, [this, id] { selectObject(id); });
    }
    if (!object.childCount()) return;
    auto ids = matchingObjects(object);
    ids.removeAll(object.data(0, Qt::UserRole).toByteArray());
    const auto label = filter_->text().trimmed().isEmpty()
        ? QStringLiteral("Select Attached Objects (%1)") : QStringLiteral("Select Matching Attachments (%1)");
    auto* action = menu.addAction(label.arg(ids.size()), this, [this, ids] { selectMatches(ids); });
    action->setEnabled(!ids.isEmpty());
}

void SceneHierarchy::addBranchSelectionAction(QMenu& menu, const QTreeWidgetItem& branch) {
    const auto ids = matchingObjects(branch);
    const auto label = filter_->text().trimmed().isEmpty()
        ? QStringLiteral("Select Contents (%1)") : QStringLiteral("Select Matching Contents (%1)");
    auto* action = menu.addAction(label.arg(ids.size()), this, [this, ids] { selectMatches(ids); });
    action->setEnabled(!ids.isEmpty());
}

void SceneHierarchy::rebuildObjects() {
    objects_.clear();
    folders_.clear();
    folders_.insert(QString{}, root_);
    const auto count = runtime_.layoutObjectCount();
    QList<QTreeWidgetItem*> ordered;
    for (std::size_t index = 0; index < count; ++index) {
        const auto object = runtime_.layoutObject(index);
        if (!object.stableId || !*object.stableId || objects_.contains(QByteArray(object.stableId))) {
            continue;
        }
        auto* item = new HierarchyItem;
        item->setData(0, Qt::UserRole, QString::fromUtf8(object.stableId));
        item->setData(0, kFolderPathRole, categoryPath(object));
        item->setData(0, kLayoutIndexRole, static_cast<qulonglong>(index));
        updateObject(*item, object);
        ordered.push_back(item);
        objects_.insert(QByteArray(object.stableId), item);
        if (parentLookup_) item->setData(0, kParentIdRole, parentLookup_(object.stableId));
    }
    const auto declaredParent = [this](const QTreeWidgetItem& item) {
        return objects_.value(item.data(0, kParentIdRole).toByteArray());
    };
    for (auto* item : ordered) {
        auto* parent = declaredParent(*item);
        QSet<const QTreeWidgetItem*> visited{item};
        for (auto* ancestor = parent; ancestor; ancestor = declaredParent(*ancestor)) {
            if (visited.contains(ancestor)) {
                parent = nullptr;
                break;
            }
            visited.insert(ancestor);
        }
        if (!parent) parent = folder(item->data(0, kFolderPathRole).toString());
        parent->addChild(item);
    }
    tree_->sortItems(0, Qt::AscendingOrder);
}

QTreeWidgetItem* SceneHierarchy::folder(const QString& path) {
    if (auto* item = folders_.value(path)) {
        return item;
    }
    const auto slash = path.lastIndexOf(u'/');
    const auto parent = slash < 0 ? QString{} : path.left(slash);
    const auto name = path.mid(slash + 1);
    auto* item = new HierarchyItem(folder(parent), {name, QStringLiteral("Folder")});
    item->setIcon(0, workspaceIcon(WorkspaceIcon::TreeFolder));
    item->setData(0, kSortNameRole, name.toCaseFolded());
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
    auto query = filter_->text().trimmed();
    const bool typeOnly = query.startsWith(u"type:", Qt::CaseInsensitive);
    if (typeOnly) query = query.mid(5).trimmed();
    filterBranch(*root_, query, false, typeOnly);
    if (tree_->currentItem() != selected) {
        tree_->setCurrentItem(selected, 0, QItemSelectionModel::NoUpdate);
    }
}

bool SceneHierarchy::filterBranch(QTreeWidgetItem& item, const QString& query, bool ancestorMatches, bool typeOnly) {
    const auto searchText = typeOnly ? item.text(1) : item.data(0, kSearchTextRole).toString();
    const bool matches = ancestorMatches || query.isEmpty()
        || (&item != root_ && searchText.contains(query, Qt::CaseInsensitive));
    // A parent may be visible solely to give a matching child context.
    item.setData(0, kMatchesFilterRole, matches);
    bool childMatches = false;
    for (int index = 0; index < item.childCount(); ++index) {
        childMatches |= filterBranch(*item.child(index), query, !typeOnly && matches, typeOnly);
    }
    const bool visible = matches || childMatches || &item == root_;
    item.setHidden(!visible);
    if (item.childCount() > 0) {
        item.setExpanded(!query.isEmpty() || !collapsedBranches_.contains(branchKey(item)));
        updateFolderIcon(item);
    }
    return visible;
}

void SceneHierarchy::revealItem(QTreeWidgetItem& item) {
    if (item.isHidden()) {
        filter_->clear();
    }
    for (auto* parent = item.parent(); parent; parent = parent->parent()) {
        collapsedBranches_.remove(branchKey(*parent));
        parent->setExpanded(true);
        updateFolderIcon(*parent);
    }
}

void SceneHierarchy::setBranchesExpanded(bool expanded) {
    if (!root_) return;
    collapsedBranches_.clear();
    if (!expanded) {
        for (QTreeWidgetItemIterator it(root_); *it; ++it) {
            if (*it != root_ && (*it)->childCount() > 0) collapsedBranches_.insert(branchKey(**it));
        }
    }
    applyFilter();
}

void SceneHierarchy::rememberExpansion(QTreeWidgetItem& item, bool expanded) {
    updateFolderIcon(item);
    if (!filter_->text().trimmed().isEmpty()) {
        return;
    }
    const auto path = branchKey(item);
    if (expanded) {
        collapsedBranches_.remove(path);
    } else {
        collapsedBranches_.insert(path);
    }
}

} // namespace engine::editor::qt
