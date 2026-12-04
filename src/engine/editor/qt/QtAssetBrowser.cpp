#include "QtAssetBrowser.h"
#include "QtAssetThumbnail.h"
#include "QtProjectWindow.h"
#include "QtWorkspaceIcons.h"

#include "engine/editor/EditorAssetBrowser.h"

#include <nlohmann/json.hpp>
#include <QApplication>
#include <QCache>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QDockWidget>
#include <QDrag>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QMenu>
#include <QMimeData>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSplitter>
#include <QStackedWidget>
#include <QStatusBar>
#include <QStyle>
#include <QStyledItemDelegate>
#include <QTabBar>
#include <QTabWidget>
#include <QThread>
#include <QTimer>
#include <QToolButton>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <cstdint>
#include <memory>
#include <optional>
#include <utility>

namespace engine::editor::qt {
namespace {

struct PackageFile {
    QString name;
    QString status;
    QString hash;
    QString size;
    QString note;
};

struct CookedInspection {
    QString text;
    std::vector<PackageFile> files;
};

template<typename View>
class AssetResults final : public View {
public:
    AssetResults(QWidget* parent, std::function<QByteArray()> currentPlaceableId)
        : View(parent), currentPlaceableId_(std::move(currentPlaceableId)) {}

private:
    void startDrag(Qt::DropActions actions) override {
        const auto id = currentPlaceableId_();
        if (id.isEmpty() || !actions.testFlag(Qt::CopyAction)) {
            return;
        }
        auto* mime = new QMimeData;
        mime->setData(QString::fromLatin1(kSceneAssetDragMime), id);
        auto* drag = new QDrag(this);
        drag->setMimeData(mime);
        drag->exec(Qt::CopyAction);
    }

    std::function<QByteArray()> currentPlaceableId_;
};

class AssetTileDelegate final : public QStyledItemDelegate {
public:
    AssetTileDelegate(QListView& view, std::function<QImage(const QModelIndex&)> thumbnail)
        : QStyledItemDelegate(&view), view_(view), thumbnail_(std::move(thumbnail)) {}

    QSize sizeHint(const QStyleOptionViewItem&, const QModelIndex&) const override { return view_.gridSize(); }

    void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override {
        const auto tile = option.rect.adjusted(4, 4, -4, -4);
        const bool selected = option.state.testFlag(QStyle::State_Selected);
        const auto text = option.palette.color(selected ? QPalette::HighlightedText : QPalette::Text);
        const auto panel = option.palette.color(selected ? QPalette::Highlight : QPalette::Window);
        auto border = selected ? panel : text;
        if (!selected) border.setAlpha(50);
        const int textHeight = option.fontMetrics.height();
        const int previewHeight = std::max(0, tile.height() - 2 * textHeight - 12);
        const QRect preview(tile.x() + 4, tile.y() + 4, tile.width() - 8, previewHeight);
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing);
        painter->setPen(border);
        painter->setBrush(panel);
        painter->drawRoundedRect(tile, 5, 5);
        painter->setPen(Qt::NoPen);
        painter->setBrush(option.palette.color(QPalette::Base));
        painter->drawRoundedRect(preview, 3, 3);
        if (const auto image = thumbnail_(index); !image.isNull()) {
            const auto size = image.size().scaled(preview.size() - QSize(2, 2), Qt::KeepAspectRatio);
            QRect target(QPoint{}, size);
            target.moveCenter(preview.center());
            painter->setRenderHint(QPainter::SmoothPixmapTransform);
            painter->drawImage(target, image);
        } else {
            const auto icon = qvariant_cast<QIcon>(index.data(Qt::DecorationRole));
            const int extent = preview.height() / 2;
            QRect target(QPoint{}, QSize(extent, extent));
            target.moveCenter(preview.center());
            icon.paint(painter, target);
        }
        auto line = QRect(tile.x() + 7, preview.bottom() + 4, tile.width() - 14, textHeight);
        painter->setPen(text);
        painter->drawText(line, Qt::AlignVCenter, option.fontMetrics.elidedText(index.data().toString(), Qt::ElideRight, line.width()));
        line.translate(0, textHeight);
        auto secondary = text;
        secondary.setAlpha(175);
        painter->setPen(secondary);
        painter->drawText(line, Qt::AlignVCenter, option.fontMetrics.elidedText(
            index.siblingAtColumn(1).data().toString(), Qt::ElideRight, line.width()));
        if (option.state.testFlag(QStyle::State_HasFocus)) {
            painter->setPen(QPen(text, 1, Qt::DotLine));
            painter->setBrush(Qt::NoBrush);
            painter->drawRoundedRect(tile.adjusted(2, 2, -2, -2), 3, 3);
        }
        painter->restore();
    }

private:
    QListView& view_;
    std::function<QImage(const QModelIndex&)> thumbnail_;
};

bool isInspectable(const WorkspaceAsset& asset) {
    return !asset.projectRuntimeAsset && (asset.path.ends_with(".phlo") || asset.path.ends_with(".phscene"));
}

void appendPackageFiles(std::vector<PackageFile>& out, const nlohmann::json& entries, bool packed) {
    for (const auto& entry : entries) {
        const auto name = QString::fromStdString(entry.at(packed ? "path" : "id").get<std::string>());
        auto status = packed ? QStringLiteral("Packed") : entry.at("required").get<bool>()
            ? QStringLiteral("Required") : QStringLiteral("Optional");
        const auto check = entry.value("status", std::string{});
        if (check == "verified") status += QStringLiteral(" · Verified");
        if (check == "unavailable") status += QStringLiteral(" · Unavailable");
        auto note = entry.value("diagnostic", std::string{});
        if (note.empty()) note = entry.value("project_path", std::string{});
        out.push_back({name, status,
            QString::fromStdString(entry.at(packed ? "content_hash" : "expected_content_hash").get<std::string>()),
            entry.contains("bytes") ? QString::number(entry.at("bytes").get<qulonglong>()) : QString{},
            QString::fromStdString(note)});
    }
}

class AssetBrowser final : public QWidget {
public:
    AssetBrowser(ProjectWindow& window, const IEditorProjectRuntime& runtime, const ProjectDescriptor& descriptor,
                 std::filesystem::path projectRoot, std::function<void(const WorkspaceAsset&)> preview,
                 std::function<void(const WorkspaceAsset&)> place, bool viewportPlacement, QWidget* parent)
        : QWidget(parent), window_(window), runtime_(runtime), descriptor_(descriptor), projectRoot_(std::move(projectRoot)),
          preview_(std::move(preview)), place_(std::move(place)), viewportPlacement_(viewportPlacement) {
        auto* layout = new QVBoxLayout(this);
        auto* filters = new QHBoxLayout;
        search_ = new QLineEdit(this);
        setFocusProxy(search_);
        search_->setPlaceholderText(QStringLiteral("Search assets"));
        search_->setAccessibleName(QStringLiteral("Search assets"));
        search_->setClearButtonEnabled(true);
        filters->addWidget(search_, 1);
        source_ = new QComboBox(this);
        source_->setAccessibleName(QStringLiteral("Asset source"));
        source_->addItem(QStringLiteral("All sources"), static_cast<int>(AssetBrowserSource::All));
        source_->addItem(QStringLiteral("Cooked files"), static_cast<int>(AssetBrowserSource::Cooked));
        source_->addItem(QStringLiteral("Project assets"), static_cast<int>(AssetBrowserSource::Project));
        filters->addWidget(source_);
        use_ = new QComboBox(this);
        use_->setAccessibleName(QStringLiteral("Asset use"));
        use_->addItem(QStringLiteral("All uses"), static_cast<int>(AssetBrowserUse::All));
        use_->addItem(QStringLiteral("3D preview"), static_cast<int>(AssetBrowserUse::Previewable));
        use_->addItem(QStringLiteral("Placeable"), static_cast<int>(AssetBrowserUse::Placeable));
        filters->addWidget(use_);
        display_ = new QComboBox(this);
        display_->setObjectName(QStringLiteral("AssetCatalogDisplay"));
        display_->setAccessibleName(QStringLiteral("Asset display mode"));
        display_->addItems({QStringLiteral("Tiles"), QStringLiteral("List")});
        filters->addWidget(display_);
        tileSize_ = new QComboBox(this);
        tileSize_->setObjectName(QStringLiteral("AssetCatalogTileSize"));
        tileSize_->setAccessibleName(QStringLiteral("Asset tile size"));
        tileSize_->addItem(QStringLiteral("Small"), 106);
        tileSize_->addItem(QStringLiteral("Medium"), 136);
        tileSize_->addItem(QStringLiteral("Large"), 174);
        tileSize_->setCurrentIndex(1);
        filters->addWidget(tileSize_);
        refresh_ = new QPushButton(QStringLiteral("Refresh"), this);
        refresh_->setObjectName(QStringLiteral("RefreshAssetCatalog"));
        filters->addWidget(refresh_);
        layout->addLayout(filters);

        breadcrumbs_ = new QHBoxLayout;
        layout->addLayout(breadcrumbs_);
        auto* body = new QSplitter(Qt::Horizontal, this);
        body->setChildrenCollapsible(false);
        folders_ = new QTreeWidget(body);
        folders_->setObjectName(QStringLiteral("AssetCatalogFolders"));
        folders_->setAccessibleName(QStringLiteral("Asset folders"));
        folders_->setHeaderHidden(true);
        folders_->setUniformRowHeights(true);
        folders_->setMinimumWidth(116);
        body->addWidget(folders_);
        auto* views = new QStackedWidget(body);
        views->setMinimumWidth(112);
        const auto placeableId = [this] {
            const auto* asset = assetFor(results_->currentItem());
            return placementEnabled_ && asset && asset->sceneInstantiable ? QByteArray::fromStdString(asset->id) : QByteArray{};
        };
        results_ = new AssetResults<QTreeWidget>(views, placeableId);
        results_->setDragDropMode(viewportPlacement_ ? QAbstractItemView::DragOnly : QAbstractItemView::NoDragDrop);
        results_->setObjectName(QStringLiteral("AssetCatalogResults"));
        results_->setHeaderLabels({QStringLiteral("Asset"), QStringLiteral("Type")});
        results_->setAccessibleName(QStringLiteral("Assets"));
        results_->setRootIsDecorated(false);
        results_->setUniformRowHeights(true);
        results_->header()->setStretchLastSection(false);
        results_->header()->setSectionResizeMode(0, QHeaderView::Stretch);
        results_->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
        results_->setContextMenuPolicy(Qt::CustomContextMenu);
        tiles_ = new AssetResults<QListView>(views, placeableId);
        tiles_->setObjectName(QStringLiteral("AssetCatalogTiles"));
        tiles_->setAccessibleName(QStringLiteral("Asset tiles"));
        tiles_->setModel(results_->model());
        tiles_->setSelectionModel(results_->selectionModel());
        tiles_->setViewMode(QListView::IconMode);
        tiles_->setMovement(QListView::Static);
        tiles_->setResizeMode(QListView::Adjust);
        tiles_->setWrapping(true);
        tiles_->setUniformItemSizes(true);
        tiles_->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
        tiles_->setDragDropMode(viewportPlacement_ ? QAbstractItemView::DragOnly : QAbstractItemView::NoDragDrop);
        tiles_->setContextMenuPolicy(Qt::CustomContextMenu);
        tiles_->setItemDelegate(new AssetTileDelegate(*tiles_, [this](const QModelIndex& index) { return thumbnail(index); }));
        views->addWidget(tiles_);
        views->addWidget(results_);
        body->addWidget(views);
        resizeTiles();

        auto* detailPanel = new QWidget(body);
        auto* details = new QVBoxLayout(detailPanel);
        details->setContentsMargins(4, 0, 0, 0);
        detailTabs_ = new QTabWidget(detailPanel);
        detailTabs_->tabBar()->setStyleSheet(QStringLiteral(
            "QTabBar::tab { background: palette(window); color: palette(window-text);"
            " padding: 3px 8px; border: 1px solid palette(mid); }"
            "QTabBar::tab:selected { background: palette(base); border-bottom: 2px solid palette(highlight); }"
            "QTabBar::tab:focus { border: 1px solid palette(highlight); }"));
        details_ = new QPlainTextEdit(detailTabs_);
        details_->setAccessibleName(QStringLiteral("Asset details"));
        details_->setReadOnly(true);
        detailTabs_->addTab(details_, QStringLiteral("Details"));
        auto* package = new QWidget(detailTabs_);
        auto* packageLayout = new QVBoxLayout(package);
        packageLayout->setContentsMargins(0, 0, 0, 0);
        packageFiles_ = new QTreeWidget(package);
        packageFiles_->setObjectName(QStringLiteral("CookedPackageFiles"));
        packageFiles_->setAccessibleName(QStringLiteral("Cooked files and dependencies"));
        packageFiles_->setHeaderLabels({QStringLiteral("File"), QStringLiteral("Status"),
            QStringLiteral("Bytes"), QStringLiteral("Hash")});
        packageFiles_->setRootIsDecorated(false);
        packageFiles_->setUniformRowHeights(true);
        auto* header = packageFiles_->header();
        header->setStretchLastSection(false);
        header->setSectionResizeMode(0, QHeaderView::Stretch);
        header->setSectionResizeMode(1, QHeaderView::ResizeToContents);
        header->setSectionResizeMode(2, QHeaderView::ResizeToContents);
        header->resizeSection(3, 113);
        packageLayout->addWidget(packageFiles_, 1);
        packageNote_ = new QLabel(package);
        packageNote_->setWordWrap(true);
        packageNote_->setTextFormat(Qt::PlainText);
        packageNote_->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
        packageNote_->setStyleSheet(QStringLiteral("QLabel { background: palette(base); color: palette(text); padding: 3px; }"));
        packageNote_->hide();
        packageLayout->addWidget(packageNote_);
        detailTabs_->addTab(package, QStringLiteral("Package Contents"));
        detailTabs_->setTabVisible(1, false);
        detailTabs_->tabBar()->hide();
        details->addWidget(detailTabs_, 1);
        auto* actions = new QHBoxLayout;
        inspectButton_ = new QPushButton(QStringLiteral("Inspect Cooked File"), this);
        inspectButton_->setObjectName(QStringLiteral("InspectCookedAsset"));
        previewButton_ = new QPushButton(QStringLiteral("Preview"), this);
        addButton_ = new QPushButton(QStringLiteral("Add to Scene"), this);
        favorite_ = new QPushButton(QStringLiteral("Favorite"), this);
        favorite_->setObjectName(QStringLiteral("FavoriteAsset"));
        favorite_->setCheckable(true);
        actions->addWidget(previewButton_);
        actions->addWidget(addButton_);
        actions->addWidget(inspectButton_);
        actions->addWidget(favorite_);
        actions->addStretch();
        details->addLayout(actions);
        body->addWidget(detailPanel);
        body->setStretchFactor(1, 1);
        body->setSizes({183, 550, 350});
        layout->addWidget(body, 1);

        matches_ = new QLabel(this);
        auto* footer = new QHBoxLayout;
        footer->addWidget(matches_, 1);
        favoritesOnly_ = new QCheckBox(QStringLiteral("Favorites only"), this);
        favoritesOnly_->setObjectName(QStringLiteral("FavoriteAssetsOnly"));
        footer->addWidget(favoritesOnly_);
        layout->addLayout(footer);

        connect(refresh_, &QPushButton::clicked, this, &AssetBrowser::rescan);
        connect(search_, &QLineEdit::textChanged, this, &AssetBrowser::filter);
        connect(folders_, &QTreeWidget::currentItemChanged, this, [this](const QTreeWidgetItem* item) {
            if (!item) return;
            category_ = item->data(0, Qt::UserRole).toString();
            rebuildBreadcrumbs();
            filter();
        });
        connect(display_, &QComboBox::currentIndexChanged, this, [this, views](int index) {
            views->setCurrentIndex(index);
            tileSize_->setEnabled(index == 0);
            auto* view = index == 0 ? static_cast<QAbstractItemView*>(tiles_) : results_;
            if (view->currentIndex().isValid()) view->scrollTo(view->currentIndex());
            view->setFocus();
        });
        connect(tileSize_, &QComboBox::currentIndexChanged, this, &AssetBrowser::resizeTiles);
        connect(source_, &QComboBox::currentIndexChanged, this, &AssetBrowser::filter);
        connect(use_, &QComboBox::currentIndexChanged, this, &AssetBrowser::filter);
        connect(favoritesOnly_, &QCheckBox::toggled, this, &AssetBrowser::filter);
        connect(favorite_, &QPushButton::clicked, this, &AssetBrowser::setFavorite);
        connect(results_, &QTreeWidget::currentItemChanged, this, &AssetBrowser::showDetails);
        connect(packageFiles_, &QTreeWidget::currentItemChanged, this, [this](const QTreeWidgetItem* selected) {
            packageNote_->setText(selected ? selected->toolTip(1) : QString{});
            packageNote_->setVisible(!packageNote_->text().isEmpty());
        });
        connect(results_, &QTreeWidget::itemActivated, this, [this](QTreeWidgetItem* item) { previewItem(assetFor(item)); });
        connect(tiles_, &QListView::activated, this, [this](const QModelIndex& index) { previewItem(assetFor(index)); });
        for (auto* view : {static_cast<QAbstractItemView*>(results_), static_cast<QAbstractItemView*>(tiles_)}) {
            connect(view, &QWidget::customContextMenuRequested, this, [this, view](const QPoint& position) {
                showContextMenu(assetFor(view->indexAt(position)), *view, position);
            });
        }
        connect(previewButton_, &QPushButton::clicked, this, [this] { previewItem(assetFor(results_->currentItem())); });
        connect(inspectButton_, &QPushButton::clicked, this, &AssetBrowser::inspectCookedFile);
        connect(addButton_, &QPushButton::clicked, this, [this] {
            if (const auto* asset = assetFor(results_->currentItem()); placementEnabled_ && asset && asset->sceneInstantiable) {
                place_(*asset);
            }
        });
        reload(discoverCookedAssets(projectRoot_, descriptor_));
    }

    void reload(std::optional<std::vector<WorkspaceAsset>> cookedAssets = std::nullopt) {
        const auto selectedId = currentAssetId();
        ++catalogRevision_;
        inspectedId_.clear();
        inspection_ = {};
        {
            const QSignalBlocker blockResults(results_);
            results_->clear();
        }
        if (cookedAssets) {
            assets_ = std::move(*cookedAssets);
            thumbnails_.clear();
            ++thumbnailRevision_;
        } else {
            std::erase_if(assets_, [](const WorkspaceAsset& asset) { return asset.projectRuntimeAsset; });
        }
        appendProjectAssets(runtime_, assets_);
        addButton_->setVisible(std::ranges::any_of(assets_, &WorkspaceAsset::sceneInstantiable));
        inspectButton_->setVisible(std::ranges::any_of(assets_, isInspectable));
        rebuildFolders();
        showFilteredAssets(selectedId);
    }

    void rescan() {
        if (scanning_) {
            rescanRequested_ = true;
            return;
        }
        scanning_ = true;
        refresh_->setEnabled(false);
        refresh_->setText(QStringLiteral("Refreshing…"));
        struct ScanResult {
            std::vector<WorkspaceAsset> assets;
            QString error;
        };
        auto result = std::make_shared<ScanResult>();
        auto* worker = QThread::create([root = projectRoot_, descriptor = descriptor_, result] {
            try {
                result->assets = discoverCookedAssets(root, descriptor);
            } catch (const std::exception& error) {
                result->error = QString::fromUtf8(error.what());
            }
        });
        connect(worker, &QThread::finished, this, [this, result] {
            scanning_ = false;
            refresh_->setText(QStringLiteral("Refresh"));
            refresh_->setEnabled(true);
            if (result->error.isEmpty()) {
                reload(std::move(result->assets));
            } else {
                window_.statusBar()->showMessage(QStringLiteral("Could not refresh cooked assets. %1").arg(result->error), 8000);
            }
            if (std::exchange(rescanRequested_, false)) {
                rescan();
            }
        });
        connect(worker, &QThread::finished, worker, &QObject::deleteLater);
        worker->start();
    }

    void setPlacementEnabled(bool enabled) {
        placementEnabled_ = enabled;
        updatePlacementButton(assetFor(results_->currentItem()));
    }

    std::span<const WorkspaceAsset> assets() const { return assets_; }

private:
    const WorkspaceAsset* assetFor(const QTreeWidgetItem* item) const {
        return item ? &assets_[static_cast<std::size_t>(item->data(0, Qt::UserRole).toULongLong())] : nullptr;
    }

    const WorkspaceAsset* assetFor(const QModelIndex& item) const {
        return item.isValid() ? assetFor(results_->itemFromIndex(item)) : nullptr;
    }

    void resizeTiles() {
        const int width = tileSize_->currentData().toInt();
        tiles_->setGridSize(QSize(width, width - 5));
    }

    void rebuildFolders() {
        const QSignalBlocker block(folders_);
        QSet<QString> expanded;
        for (auto it = folderItems_.cbegin(); it != folderItems_.cend(); ++it) {
            if (it.value()->isExpanded()) expanded.insert(it.key());
        }
        folderItems_.clear();
        folders_->clear();
        auto* root = new QTreeWidgetItem(folders_, {QStringLiteral("All Assets")});
        root->setIcon(0, workspaceIcon(WorkspaceIcon::Folder));
        folderItems_.insert(QString{}, root);
        for (const auto& category : assetBrowserCategories(assets_)) {
            const auto path = QString::fromStdString(category.path);
            auto* item = new QTreeWidgetItem(folderItems_.value(QString::fromStdString(category.parent), root),
                                             {QString::fromStdString(category.label)});
            item->setIcon(0, workspaceIcon(WorkspaceIcon::Folder));
            item->setData(0, Qt::UserRole, path);
            item->setToolTip(0, path);
            folderItems_.insert(path, item);
            item->setExpanded(expanded.contains(path));
        }
        if (!folderItems_.contains(category_)) category_.clear();
        auto* current = folderItems_.value(category_, root);
        for (auto* parent = current->parent(); parent; parent = parent->parent()) parent->setExpanded(true);
        root->setExpanded(true);
        folders_->setCurrentItem(current);
        rebuildBreadcrumbs();
    }

    void rebuildBreadcrumbs() {
        while (auto* entry = breadcrumbs_->takeAt(0)) {
            if (auto* widget = entry->widget()) {
                widget->hide();
                widget->deleteLater();
            }
            delete entry;
        }
        const auto addCrumb = [this](const QString& label, const QString& path) {
            auto* crumb = new QToolButton(this);
            crumb->setText(label);
            crumb->setAutoRaise(true);
            crumb->setStyleSheet(QStringLiteral("QToolButton { color: palette(window-text); }"));
            crumb->setToolTip(path.isEmpty() ? label : path);
            connect(crumb, &QToolButton::clicked, this, [this, path] {
                if (auto* item = folderItems_.value(path)) folders_->setCurrentItem(item);
            });
            breadcrumbs_->addWidget(crumb);
        };
        addCrumb(QStringLiteral("All Assets"), {});
        QString path;
        for (const auto& part : category_.split(u'/', Qt::SkipEmptyParts)) {
            path = path.isEmpty() ? part : path + u'/' + part;
            breadcrumbs_->addWidget(new QLabel(QStringLiteral("/"), this));
            addCrumb(part, path);
        }
        breadcrumbs_->addStretch();
    }

    QImage thumbnail(const QModelIndex& index) {
        const auto* asset = assetFor(index);
        if (!asset) return {};
        const auto key = QString::fromStdString(asset->id);
        if (const auto* cached = thumbnails_.object(key)) return *cached;
        if (thumbnailBusy_) return {};
        thumbnailBusy_ = true;
        // Painting requests only visible assets. One worker at a time keeps catalog
        // changes responsive and avoids starting a renderer for each tile.
        QTimer::singleShot(0, this, [this, asset = *asset, key, revision = thumbnailRevision_] {
            if (revision != thumbnailRevision_) {
                thumbnailBusy_ = false;
                tiles_->viewport()->update();
                return;
            }
            auto result = std::make_shared<QImage>();
            auto* worker = QThread::create([root = projectRoot_, asset, result] {
                try {
                    *result = loadAssetThumbnail(root, asset);
                } catch (const std::exception&) {
                    // The type icon is the fallback for unreadable preview files.
                }
            });
            connect(worker, &QThread::finished, this, [this, result, key, revision] {
                thumbnailBusy_ = false;
                if (revision == thumbnailRevision_) thumbnails_.insert(key, new QImage(*result));
                tiles_->viewport()->update();
            });
            connect(worker, &QThread::finished, worker, &QObject::deleteLater);
            worker->start(QThread::LowPriority);
        });
        return {};
    }

    void showContextMenu(const WorkspaceAsset* asset, QAbstractItemView& view, const QPoint& position) {
        if (!asset) return;
        const auto id = QString::fromStdString(asset->id);
        QMenu actions(&view);
        auto* copy = actions.addAction(QStringLiteral("Copy Asset ID"));
        if (actions.exec(view.viewport()->mapToGlobal(position)) == copy) QApplication::clipboard()->setText(id);
    }

    std::string currentAssetId() const {
        const auto* selected = assetFor(results_->currentItem());
        return selected ? selected->id : std::string{};
    }

    void filter() { showFilteredAssets(currentAssetId()); }

    void showFilteredAssets(std::string_view selectedId) {
        const QSignalBlocker block(results_);
        results_->clear();
        favorites_ = window_.favoriteAssets();
        auto indices = filterAssetBrowser(assets_, category_.toStdString(),
            search_->text().trimmed().toStdString(), 0,
            {static_cast<AssetBrowserSource>(source_->currentData().toInt()),
             static_cast<AssetBrowserUse>(use_->currentData().toInt())});
        if (favoritesOnly_->isChecked()) {
            std::erase_if(indices, [&](const auto index) { return !favorites_.contains(QString::fromStdString(assets_[index].id)); });
        }
        for (const auto index : indices) {
            const auto& asset = assets_[index];
            auto* item = new QTreeWidgetItem(results_, {
                QString::fromStdString(asset.displayName), QString::fromStdString(asset.typeName)
            });
            item->setData(0, Qt::UserRole, static_cast<qulonglong>(index));
            item->setIcon(0, workspaceIcon(workspaceIconKind(QString::fromStdString(asset.typeName))));
            item->setFlags(item->flags().setFlag(Qt::ItemIsDragEnabled, viewportPlacement_ && asset.sceneInstantiable));
            auto tip = QString::fromStdString(asset.displayName + "\n" + asset.path);
            if (viewportPlacement_ && asset.sceneInstantiable) tip += QStringLiteral("\nDrag into Scene to place.");
            item->setToolTip(0, tip);
            if (asset.id == selectedId && !selectedId.empty()) {
                results_->setCurrentItem(item);
            }
        }
        matches_->setText(assets_.empty() ? QStringLiteral("No project assets") : indices.empty()
            ? QStringLiteral("No assets match") : QStringLiteral("%1 of %2 assets").arg(indices.size()).arg(assets_.size()));
        showDetails();
    }

    void showDetails() {
        const auto* asset = assetFor(results_->currentItem());
        previewButton_->setEnabled(asset && asset->previewable3d);
        inspectButton_->setEnabled(!inspectionBusy_ && asset && isInspectable(*asset));
        favorite_->setEnabled(asset && !asset->id.empty());
        favorite_->setChecked(asset && favorites_.contains(QString::fromStdString(asset->id)));
        updatePlacementButton(asset);
        const bool inspected = asset && asset->id == inspectedId_;
        const bool hasPackageFiles = inspected && !inspection_.files.empty();
        detailTabs_->setTabVisible(1, hasPackageFiles);
        detailTabs_->tabBar()->setVisible(hasPackageFiles);
        if (hasPackageFiles && packageFiles_->topLevelItemCount() == 0) {
            for (const auto& file : inspection_.files) {
                const auto fileName = QFileInfo(file.name).fileName();
                auto* row = new QTreeWidgetItem(packageFiles_, {fileName, file.status, file.size, file.hash});
                row->setToolTip(0, file.name);
                row->setToolTip(1, file.note.isEmpty() && fileName != file.name ? file.name : file.note);
            }
        }
        if (!asset) {
            details_->setPlainText(QStringLiteral("Select an asset to see its details."));
            return;
        }
        auto text = QStringLiteral("%1\nAsset ID  %2\nCategory  %3")
            .arg(QString::fromStdString(asset->displayName), QString::fromStdString(asset->id),
                 QString::fromStdString(asset->category));
        for (const auto& property : asset->properties) {
            text += QStringLiteral("\n%1  %2").arg(QString::fromStdString(property.name), QString::fromStdString(property.value));
        }
        if (inspected) {
            text += QStringLiteral("\n\n") + inspection_.text;
        }
        details_->setPlainText(text);
    }

    void setFavorite(bool favorite) {
        const auto id = currentAssetId();
        if (window_.setAssetFavorite(QString::fromStdString(id), favorite)) {
            showFilteredAssets(id);
        } else {
            showDetails();
            window_.statusBar()->showMessage(QStringLiteral("The asset favorite could not be saved."), 5000);
        }
    }

    void inspectCookedFile() {
        const auto* selected = assetFor(results_->currentItem());
        if (inspectionBusy_ || !selected || !isInspectable(*selected)) {
            return;
        }
        inspectionBusy_ = true;
        inspectedId_ = selected->id;
        inspection_ = {QStringLiteral("Inspecting cooked file…"), {}};
        packageFiles_->clear();
        showDetails();

        auto result = std::make_shared<CookedInspection>();
        auto* worker = QThread::create([root = projectRoot_, asset = *selected, result] {
            try {
                const auto report = inspectWorkspaceAsset(root, asset);
                const bool archive = report.contains("cooked_archive");
                const auto& details = report.at(archive ? "cooked_archive" : "cooked_model");
                result->text = (archive ? QStringLiteral("Cooked archive\n") : QStringLiteral("Cooked model\n")) +
                    QString::fromStdString(details.dump(2));
                if (archive) {
                    appendPackageFiles(result->files, details.at("files"), true);
                    appendPackageFiles(result->files, details.at("declared_dependencies"), false);
                } else {
                    appendPackageFiles(result->files, details.at("dependencies"), false);
                    appendPackageFiles(result->files, details.at("material_references"), false);
                }
            } catch (const std::exception& error) {
                result->text = QStringLiteral("Cooked file inspection failed. %1").arg(QString::fromUtf8(error.what()));
                result->files.clear();
            }
        });
        connect(worker, &QThread::finished, this, [this, result, revision = catalogRevision_] {
            inspectionBusy_ = false;
            if (catalogRevision_ == revision) {
                inspection_ = std::move(*result);
            }
            showDetails();
            if (currentAssetId() == inspectedId_ && !inspection_.files.empty()) {
                detailTabs_->setCurrentIndex(1);
            }
        });
        connect(worker, &QThread::finished, worker, &QObject::deleteLater);
        worker->start();
    }

    void updatePlacementButton(const WorkspaceAsset* asset) {
        addButton_->setEnabled(placementEnabled_ && asset && asset->sceneInstantiable);
    }

    void previewItem(const WorkspaceAsset* asset) {
        if (asset && asset->previewable3d) {
            preview_(*asset);
        }
    }

    ProjectWindow& window_;
    const IEditorProjectRuntime& runtime_;
    const ProjectDescriptor& descriptor_;
    std::filesystem::path projectRoot_;
    std::function<void(const WorkspaceAsset&)> preview_;
    std::function<void(const WorkspaceAsset&)> place_;
    bool viewportPlacement_;
    std::vector<WorkspaceAsset> assets_;
    QLineEdit* search_ = nullptr;
    QString category_;
    QHash<QString, QTreeWidgetItem*> folderItems_;
    QTreeWidget* folders_ = nullptr;
    QHBoxLayout* breadcrumbs_ = nullptr;
    QComboBox* source_ = nullptr;
    QComboBox* use_ = nullptr;
    QComboBox* display_ = nullptr;
    QComboBox* tileSize_ = nullptr;
    QPushButton* refresh_ = nullptr;
    QTreeWidget* results_ = nullptr;
    QListView* tiles_ = nullptr;
    QTabWidget* detailTabs_ = nullptr;
    QPlainTextEdit* details_ = nullptr;
    QTreeWidget* packageFiles_ = nullptr;
    QLabel* packageNote_ = nullptr;
    QPushButton* inspectButton_ = nullptr;
    QPushButton* previewButton_ = nullptr;
    QPushButton* addButton_ = nullptr;
    QLabel* matches_ = nullptr;
    QPushButton* favorite_ = nullptr;
    QCheckBox* favoritesOnly_ = nullptr;
    QStringList favorites_;
    std::uint64_t catalogRevision_ = 0;
    std::uint64_t thumbnailRevision_ = 0;
    QCache<QString, QImage> thumbnails_{256};
    bool thumbnailBusy_ = false;
    std::string inspectedId_;
    CookedInspection inspection_;
    bool inspectionBusy_ = false;
    bool scanning_ = false;
    bool rescanRequested_ = false;
    bool placementEnabled_ = true;
};

} // namespace

QDockWidget* addAssetBrowser(ProjectWindow& window, const IEditorProjectRuntime& runtime,
                             const ProjectDescriptor& descriptor, const std::filesystem::path& projectRoot,
                             std::function<void(const WorkspaceAsset&)> preview,
                             std::function<void(const WorkspaceAsset&)> place, bool viewportPlacement) {
    auto* dock = new QDockWidget(QStringLiteral("Asset Browser"), &window);
    dock->setObjectName(QStringLiteral("AssetBrowserDock"));
    dock->setWidget(new AssetBrowser(window, runtime, descriptor, projectRoot, std::move(preview), std::move(place),
                                     viewportPlacement, dock));
    window.addDockWidget(Qt::BottomDockWidgetArea, dock);
    return dock;
}

void reloadAssetBrowser(QDockWidget& dock, bool rescanMounted) {
    auto& browser = *static_cast<AssetBrowser*>(dock.widget());
    if (rescanMounted) {
        browser.rescan();
    } else {
        browser.reload();
    }
}

void setAssetPlacementEnabled(QDockWidget& dock, bool enabled) {
    static_cast<AssetBrowser*>(dock.widget())->setPlacementEnabled(enabled);
}

std::span<const WorkspaceAsset> assetBrowserAssets(const QDockWidget& dock) {
    return static_cast<const AssetBrowser*>(dock.widget())->assets();
}

} // namespace engine::editor::qt
