#include "QtPlaceActors.h"
#include "QtWorkspaceIcons.h"

#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMimeData>
#include <QSet>
#include <QSignalBlocker>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <algorithm>

namespace engine::editor::qt {
namespace {

constexpr auto kFavorites = "Favorites";
constexpr auto kRecent = "Recent";
constexpr auto kBasic = "Basic";
constexpr auto kAll = kEditorPlaceActorAllClasses;
constexpr int kRecentLimit = 20;

class ClassList final : public QTreeWidget {
public:
    using QTreeWidget::QTreeWidget;

protected:
    QStringList mimeTypes() const override { return {QString::fromLatin1(kPlaceActorDragMime)}; }
    QMimeData* mimeData(const QList<QTreeWidgetItem*>& items) const override {
        if (items.size() != 1) return nullptr;
        auto* mime = new QMimeData;
        mime->setData(QString::fromLatin1(kPlaceActorDragMime), items.front()->data(0, Qt::UserRole).toString().toUtf8());
        return mime;
    }
    Qt::DropActions supportedDropActions() const override { return Qt::CopyAction; }
};

} // namespace

PlaceActors::PlaceActors(PlaceActorHistory history, bool viewportDrop, QWidget* parent)
    : QWidget(parent), history_(std::move(history)), category_(QString::fromLatin1(kBasic)), viewportDrop_(viewportDrop) {
    setMinimumWidth(324);
    setAccessibleName(QStringLiteral("Place Actors"));
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(8, 8, 8, 6);
    layout->setSpacing(6);

    search_ = new QLineEdit(this);
    search_->setObjectName(QStringLiteral("PlaceActorSearch"));
    search_->setAccessibleName(QStringLiteral("Search actor classes"));
    search_->setPlaceholderText(QStringLiteral("Search Classes"));
    search_->setClearButtonEnabled(true);
    layout->addWidget(search_);

    auto* body = new QHBoxLayout;
    body->setSpacing(6);
    categories_ = new QListWidget(this);
    categories_->setObjectName(QStringLiteral("PlaceActorCategories"));
    categories_->setAccessibleName(QStringLiteral("Actor categories"));
    categories_->setFixedWidth(126);
    categories_->setIconSize(QSize(17, 17));
    categories_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    categories_->setTextElideMode(Qt::ElideRight);
    body->addWidget(categories_);

    classes_ = new ClassList(this);
    classes_->setObjectName(QStringLiteral("PlaceActorClasses"));
    classes_->setAccessibleName(QStringLiteral("Placeable actor classes"));
    classes_->setColumnCount(2);
    classes_->setHeaderLabels({QStringLiteral("Class"), QStringLiteral("★")});
    classes_->headerItem()->setToolTip(1, QStringLiteral("Toggle favorite"));
    classes_->header()->setStretchLastSection(false);
    classes_->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    classes_->header()->setSectionResizeMode(1, QHeaderView::Fixed);
    classes_->header()->resizeSection(1, 25);
    classes_->setRootIsDecorated(false);
    classes_->setItemsExpandable(false);
    classes_->setAlternatingRowColors(true);
    classes_->setIconSize(QSize(18, 18));
    classes_->setDragDropMode(viewportDrop_ ? QAbstractItemView::DragOnly : QAbstractItemView::NoDragDrop);
    classes_->setDefaultDropAction(Qt::CopyAction);
    classes_->setContextMenuPolicy(Qt::CustomContextMenu);
    body->addWidget(classes_, 1);
    layout->addLayout(body, 1);

    status_ = new QLabel(this);
    status_->setWordWrap(true);
    layout->addWidget(status_);
    connect(search_, &QLineEdit::textChanged, this, [this] { refreshClasses(); });
    connect(categories_, &QListWidget::currentItemChanged, this, [this](const QListWidgetItem* category) {
        if (!category) return;
        category_ = category->data(Qt::UserRole).toString();
        const QSignalBlocker block(search_);
        search_->clear();
        refreshClasses();
    });
    connect(classes_, &QTreeWidget::itemActivated, this, [this](QTreeWidgetItem* row, int column) {
        if (sceneEditing_ && column == 0 && onPlace) onPlace(row->data(0, Qt::UserRole).toString());
    });
    connect(classes_, &QTreeWidget::itemClicked, this, [this](QTreeWidgetItem* row, int column) {
        if (column == 1) toggleFavorite(row->data(0, Qt::UserRole).toString());
    });
    connect(classes_, &QTreeWidget::customContextMenuRequested, this, [this](const QPoint& at) {
        const auto* row = classes_->itemAt(at);
        if (!row) return;
        const auto id = row->data(0, Qt::UserRole).toString();
        QMenu menu(classes_);
        auto* place = menu.addAction(QStringLiteral("Place in Scene"));
        place->setEnabled(sceneEditing_);
        auto* favorite = menu.addAction(history_.favorites.contains(id)
            ? QStringLiteral("Remove from Favorites") : QStringLiteral("Add to Favorites"));
        const auto* chosen = menu.exec(classes_->viewport()->mapToGlobal(at));
        if (chosen == favorite) toggleFavorite(id);
        if (chosen == place && sceneEditing_ && onPlace) onPlace(id);
    });
    refreshCategories();
    refreshClasses();
}

void PlaceActors::setCatalog(EditorPlaceActorCatalog catalog) {
    std::vector<Entry> entries;
    for (std::size_t i = 0; catalog.data && i < catalog.size; ++i) {
        const auto& row = catalog.data[i];
        if (row.id && *row.id && row.name && *row.name && row.category && *row.category) {
            entries.push_back({QString::fromUtf8(row.id), QString::fromUtf8(row.name), QString::fromUtf8(row.category)});
        }
    }
    if (entries == catalog_) return;
    catalog_ = std::move(entries);
    refreshCategories();
    refreshClasses();
}

void PlaceActors::setSceneEditing(bool enabled) {
    if (sceneEditing_ == enabled) return;
    sceneEditing_ = enabled;
    refreshClasses();
}

void PlaceActors::recordPlacement(const QString& id) {
    history_.recent.removeAll(id);
    history_.recent.prepend(id);
    if (history_.recent.size() > kRecentLimit) history_.recent.resize(kRecentLimit);
    if (onHistoryChanged) onHistoryChanged(history_);
    if (category_ == QString::fromLatin1(kRecent) && search_->text().trimmed().isEmpty()) refreshClasses();
}

void PlaceActors::toggleFavorite(const QString& id) {
    if (!history_.favorites.removeAll(id)) history_.favorites.append(id);
    if (onHistoryChanged) onHistoryChanged(history_);
    refreshClasses();
}

qsizetype PlaceActors::classCount() const {
    QSet<QString> ids;
    for (const auto& entry : catalog_) ids.insert(entry.id);
    return ids.size();
}

void PlaceActors::refreshCategories() {
    const QSignalBlocker block(categories_);
    categories_->clear();
    QStringList actual;
    for (const auto& entry : catalog_) {
        if (!actual.contains(entry.category)) actual.append(entry.category);
    }
    actual.removeAll(QString::fromLatin1(kAll));
    using Icon = WorkspaceIcon;
    const std::pair<const char*, Icon> categories[]{
        {kBasic, Icon::Actor}, {"Lights", Icon::PointLight}, {"Shapes", Icon::Shapes},
        {"Cinematics", Icon::Camera}, {"Media", Icon::Media}, {"Visual Effects", Icon::Effect},
        {"Volumes", Icon::Volume}, {"Audio", Icon::Audio}, {"Props", Icon::Model}, {"Prefabs", Icon::Folder}
    };
    const auto add = [this](const QString& name, Icon icon, const QString& label = {}) {
        auto* item = new QListWidgetItem(workspaceIcon(icon), label.isEmpty() ? name : label, categories_);
        item->setData(Qt::UserRole, name);
        item->setToolTip(name);
        item->setSizeHint(QSize(0, 28));
        if (name == category_) categories_->setCurrentItem(item);
    };
    add(QString::fromLatin1(kFavorites), Icon::Favorite);
    add(QString::fromLatin1(kRecent), Icon::Recent);
    for (const auto& [key, icon] : categories) {
        const auto name = QString::fromLatin1(key);
        if (actual.removeAll(name)) {
            add(name, icon, name == QStringLiteral("Cinematics") ? QStringLiteral("Cine") : QString{});
        }
    }
    actual.sort(Qt::CaseInsensitive);
    for (const auto& name : actual) add(name, Icon::Folder);
    add(QString::fromLatin1(kAll), Icon::ClassCatalog);
    if (catalog_.empty()) return;
    if (!categories_->currentItem()) {
        categories_->setCurrentRow(categories_->count() > 3 ? 2 : categories_->count() - 1);
        category_ = categories_->currentItem()->data(Qt::UserRole).toString();
    }
}

void PlaceActors::refreshClasses() {
    const auto selected = classes_->currentItem() ? classes_->currentItem()->data(0, Qt::UserRole).toString() : QString{};
    const auto words = search_->text().simplified().split(u' ', Qt::SkipEmptyParts);
    const bool searching = !words.empty();
    const bool recent = !searching && category_ == QString::fromLatin1(kRecent);
    const bool favorites = !searching && category_ == QString::fromLatin1(kFavorites);
    const bool all = !searching && category_ == QString::fromLatin1(kAll);
    std::vector<const Entry*> rows;
    QSet<QString> shown;
    for (const auto& entry : catalog_) {
        const auto searchable = entry.name + u' ' + entry.category + u' ' + entry.id;
        const bool matches = searching ? std::ranges::all_of(words, [&](const QString& word) {
            return searchable.contains(word, Qt::CaseInsensitive);
        }) : all || (recent && history_.recent.contains(entry.id)) ||
            (favorites && history_.favorites.contains(entry.id)) || entry.category == category_;
        if (!matches || shown.contains(entry.id)) continue;
        shown.insert(entry.id);
        rows.push_back(&entry);
    }
    std::ranges::stable_sort(rows, [&](const Entry* a, const Entry* b) {
        return recent ? history_.recent.indexOf(a->id) < history_.recent.indexOf(b->id)
                      : a->name.compare(b->name, Qt::CaseInsensitive) < 0;
    });
    classes_->clear();
    classes_->setEnabled(sceneEditing_);
    for (const auto* entry : rows) {
        const bool pinned = history_.favorites.contains(entry->id);
        auto* item = new QTreeWidgetItem(classes_, {entry->name, pinned ? QStringLiteral("★") : QStringLiteral("☆")});
        item->setData(0, Qt::UserRole, entry->id);
        const auto fallback = entry->category == QStringLiteral("Shapes")
            ? WorkspaceIcon::Shapes : outlinerIconKind(entry->name);
        auto icon = primitiveIconKind(entry->id, fallback);
        if (entry->name.contains(QStringLiteral("Sign"), Qt::CaseInsensitive)) icon = WorkspaceIcon::Sign;
        if (icon == WorkspaceIcon::Actor &&
            (entry->id.startsWith(QStringLiteral("prefab/")) || entry->category == QStringLiteral("Prefabs"))) {
            icon = WorkspaceIcon::Model;
        }
        item->setIcon(0, workspaceIcon(icon));
        item->setTextAlignment(1, Qt::AlignCenter);
        item->setToolTip(0, entry->name + QStringLiteral(" / ") + entry->category);
        item->setToolTip(1, pinned ? QStringLiteral("Remove from Favorites") : QStringLiteral("Add to Favorites"));
        item->setSizeHint(0, QSize(0, 28));
        item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsDragEnabled);
        if (entry->id == selected) classes_->setCurrentItem(item);
    }
    if (!sceneEditing_) status_->setText(QStringLiteral("Return to Scene to place actors."));
    else if (catalog_.empty()) status_->setText(QStringLiteral("This scene has no placeable actor classes."));
    else if (rows.empty() && searching) status_->setText(QStringLiteral("No matching actor classes."));
    else if (rows.empty() && favorites) status_->setText(QStringLiteral("Click a class star to add a favorite."));
    else if (rows.empty() && recent) status_->setText(QStringLiteral("Placed classes will appear here."));
    else status_->setText(viewportDrop_ ? QStringLiteral("Drag into Scene or double-click to place.")
                                         : QStringLiteral("Double-click a class to place it."));
}

} // namespace engine::editor::qt
