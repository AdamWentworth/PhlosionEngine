#include "QtAssetBrowser.h"
#include "QtAssetThumbnail.h"
#include "QtProjectWindow.h"
#include "QtWorkspaceIcons.h"

#include "engine/core/Paths.h"
#include "engine/editor/EditorAssetBrowser.h"
#include "engine/editor/StaticModelImport.h"

#include <nlohmann/json.hpp>
#include <QActionGroup>
#include <QtAlgorithms>
#include <QApplication>
#include <QCache>
#include <QComboBox>
#include <QClipboard>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QDockWidget>
#include <QDrag>
#include <QElapsedTimer>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QMenu>
#include <QMessageBox>
#include <QMimeData>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSignalBlocker>
#include <QShortcut>
#include <QSplitter>
#include <QStackedWidget>
#include <QStatusBar>
#include <QStyle>
#include <QStyledItemDelegate>
#include <QTabBar>
#include <QTabWidget>
#include <QThread>
#include <QTimer>
#include <QToolBar>
#include <QToolButton>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <utility>

namespace engine::editor::qt {
namespace {

constexpr int kAssetIndexRole = Qt::UserRole;
constexpr int kFolderPathRole = Qt::UserRole + 1;
constexpr int kFolderCountRole = Qt::UserRole + 2;
constexpr int kTileSizes[]{106, 136, 174};
const auto kFavoritesFolder = QStringLiteral(":favorites");
const auto kUsedFolder = QStringLiteral(":used");
constexpr std::array kAssetOrigins{AssetOrigin::Project, AssetOrigin::Library, AssetOrigin::Workspace};

QString sourceFolder(AssetOrigin origin) {
    return QString::fromUtf8(assetOriginLabel(origin));
}

QString assetFolderKey(const WorkspaceAsset& asset, AssetBrowserGrouping grouping) {
    const auto folder = QString::fromUtf8(assetBrowserFolder(asset, grouping));
    return folder.isEmpty() ? sourceFolder(asset.origin) : sourceFolder(asset.origin) + u'/' + folder;
}

QToolButton* menuButton(QWidget& parent, const QString& label, const QString& name) {
    auto* button = new QToolButton(&parent);
    button->setText(label);
    button->setObjectName(name);
    button->setPopupMode(QToolButton::InstantPopup);
    button->setMenu(new QMenu(button));
    return button;
}

QActionGroup* choices(QMenu& menu, const QStringList& labels, const QString& name, int checked = 0) {
    auto* group = new QActionGroup(&menu);
    for (const auto& label : labels) {
        auto* action = menu.addAction(label);
        const auto index = group->actions().size();
        action->setObjectName(name + QString::number(index));
        action->setCheckable(true);
        action->setData(static_cast<int>(index));
        group->addAction(action);
        action->setChecked(index == checked);
    }
    return group;
}

QAction* toggleAction(QMenu& menu, const QString& label, const QString& name, bool checked) {
    auto* action = menu.addAction(label);
    action->setObjectName(name);
    action->setCheckable(true);
    action->setChecked(checked);
    return action;
}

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
    nlohmann::json parts = nlohmann::json::array();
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
    AssetTileDelegate(QListView& view, std::function<std::optional<QImage>(const QModelIndex&)> thumbnail)
        : QStyledItemDelegate(&view), view_(view), thumbnail_(std::move(thumbnail)) {}

    QSize sizeHint(const QStyleOptionViewItem&, const QModelIndex&) const override { return view_.gridSize(); }

    void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override {
        const auto tile = option.rect.adjusted(4, 4, -4, -4);
        const bool selected = option.state.testFlag(QStyle::State_Selected);
        const bool folder = index.data(kFolderPathRole).isValid();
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
        const auto image = folder ? std::optional<QImage>{QImage{}} : thumbnail_(index);
        if (!image) {
            painter->setPen(text);
            painter->drawText(preview, Qt::AlignCenter, QStringLiteral("Loading preview…"));
        } else if (!image->isNull()) {
            const auto size = image->size().scaled(preview.size() - QSize(2, 2), Qt::KeepAspectRatio);
            QRect target(QPoint{}, size);
            target.moveCenter(preview.center());
            painter->setRenderHint(QPainter::SmoothPixmapTransform);
            painter->drawImage(target, *image);
        } else {
            const auto icon = qvariant_cast<QIcon>(index.data(Qt::DecorationRole));
            const int extent = folder ? preview.height() * 2 / 3 : preview.height() / 2;
            QRect target(QPoint{}, QSize(extent, extent));
            target.moveCenter(preview.center());
            icon.paint(painter, target);
        }
        auto title = index.data().toString();
        const auto count = index.data(kFolderCountRole).toULongLong();
        auto subtitle = folder
            ? (count == 1 ? QStringLiteral("1 asset") : QStringLiteral("%1 assets").arg(count))
            : index.siblingAtColumn(1).data().toString();
        if (subtitle == QStringLiteral("Texture")) {
            const auto separator = title.lastIndexOf(QStringLiteral(" · "));
            if (separator >= 0) {
                subtitle = title.mid(separator + 3);
                title.truncate(separator);
            }
        }
        auto line = QRect(tile.x() + 7, preview.bottom() + 4, tile.width() - 14, textHeight);
        painter->setPen(text);
        painter->drawText(line, Qt::AlignVCenter, option.fontMetrics.elidedText(title, Qt::ElideRight, line.width()));
        line.translate(0, textHeight);
        auto secondary = text;
        secondary.setAlpha(175);
        painter->setPen(secondary);
        if (!folder) {
            const auto icon = qvariant_cast<QIcon>(index.data(Qt::DecorationRole));
            icon.paint(painter, QRect(line.topLeft(), QSize(textHeight, textHeight)));
            line.adjust(textHeight + 3, 0, 0, 0);
        }
        painter->drawText(line, Qt::AlignVCenter, option.fontMetrics.elidedText(subtitle, Qt::ElideRight, line.width()));
        if (option.state.testFlag(QStyle::State_HasFocus)) {
            painter->setPen(QPen(text, 1, Qt::DotLine));
            painter->setBrush(Qt::NoBrush);
            painter->drawRoundedRect(tile.adjusted(2, 2, -2, -2), 3, 3);
        }
        painter->restore();
    }

private:
    QListView& view_;
    std::function<std::optional<QImage>(const QModelIndex&)> thumbnail_;
};

bool isInspectable(const WorkspaceAsset& asset) {
    return !asset.projectRuntimeAsset && (asset.path.ends_with(".phlo") || asset.path.ends_with(".phscene"));
}

bool isSurface(const WorkspaceAsset& asset) {
    return asset.typeName == "Texture" || asset.typeName == "Material";
}

QImage assetPartImage(EditorAssetPartImage image, int extent) {
    if (!image.rgba8 || image.width <= 0 || image.width > 16384 || image.height <= 0 || image.height > 16384) return {};
    const QImage source(image.rgba8, image.width, image.height, QImage::Format_RGBA8888);
    if (std::max(image.width, image.height) <= extent) return source.copy();
    return source.scaled(extent, extent, Qt::KeepAspectRatio, Qt::SmoothTransformation);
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
                 std::function<void(const WorkspaceAsset&)> place, bool viewportPlacement,
                 std::function<void(std::string_view)> selectInstances,
                 std::function<std::string(const WorkspaceAsset&)> projectParts,
                 std::function<EditorAssetPartImage(const char*, const char*)> projectPartImage,
                 DescribeEditorAssetBrowserFn describeCatalog, const AssetBrowserSources& sourceConfig,
                 AssetCatalogStartup startup, std::function<bool(const char*, std::string*)> refreshImport,
                 QWidget* parent)
        : QWidget(parent), window_(window), runtime_(runtime), descriptor_(descriptor), projectRoot_(std::move(projectRoot)),
          preview_(std::move(preview)), place_(std::move(place)), selectInstances_(std::move(selectInstances)),
          projectParts_(std::move(projectParts)),
          projectPartImage_(std::move(projectPartImage)),
          describeCatalog_(describeCatalog), refreshImport_(std::move(refreshImport)),
          sourceConfig_(sourceConfig),
          viewportPlacement_(viewportPlacement),
          presentation_(window.contentBrowserLayout()) {
        auto* layout = new QVBoxLayout(this);
        layout->setSpacing(6);
        auto* navigation = new QHBoxLayout;
        back_ = navigationButton(*navigation, QStringLiteral("←"), QStringLiteral("Previous folder"), "ContentBrowserBack",
            QKeySequence(Qt::ALT | Qt::Key_Left), [this] { stepHistory(-1); });
        forward_ = navigationButton(*navigation, QStringLiteral("→"), QStringLiteral("Next folder"), "ContentBrowserForward",
            QKeySequence(Qt::ALT | Qt::Key_Right), [this] { stepHistory(1); });
        up_ = navigationButton(*navigation, QStringLiteral("↑"), QStringLiteral("Parent folder"), "ContentBrowserUp",
            QKeySequence(Qt::ALT | Qt::Key_Up), [this] { openFolder(parentFolder(category_)); });
        breadcrumbs_ = new QHBoxLayout;
        navigation->addLayout(breadcrumbs_, 1);
        import_ = new QPushButton(QStringLiteral("Import…"), this);
        import_->setObjectName(QStringLiteral("ImportStaticModel"));
        import_->setAccessibleName(QStringLiteral("Import Static Model"));
        const auto importMounts = staticModelImportMounts(descriptor_, sourceConfig_);
        import_->setEnabled(!importMounts.empty());
        if (importMounts.empty()) import_->setToolTip(QStringLiteral("This project has no project content mount."));
        connect(import_, &QPushButton::clicked, this, [this, importMounts] { importStaticModelDialog(importMounts); });
        navigation->addWidget(import_);
        refresh_ = new QPushButton(QStringLiteral("Refresh"), this);
        refresh_->setObjectName(QStringLiteral("RefreshAssetCatalog"));
        navigation->addWidget(refresh_);
        auto* viewOptions = menuButton(*this, QStringLiteral("Settings"), QStringLiteral("ContentBrowserView"));
        auto* validate = viewOptions->menu()->addAction(QStringLiteral("Validate Cooked Assets…"));
        validate->setObjectName(QStringLiteral("ValidateCookedAssets"));
        viewOptions->menu()->addSeparator();
        connect(validate, &QAction::triggered, this, [this, validate] { startCookedAssetValidation(*validate); });
        navigation->addWidget(viewOptions);
        layout->addLayout(navigation);

        auto* filters = new QHBoxLayout;
        filterButton_ = menuButton(*this, QStringLiteral("Filters"), QStringLiteral("ContentBrowserFilters"));
        filters->addWidget(filterButton_);
        search_ = new QLineEdit(this);
        search_->setObjectName(QStringLiteral("AssetSearch"));
        setFocusProxy(search_);
        search_->setPlaceholderText(QStringLiteral("Search assets"));
        const QKeySequence findKeys(QKeySequence::Find);
        search_->setToolTip(QStringLiteral("%1 focuses search. Press Down to move to results. Use quotes for an exact phrase.")
            .arg(findKeys.toString(QKeySequence::NativeText)));
        search_->setAccessibleName(QStringLiteral("Search assets"));
        search_->setClearButtonEnabled(true);
        search_->installEventFilter(this);
        auto* find = new QShortcut(findKeys, this);
        find->setContext(Qt::WidgetWithChildrenShortcut);
        connect(find, &QShortcut::activated, search_, [this] {
            search_->setFocus(Qt::ShortcutFocusReason);
            search_->selectAll();
        });
        filters->addWidget(search_, 1);
        partsButton_ = new QPushButton(QStringLiteral("Asset Parts"), this);
        filters->addWidget(partsButton_);
        auto& filterMenu = *filterButton_->menu();
        typeMenu_ = filterMenu.addMenu(QStringLiteral("Asset type"));
        source_ = choices(*filterMenu.addMenu(QStringLiteral("Source")),
            {QStringLiteral("All entries"), QStringLiteral("Cooked files"), QStringLiteral("Game-provided")},
            QStringLiteral("AssetSource"));
        use_ = choices(*filterMenu.addMenu(QStringLiteral("Use")),
            {QStringLiteral("All uses"), QStringLiteral("Previewable"), QStringLiteral("Placeable")},
            QStringLiteral("AssetUse"));
        filterMenu.addSeparator();
        auto* clearFilters = filterMenu.addAction(QStringLiteral("Clear filters"));
        layout->addLayout(filters);
        typeFilters_ = new QToolBar(this);
        typeFilters_->setObjectName(QStringLiteral("ActiveAssetFilters"));
        typeFilters_->setToolButtonStyle(Qt::ToolButtonTextOnly);
        typeFilters_->hide();
        layout->addWidget(typeFilters_);

        auto& viewMenu = *viewOptions->menu();
        auto* display = choices(viewMenu, {QStringLiteral("Tiles"), QStringLiteral("List")},
            QStringLiteral("AssetDisplay"), presentation_.listView ? 1 : 0);
        auto* sizeMenu = viewMenu.addMenu(QStringLiteral("Thumbnail size"));
        auto* tileSize = choices(*sizeMenu, {QStringLiteral("Small"), QStringLiteral("Medium"), QStringLiteral("Large")},
            QStringLiteral("AssetTileSize"), presentation_.tileSize == 106 ? 0 : presentation_.tileSize == 174 ? 2 : 1);
        viewMenu.addSeparator();
        auto* grouping = choices(*viewMenu.addMenu(QStringLiteral("Browse by")),
            {QStringLiteral("Content folders"), QStringLiteral("Package paths")},
            QStringLiteral("AssetGrouping"), presentation_.mountedFolders ? 1 : 0);
        auto* subfolders = toggleAction(viewMenu, QStringLiteral("Include subfolders"), QStringLiteral("AssetSubfolders"),
            presentation_.includeSubfolders);
        auto* folderTree = toggleAction(viewMenu, QStringLiteral("Show Sources"), QStringLiteral("AssetFolderTree"),
            presentation_.folderTree);
        detailsAction_ = toggleAction(viewMenu, QStringLiteral("Asset details"), QStringLiteral("AssetDetailsPane"),
            presentation_.details);
        body_ = new QSplitter(Qt::Horizontal, this);
        body_->setChildrenCollapsible(false);
        auto* sources = new QWidget(body_);
        auto* sourceLayout = new QVBoxLayout(sources);
        sourceLayout->setContentsMargins(0, 0, 0, 0);
        sourceLayout->addWidget(new QLabel(QStringLiteral("Sources"), sources));
        folderSearch_ = new QLineEdit(sources);
        folderSearch_->setObjectName(QStringLiteral("AssetFolderSearch"));
        folderSearch_->setPlaceholderText(QStringLiteral("Search folders"));
        folderSearch_->setAccessibleName(QStringLiteral("Search folders"));
        folderSearch_->setClearButtonEnabled(true);
        sourceLayout->addWidget(folderSearch_);
        folders_ = new QTreeWidget(sources);
        folders_->setObjectName(QStringLiteral("AssetCatalogFolders"));
        folders_->setAccessibleName(QStringLiteral("Asset folders"));
        folders_->setHeaderHidden(true);
        folders_->setUniformRowHeights(true);
        folders_->setMinimumWidth(116);
        sourceLayout->addWidget(folders_, 1);
        body_->addWidget(sources);
        views_ = new QStackedWidget(body_);
        views_->setMinimumWidth(112);
        const auto placeableId = [this] {
            const auto* asset = assetFor(results_->currentItem());
            return placementEnabled_ && asset && asset->sceneInstantiable ? QByteArray::fromStdString(asset->id) : QByteArray{};
        };
        results_ = new AssetResults<QTreeWidget>(views_, placeableId);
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
        tiles_ = new AssetResults<QListView>(views_, placeableId);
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
        views_->addWidget(tiles_);
        views_->addWidget(results_);
        body_->addWidget(views_);
        resizeTiles();
        views_->setCurrentIndex(presentation_.listView ? 1 : 0);
        sizeMenu->setEnabled(!presentation_.listView);

        auto* detailPanel = new QWidget(body_);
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
        auto* partsPanel = new QWidget(detailTabs_);
        auto* partsLayout = new QHBoxLayout(partsPanel);
        partsLayout->setContentsMargins(0, 0, 0, 0);
        parts_ = new QTreeWidget(partsPanel);
        parts_->setAccessibleName(QStringLiteral("Model asset parts"));
        parts_->setObjectName(QStringLiteral("ModelAssetParts"));
        parts_->setHeaderHidden(true);
        parts_->setUniformRowHeights(true);
        partsLayout->addWidget(parts_, 3);
        auto* partInfo = new QWidget(partsPanel);
        auto* partInfoLayout = new QVBoxLayout(partInfo);
        partInfoLayout->setContentsMargins(0, 0, 0, 0);
        partImage_ = new QLabel(partInfo);
        partImage_->setAccessibleName(QStringLiteral("Asset part image"));
        partImage_->setAlignment(Qt::AlignCenter);
        partImage_->hide();
        partInfoLayout->addWidget(partImage_);
        partDetail_ = new QPlainTextEdit(partInfo);
        partDetail_->setAccessibleName(QStringLiteral("Asset part details"));
        partDetail_->setReadOnly(true);
        partInfoLayout->addWidget(partDetail_, 1);
        browsePart_ = new QPushButton(QStringLiteral("Browse Asset"), partInfo);
        browsePart_->hide();
        partInfoLayout->addWidget(browsePart_);
        connect(browsePart_, &QPushButton::clicked, this, [this] {
            if (const auto* part = parts_->currentItem()) reveal(part->data(0, Qt::UserRole + 3).toString().toStdString());
        });
        partsLayout->addWidget(partInfo, 2);
        detailTabs_->addTab(partsPanel, QStringLiteral("Asset Parts"));
        detailTabs_->setTabVisible(2, false);
        detailTabs_->tabBar()->hide();
        details->addWidget(detailTabs_, 1);
        inspectButton_ = new QPushButton(QStringLiteral("Inspect Cooked File"), this);
        inspectButton_->setObjectName(QStringLiteral("InspectCookedAsset"));
        previewButton_ = new QPushButton(QStringLiteral("Preview"), this);
        previewButton_->setObjectName(QStringLiteral("OpenCatalogAsset"));
        addButton_ = new QPushButton(QStringLiteral("Add to Scene"), this);
        favorite_ = new QPushButton(QStringLiteral("Favorite"), this);
        favorite_->setObjectName(QStringLiteral("FavoriteAsset"));
        favorite_->setCheckable(true);
        body_->addWidget(detailPanel);
        body_->setStretchFactor(1, 1);
        body_->setSizes({182, 650, 280});
        sources->setVisible(presentation_.folderTree);
        detailPanel->setVisible(presentation_.details);
        layout->addWidget(body_, 1);

        matches_ = new QLabel(this);
        auto* footer = new QHBoxLayout;
        footer->addWidget(matches_, 1);
        missingContent_ = new QPushButton(QStringLiteral("Missing Content"), this);
        missingContent_->setObjectName(QStringLiteral("MissingContentMounts"));
        missingContent_->setToolTip(QStringLiteral("Show required content folders that the project cannot read."));
        missingContent_->hide();
        footer->addWidget(missingContent_);
        connect(missingContent_, &QPushButton::clicked, this, [this] {
            QMessageBox message(QMessageBox::Warning, QStringLiteral("Missing Content"),
                QStringLiteral("Restore access to these project folders, then click Refresh in the Content Browser."),
                QMessageBox::Ok, this);
            message.setObjectName(QStringLiteral("MissingContentMountDetails"));
            message.setTextFormat(Qt::PlainText);
            message.setInformativeText(missingContentDetails_);
            message.exec();
        });
        footer->addWidget(previewButton_);
        footer->addWidget(addButton_);
        footer->addWidget(inspectButton_);
        footer->addWidget(favorite_);
        layout->addLayout(footer);

        connect(refresh_, &QPushButton::clicked, this, &AssetBrowser::rescan);
        connect(search_, &QLineEdit::textChanged, this, &AssetBrowser::filter);
        connect(folderSearch_, &QLineEdit::textChanged, this, &AssetBrowser::filterFolders);
        connect(folders_, &QTreeWidget::currentItemChanged, this, [this](const QTreeWidgetItem* item) {
            if (item) openFolder(item->data(0, kFolderPathRole).toString());
        });
        connect(display, &QActionGroup::triggered, this, [this, sizeMenu](const QAction* action) {
            const int index = action->data().toInt();
            presentation_.listView = index == 1;
            views_->setCurrentIndex(index);
            resizeTiles();
            sizeMenu->setEnabled(index == 0);
            auto* view = index == 0 ? static_cast<QAbstractItemView*>(tiles_) : results_;
            if (view->currentIndex().isValid()) view->scrollTo(view->currentIndex());
            view->setFocus();
            savePresentation();
        });
        connect(tileSize, &QActionGroup::triggered, this, [this](const QAction* action) {
            presentation_.tileSize = kTileSizes[action->data().toInt()];
            resizeTiles();
            savePresentation();
        });
        connect(grouping, &QActionGroup::triggered, this, [this](const QAction* action) {
            const bool mounted = action->data().toInt() == 1;
            if (mounted == presentation_.mountedFolders) return;
            presentation_.mountedFolders = mounted;
            const auto selected = currentAssetId();
            category_.clear();
            history_ = {category_};
            historyIndex_ = 0;
            rebuildFolders();
            showFilteredAssets(selected);
            savePresentation();
        });
        connect(subfolders, &QAction::toggled, this, [this](bool visible) {
            presentation_.includeSubfolders = visible;
            filter();
            savePresentation();
        });
        connect(folderTree, &QAction::toggled, this, [this, sources](bool visible) {
            sources->setVisible(visible);
            presentation_.folderTree = visible;
            savePresentation();
        });
        connect(detailsAction_, &QAction::toggled, this, [this, detailPanel](bool visible) {
            detailPanel->setVisible(visible);
            presentation_.details = visible;
            savePresentation();
        });
        connect(source_, &QActionGroup::triggered, this, &AssetBrowser::filter);
        connect(use_, &QActionGroup::triggered, this, &AssetBrowser::filter);
        connect(clearFilters, &QAction::triggered, this, [this] { clearAssetFilters(); filter(); });
        connect(favorite_, &QPushButton::clicked, this, [this](bool enabled) { setFavorite(currentAssetId(), enabled); });
        connect(results_, &QTreeWidget::currentItemChanged, this, &AssetBrowser::showDetails);
        connect(packageFiles_, &QTreeWidget::currentItemChanged, this, [this](const QTreeWidgetItem* selected) {
            packageNote_->setText(selected ? selected->toolTip(1) : QString{});
            packageNote_->setVisible(!packageNote_->text().isEmpty());
        });
        connect(results_, &QTreeWidget::itemActivated, this, [this](const QTreeWidgetItem* item) { activateItem(item); });
        connect(tiles_, &QListView::activated, this, [this](const QModelIndex& index) { activateItem(results_->itemFromIndex(index)); });
        for (auto* view : {static_cast<QAbstractItemView*>(results_), static_cast<QAbstractItemView*>(tiles_)}) {
            connect(view, &QWidget::customContextMenuRequested, this, [this, view](const QPoint& position) {
                showContextMenu(view->indexAt(position), *view, position);
            });
        }
        connect(previewButton_, &QPushButton::clicked, this, [this] { previewItem(assetFor(results_->currentItem())); });
        connect(inspectButton_, &QPushButton::clicked, this, [this] { inspectAsset(false); });
        connect(partsButton_, &QPushButton::clicked, this, [this] { inspectAsset(true); });
        connect(parts_, &QTreeWidget::currentItemChanged, this, &AssetBrowser::showPart);
        connect(addButton_, &QPushButton::clicked, this, [this] {
            if (const auto* asset = assetFor(results_->currentItem()); placementEnabled_ && asset && asset->sceneInstantiable) {
                place_(*asset);
            }
        });
        category_ = presentation_.folder;
        history_ = {category_};
        if (startup == AssetCatalogStartup::Background) {
            initialScanPending_ = true;
            reload();
            rescan();
        } else {
            QElapsedTimer discovery;
            discovery.start();
            const auto mountIssues = validateCookedAssetMounts(projectRoot_, descriptor_);
            auto cooked = discoverCookedAssets(projectRoot_, descriptor_, sourceConfig_);
            publishCatalog(std::move(cooked), mountIssues, discovery.nsecsElapsed() / 1'000'000.0, false);
        }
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
            for (const auto& asset : assets_) {
                if (asset.projectRuntimeAsset) thumbnails_.remove(QString::fromStdString(asset.id));
            }
            ++thumbnailRevision_;
            std::erase_if(assets_, [](const WorkspaceAsset& asset) { return asset.projectRuntimeAsset; });
        }
        appendProjectAssets(runtime_, assets_);
        updateWorkspaceAssetContext(runtime_, describeCatalog_, assets_);
        rebuildFolders();
        rebuildTypes();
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
            std::vector<CookedAssetIssue> mountIssues;
            QString error;
            double discoveryMs = 0.0;
        };
        auto result = std::make_shared<ScanResult>();
        auto* worker = QThread::create([root = projectRoot_, descriptor = descriptor_, sources = sourceConfig_, result] {
            QElapsedTimer discovery;
            discovery.start();
            try {
                result->mountIssues = validateCookedAssetMounts(root, descriptor);
                result->assets = discoverCookedAssets(root, descriptor, sources);
                result->discoveryMs = discovery.nsecsElapsed() / 1'000'000.0;
            } catch (const std::exception& error) {
                result->error = QString::fromUtf8(error.what());
            }
        });
        connect(worker, &QThread::finished, this, [this, result] {
            scanning_ = false;
            const bool initial = std::exchange(initialScanPending_, false);
            refresh_->setText(QStringLiteral("Refresh"));
            refresh_->setEnabled(true);
            const bool scanAgain = std::exchange(rescanRequested_, false);
            if (result->error.isEmpty()) {
                publishCatalog(std::move(result->assets), result->mountIssues, result->discoveryMs, true);
                if (!assetToReveal_.empty() && reveal(assetToReveal_)) assetToReveal_.clear();
                if (!scanAgain && !assetToReveal_.empty()) {
                    window_.statusBar()->showMessage(QStringLiteral("The source asset is unavailable in this project."), 3500);
                    assetToReveal_.clear();
                }
            } else {
                if (initial) filter();
                if (!scanAgain) assetToReveal_.clear();
                window_.statusBar()->showMessage(QStringLiteral("Could not refresh cooked assets. %1").arg(result->error), 8000);
            }
            if (scanAgain) rescan();
        });
        connect(worker, &QThread::finished, worker, &QObject::deleteLater);
        worker->start(initialScanPending_ ? QThread::LowPriority : QThread::InheritPriority);
    }

    void setPlacementEnabled(bool enabled) {
        placementEnabled_ = enabled;
        updatePlacementButton(assetFor(results_->currentItem()));
    }

    std::span<const WorkspaceAsset> assets() const { return assets_; }
    std::optional<AssetCatalogTimings> startupTimings() const { return startupTimings_; }

    bool showAsset(QDockWidget& dock, std::string_view id) {
        if (id.empty()) return false;
        if (std::ranges::find(assets_, id, &WorkspaceAsset::id) == assets_.end()) {
            if (!initialScanPending_) return false;
            assetToReveal_ = id;
            dock.show();
            dock.raise();
            return true;
        }
        assetToReveal_.clear();
        dock.show();
        dock.raise();
        return reveal(id);
    }

    void refreshUsage() {
        if (category_ == kUsedFolder && !usageRefreshPending_) {
            usageRefreshPending_ = true;
            QTimer::singleShot(0, this, [this] {
                usageRefreshPending_ = false;
                if (category_ == kUsedFolder) filter();
            });
        }
    }

    bool supportsParts(std::string_view id) const {
        const auto asset = std::ranges::find(assets_, id, &WorkspaceAsset::id);
        return asset != assets_.end() && hasParts(*asset);
    }

    bool inspectParts(std::string_view id) {
        if (inspectionBusy_ || !supportsParts(id) || (currentAssetId() != id && !reveal(id))) return false;
        inspectAsset(true);
        return true;
    }

    bool reveal(std::string_view id) {
        const auto asset = std::ranges::find(assets_, id, &WorkspaceAsset::id);
        if (asset == assets_.end()) return false;
        const auto path = assetFolderKey(*asset, grouping());
        if (!folderItems_.contains(path)) return false;
        clearAssetFilters();
        folderSearch_->clear();
        const QSignalBlocker block(search_);
        search_->clear();
        openFolder(path);
        showFilteredAssets(id);
        auto* view = static_cast<QAbstractItemView*>(views_->currentWidget());
        if (view->currentIndex().isValid()) view->scrollTo(view->currentIndex());
        view->setFocus();
        return currentAssetId() == id;
    }

private:
    bool eventFilter(QObject* watched, QEvent* event) override {
        if (watched == search_ && event->type() == QEvent::KeyPress) {
            const auto& key = *static_cast<QKeyEvent*>(event);
            if (key.key() == Qt::Key_Down && key.modifiers() == Qt::NoModifier) {
                if (results_->topLevelItemCount() > 0) {
                    auto* view = static_cast<QAbstractItemView*>(views_->currentWidget());
                    if (!view->currentIndex().isValid()) view->setCurrentIndex(view->model()->index(0, 0));
                    view->scrollTo(view->currentIndex());
                    view->setFocus(Qt::ShortcutFocusReason);
                }
                return true;
            }
        }
        return QWidget::eventFilter(watched, event);
    }

    void publishCatalog(std::vector<WorkspaceAsset> cookedAssets, std::span<const CookedAssetIssue> mountIssues,
                        double discoveryMs, bool background) {
        QStringList unavailable;
        for (const auto& issue : mountIssues) {
            const auto path = (projectRoot_ / issue.path).lexically_normal();
            unavailable.append(QStringLiteral("%1\n%2").arg(QString::fromStdString(issue.diagnostic),
                QDir::toNativeSeparators(QString::fromStdU16String(path.generic_u16string()))));
        }
        missingContentDetails_ = unavailable.join(QStringLiteral("\n\n"));
        missingContent_->setAccessibleDescription(missingContentDetails_);
        missingContent_->setVisible(!unavailable.isEmpty());
        const auto cookedCount = cookedAssets.size();
        QElapsedTimer update;
        update.start();
        reload(std::move(cookedAssets));
        if (!startupTimings_) {
            startupTimings_ = AssetCatalogTimings{discoveryMs, update.nsecsElapsed() / 1'000'000.0,
                cookedCount, assets_.size(), background};
        }
    }

    void importStaticModelDialog(const std::vector<std::string>& mounts) {
        const auto source = QFileDialog::getOpenFileName(this, QStringLiteral("Import Static Model"), {},
            QStringLiteral("glTF models (*.gltf *.glb)"));
        if (source.isEmpty()) return;
        reviewModelImport(mounts, {.mountId = {}, .assetId = {}, .source = QFileInfo(source).filesystemFilePath(),
                                   .expectedCookedHash = {}});
    }

    void reviewModelImport(const std::vector<std::string>& mounts, StaticModelImportRequest request) {
        const bool reimport = request.expectedCookedHash.has_value();
        QDialog dialog(this);
        dialog.setWindowTitle(reimport ? QStringLiteral("Review Model Reimport") : QStringLiteral("Review Model Import"));
        auto* form = new QFormLayout(&dialog);
        const QFileInfo source(request.source);
        auto* modelFile = new QLabel(source.fileName(), &dialog);
        modelFile->setTextFormat(Qt::PlainText);
        auto* summary = new QLabel(QStringLiteral("Checking model source…"), &dialog);
        summary->setObjectName(QStringLiteral("StaticModelCandidateSummary"));
        summary->setTextFormat(Qt::PlainText);
        summary->setWordWrap(true);
        auto* assetId = new QLineEdit(QString::fromStdString(reimport ? request.assetId :
            suggestStaticModelImportId(source.completeBaseName().toStdString())), &dialog);
        assetId->setReadOnly(reimport);
        assetId->setObjectName(QStringLiteral("StaticModelImportId"));
        auto* destination = new QComboBox(&dialog);
        destination->setObjectName(QStringLiteral("StaticModelImportMount"));
        for (const auto& mount : mounts) destination->addItem(QString::fromStdString(mount));
        destination->setEnabled(!reimport);
        const auto selected = assetFor(results_->currentItem());
        if (!reimport && selected && selected->origin == AssetOrigin::Project) {
            const auto contentMount = std::ranges::find(selected->properties, "Content mount", &WorkspaceProperty::name);
            if (contentMount != selected->properties.end()) destination->setCurrentText(QString::fromStdString(contentMount->value));
        }
        form->addRow(QStringLiteral("Source file"), modelFile);
        form->addRow(summary);
        form->addRow(QStringLiteral("Asset ID"), assetId);
        form->addRow(QStringLiteral("Project content mount"), destination);
        auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
        auto* confirm = buttons->button(QDialogButtonBox::Ok);
        confirm->setText(reimport ? QStringLiteral("Reimport") : QStringLiteral("Import"));
        confirm->setEnabled(false);
        std::optional<std::uint64_t> reviewedHash;
        const auto updateConfirm = [&] { confirm->setEnabled(reviewedHash && !assetId->text().trimmed().isEmpty()); };
        connect(assetId, &QLineEdit::textChanged, &dialog, updateConfirm);
        auto candidate = std::make_shared<StaticModelCandidate>();
        auto error = std::make_shared<std::string>();
        auto* worker = QThread::create([source = request.source, candidate, error] {
            if (!inspectStaticModel(source, *candidate, error.get()) && error->empty()) {
                *error = "The model source could not be inspected.";
            }
        });
        connect(worker, &QThread::finished, &dialog, [&, candidate, error] {
            if (!error->empty()) {
                summary->setText(QString::fromStdString(*error));
                return;
            }
            reviewedHash = candidate->sourceHash;
            summary->setText(QStringLiteral(
                "Vertices %1 · Triangles %2 · Material slots %3\nTexture bindings %4 · Source files %5")
                .arg(candidate->vertices).arg(candidate->triangles).arg(candidate->materialSlots)
                .arg(candidate->textureBindings).arg(candidate->sources.size()));
            updateConfirm();
        });
        connect(worker, &QThread::finished, worker, &QObject::deleteLater);
        worker->start();
        connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
        connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        form->addRow(buttons);
        assetId->selectAll();
        assetId->setFocus();
        if (dialog.exec() != QDialog::Accepted || !reviewedHash) return;
        request.mountId = destination->currentText().toStdString();
        request.assetId = assetId->text().trimmed().toStdString();
        request.expectedSourceHash = reviewedHash;
        startModelImport(std::move(request));
    }

    std::optional<StaticModelImportRequest> reimportRequest(const WorkspaceAsset& asset) const {
        if (asset.origin != AssetOrigin::Project || asset.projectRuntimeAsset || !import_->isEnabled()) return std::nullopt;
        const auto property = [&](const char* name) {
            return std::ranges::find(asset.properties, name, &WorkspaceProperty::name);
        };
        const auto mount = property("Content mount");
        const auto id = property("Import asset ID");
        const auto hash = property("Declared content hash");
        if (mount == asset.properties.end() || id == asset.properties.end() || hash == asset.properties.end()) return std::nullopt;
        const auto expected = parseStaticModelHash(hash->value);
        if (!expected) return std::nullopt;
        return StaticModelImportRequest{.mountId = mount->value, .assetId = id->value, .source = {}, .expectedCookedHash = expected};
    }

    void reimportStaticModelDialog(StaticModelImportRequest request) {
        const auto source = QFileDialog::getOpenFileName(this, QStringLiteral("Choose Model Source to Reimport"), {},
            QStringLiteral("glTF models (*.gltf *.glb)"));
        if (source.isEmpty()) return;
        request.source = QFileInfo(source).filesystemFilePath();
        const std::vector<std::string> mounts{request.mountId};
        reviewModelImport(mounts, std::move(request));
    }

    void startModelImport(StaticModelImportRequest request) {
        import_->setEnabled(false);
        const bool reimport = request.expectedCookedHash.has_value();
        import_->setText(reimport ? QStringLiteral("Reimporting…") : QStringLiteral("Importing…"));
        auto result = std::make_shared<StaticModelImportResult>();
        auto error = std::make_shared<std::string>();
        auto* worker = QThread::create([root = projectRoot_, descriptor = descriptor_, sources = sourceConfig_,
                request = std::move(request), result, error] {
            if (!importStaticModel(root, descriptor, sources, request, *result, error.get()) && error->empty()) {
                *error = "The model could not be published.";
            }
        });
        connect(worker, &QThread::finished, this, [this, reimport, result, error] {
            import_->setEnabled(true);
            import_->setText(QStringLiteral("Import…"));
            if (!error->empty()) {
                window_.statusBar()->showMessage(QStringLiteral("Model import failed. %1").arg(QString::fromStdString(*error)), 15000);
                return;
            }
            assetToReveal_ = result->assetPath;
            if (reimport && refreshImport_ && !refreshImport_(result->assetPath.c_str(), error.get())) {
                rescan();
                window_.statusBar()->showMessage(
                    QStringLiteral("Model published. The open scene kept the previous revision. %1")
                        .arg(QString::fromStdString(*error)), 15000);
                return;
            }
            window_.statusBar()->showMessage((reimport ? QStringLiteral("Reimported %1.") : QStringLiteral("Imported %1."))
                .arg(QString::fromStdString(result->assetPath)), 8000);
            rescan();
        });
        connect(worker, &QThread::finished, worker, &QObject::deleteLater);
        worker->start();
    }

    void startCookedAssetValidation(QAction& action) {
        action.setEnabled(false);
        window_.statusBar()->showMessage(QStringLiteral("Validating cooked assets…"));
        struct Result {
            CookedAssetValidation validation;
            QString error;
        };
        auto result = std::make_shared<Result>();
        auto* worker = QThread::create([root = projectRoot_, descriptor = descriptor_, sources = sourceConfig_, result] {
            try {
                result->validation = validateCookedAssets(root, descriptor, sources);
            } catch (const std::exception& error) {
                result->error = QString::fromUtf8(error.what());
            }
        });
        connect(worker, &QThread::finished, this, [this, &action, result] {
            action.setEnabled(true);
            window_.statusBar()->clearMessage();
            if (!result->error.isEmpty()) {
                window_.statusBar()->showMessage(QStringLiteral("Could not validate cooked assets. %1").arg(result->error), 8000);
                return;
            }
            showCookedAssetValidation(result->validation);
        });
        connect(worker, &QThread::finished, worker, &QObject::deleteLater);
        worker->start();
    }

    void showCookedAssetValidation(const CookedAssetValidation& validation) {
        auto* dialog = new QDialog(this);
        dialog->setAttribute(Qt::WA_DeleteOnClose);
        dialog->setObjectName(QStringLiteral("CookedAssetValidation"));
        dialog->setWindowTitle(QStringLiteral("Cooked Asset Validation"));
        auto* layout = new QVBoxLayout(dialog);
        auto summary = QStringLiteral("Cooked assets checked — %1.").arg(validation.assetCount);
        summary += validation.issues.empty() ? QStringLiteral(" No issues found.")
            : QStringLiteral(" Issues found — %1.").arg(validation.issues.size());
        auto* heading = new QLabel(summary, dialog);
        heading->setObjectName(QStringLiteral("CookedAssetValidationSummary"));
        layout->addWidget(heading);
        if (validation.externalArchiveDependencies) {
            auto* note = new QLabel(QStringLiteral("The project resolves external archive dependencies at runtime. "
                "References outside this check — %1.").arg(validation.externalArchiveDependencies), dialog);
            note->setWordWrap(true);
            layout->addWidget(note);
        }
        auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close, dialog);
        if (!validation.issues.empty()) {
            auto* results = new QTreeWidget(dialog);
            results->setObjectName(QStringLiteral("CookedAssetValidationIssues"));
            results->setHeaderLabels({QStringLiteral("Asset Path"), QStringLiteral("Dependency"), QStringLiteral("Problem")});
            results->setRootIsDecorated(false);
            results->header()->resizeSection(0, 270);
            results->header()->resizeSection(1, 195);
            for (const auto& issue : validation.issues) {
                const auto path = QString::fromStdString(issue.path);
                const auto dependency = QString::fromStdString(issue.dependency);
                const auto problem = QString::fromStdString(issue.diagnostic);
                auto* item = new QTreeWidgetItem(results, {path, dependency, problem});
                item->setData(0, Qt::UserRole, QString::fromStdString(issue.assetId));
                item->setToolTip(0, path);
                item->setToolTip(1, dependency);
                item->setToolTip(2, problem);
            }
            layout->addWidget(results, 1);
            auto* browse = buttons->addButton(QStringLiteral("Browse Asset"), QDialogButtonBox::ActionRole);
            browse->setObjectName(QStringLiteral("BrowseInvalidCookedAsset"));
            const auto revealIssue = [this, dialog](QTreeWidgetItem* item) {
                const auto id = item->data(0, Qt::UserRole).toString().toStdString();
                if (!id.empty() && reveal(id)) dialog->close();
            };
            connect(results, &QTreeWidget::currentItemChanged, browse, [this, browse](QTreeWidgetItem* item) {
                browse->setEnabled(item && std::ranges::find(assets_, item->data(0, Qt::UserRole).toString().toStdString(),
                    &WorkspaceAsset::id) != assets_.end());
            });
            connect(results, &QTreeWidget::itemDoubleClicked, dialog, revealIssue);
            connect(browse, &QPushButton::clicked, dialog, [results, revealIssue] {
                if (auto* item = results->currentItem()) revealIssue(item);
            });
            results->setCurrentItem(results->topLevelItem(0));
            dialog->resize(880, 330);
        }
        connect(buttons, &QDialogButtonBox::rejected, dialog, &QDialog::close);
        layout->addWidget(buttons);
        dialog->show();
    }

    const WorkspaceAsset* assetFor(const QTreeWidgetItem* item) const {
        const auto value = item ? item->data(0, kAssetIndexRole) : QVariant{};
        return value.isValid() && value.toULongLong() < assets_.size() ? &assets_[value.toULongLong()] : nullptr;
    }

    const WorkspaceAsset* assetFor(const QModelIndex& item) const {
        return item.isValid() ? assetFor(results_->itemFromIndex(item)) : nullptr;
    }

    void resizeTiles() {
        const int width = std::ranges::find(kTileSizes, presentation_.tileSize) == std::end(kTileSizes)
            ? kTileSizes[1] : presentation_.tileSize;
        tiles_->setGridSize(QSize(width, width - 5));
        views_->setMinimumHeight(presentation_.listView ? 0 : tiles_->gridSize().height() + 2);
    }

    QToolButton* navigationButton(QHBoxLayout& row, const QString& symbol, const QString& label,
                                  const char* name, const QKeySequence& keys, std::function<void()> activate) {
        auto* button = new QToolButton(this);
        button->setText(symbol);
        button->setObjectName(QString::fromLatin1(name));
        button->setAccessibleName(label);
        button->setToolTip(QStringLiteral("%1 (%2)").arg(label, keys.toString(QKeySequence::NativeText)));
        row.addWidget(button);
        connect(button, &QToolButton::clicked, this, std::move(activate));
        auto* shortcut = new QShortcut(keys, this);
        shortcut->setContext(Qt::WidgetWithChildrenShortcut);
        connect(shortcut, &QShortcut::activated, button, &QToolButton::click);
        return button;
    }

    AssetBrowserGrouping grouping() const {
        return presentation_.mountedFolders ? AssetBrowserGrouping::ContentPaths : AssetBrowserGrouping::ContentFolders;
    }

    static QString parentFolder(const QString& path) {
        const auto slash = path.lastIndexOf(u'/');
        return slash < 0 ? QString{} : path.left(slash);
    }

    void openFolder(const QString& path, bool remember = true) {
        if (path == category_ || !folderItems_.contains(path)) return;
        category_ = path;
        if (remember) {
            history_.resize(historyIndex_ + 1);
            history_.append(path);
            ++historyIndex_;
        }
        showFolderLocation();
        filter();
        savePresentation();
    }

    qsizetype nearbyHistory(int direction) const {
        for (auto index = historyIndex_ + direction; index >= 0 && index < history_.size(); index += direction) {
            if (history_[index] != category_ && folderItems_.contains(history_[index])) return index;
        }
        return -1;
    }

    void stepHistory(int direction) {
        const auto index = nearbyHistory(direction);
        if (index < 0) return;
        historyIndex_ = index;
        openFolder(history_[index], false);
    }

    void showFolderLocation() {
        const QSignalBlocker block(folders_);
        auto* current = folderItems_.value(category_);
        for (auto* parent = current->parent(); parent; parent = parent->parent()) parent->setExpanded(true);
        folders_->setCurrentItem(current);
        if (category_.isEmpty()) folders_->scrollToTop();
        else folders_->scrollToItem(current);
        back_->setEnabled(nearbyHistory(-1) >= 0);
        forward_->setEnabled(nearbyHistory(1) >= 0);
        up_->setEnabled(!category_.isEmpty());
        rebuildBreadcrumbs();
    }

    void savePresentation() {
        presentation_.folder = category_;
        window_.saveContentBrowserLayout(presentation_);
    }

    void filterFolders(const QString& query) {
        const QSignalBlocker block(folders_);
        for (int i = 0; i < folders_->topLevelItemCount(); ++i) filterFolder(*folders_->topLevelItem(i), query.trimmed());
    }

    static bool filterFolder(QTreeWidgetItem& folder, const QString& query, bool ancestorMatches = false) {
        const bool matches = ancestorMatches || folder.text(0).contains(query, Qt::CaseInsensitive);
        bool childMatches = false;
        for (int i = 0; i < folder.childCount(); ++i) childMatches |= filterFolder(*folder.child(i), query, matches);
        folder.setHidden(!matches && !childMatches);
        if (childMatches && !query.isEmpty()) folder.setExpanded(true);
        return matches || childMatches;
    }

    void rebuildFolders() {
        const QSignalBlocker block(folders_);
        QSet<QString> expanded;
        for (auto it = folderItems_.cbegin(); it != folderItems_.cend(); ++it) {
            if (it.value()->isExpanded()) expanded.insert(it.key());
        }
        folderItems_.clear();
        folders_->clear();
        auto* root = new QTreeWidgetItem(folders_, {QStringLiteral("Content")});
        root->setIcon(0, workspaceIcon(WorkspaceIcon::Folder));
        folderItems_.insert(QString{}, root);
        auto* favorites = new QTreeWidgetItem({QStringLiteral("Favorites")});
        favorites->setData(0, kFolderPathRole, kFavoritesFolder);
        favorites->setIcon(0, workspaceIcon(WorkspaceIcon::Folder));
        folders_->insertTopLevelItem(0, favorites);
        folderItems_.insert(kFavoritesFolder, favorites);
        auto* used = new QTreeWidgetItem({QStringLiteral("Used in This Scene")});
        used->setData(0, kFolderPathRole, kUsedFolder);
        used->setIcon(0, workspaceIcon(WorkspaceIcon::Scene));
        folders_->insertTopLevelItem(1, used);
        folderItems_.insert(kUsedFolder, used);
        for (const auto origin : kAssetOrigins) {
            const auto source = sourceFolder(origin);
            auto* scope = new QTreeWidgetItem(root, {source});
            scope->setIcon(0, workspaceIcon(WorkspaceIcon::Folder));
            scope->setData(0, kFolderPathRole, source);
            scope->setData(0, kFolderCountRole,
                static_cast<qulonglong>(std::ranges::count(assets_, origin, &WorkspaceAsset::origin)));
            scope->setExpanded(expanded.contains(source));
            folderItems_.insert(source, scope);
            for (const auto& category : assetBrowserCategories(assets_, grouping(), origin)) {
                const auto path = source + u'/' + QString::fromStdString(category.path);
                auto* parent = category.parent.empty() ? scope : folderItems_.value(source + u'/' + QString::fromStdString(category.parent));
                auto* item = new QTreeWidgetItem(parent, {QString::fromStdString(category.label)});
                item->setIcon(0, workspaceIcon(WorkspaceIcon::Folder));
                item->setData(0, kFolderPathRole, path);
                item->setData(0, kFolderCountRole, static_cast<qulonglong>(category.count));
                item->setToolTip(0, path);
                folderItems_.insert(path, item);
                item->setExpanded(expanded.contains(path));
            }
        }
        if (!category_.isEmpty() && !folderItems_.contains(category_)) {
            for (const auto origin : kAssetOrigins) {
                const auto migrated = sourceFolder(origin) + u'/' + category_;
                if (folderItems_.contains(migrated)) {
                    category_ = migrated;
                    history_[historyIndex_] = category_;
                    break;
                }
            }
        }
        if (!folderItems_.contains(category_)) {
            do {
                category_ = parentFolder(category_);
            } while (!folderItems_.contains(category_));
            history_[historyIndex_] = category_;
        }
        root->setExpanded(true);
        showFolderLocation();
        filterFolders(folderSearch_->text());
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
            connect(crumb, &QToolButton::clicked, this, [this, path] { openFolder(path); });
            breadcrumbs_->addWidget(crumb);
        };
        addCrumb(QStringLiteral("Content"), {});
        if (category_ == kFavoritesFolder || category_ == kUsedFolder) {
            breadcrumbs_->addWidget(new QLabel(QStringLiteral("/"), this));
            addCrumb(folderItems_.value(category_)->text(0), category_);
            breadcrumbs_->addStretch();
            return;
        }
        QString path;
        for (const auto& part : category_.split(u'/', Qt::SkipEmptyParts)) {
            path = path.isEmpty() ? part : path + u'/' + part;
            breadcrumbs_->addWidget(new QLabel(QStringLiteral("/"), this));
            addCrumb(part, path);
        }
        breadcrumbs_->addStretch();
    }

    void rebuildTypes() {
        QSet<QString> available;
        for (const auto& asset : assets_) {
            if (!asset.typeName.empty()) available.insert(QString::fromStdString(asset.typeName));
        }
        selectedTypes_.intersect(available);
        auto types = available.values();
        types.sort(Qt::CaseInsensitive);
        typeMenu_->clear();
        qDeleteAll(typeFilters_->actions());
        filterChips_.clear();
        typeMenu_->setEnabled(!types.empty());
        for (const auto& type : types) {
            auto* action = toggleAction(*typeMenu_, type, QStringLiteral("AssetTypeFilter"), selectedTypes_.contains(type));
            auto* chip = typeFilters_->addAction(type + QStringLiteral("  ×"));
            chip->setToolTip(QStringLiteral("Remove %1 filter").arg(type));
            connect(chip, &QAction::triggered, action, [action] { action->setChecked(false); });
            connect(action, &QAction::toggled, this, [this, type](bool enabled) {
                if (enabled) selectedTypes_.insert(type);
                else selectedTypes_.remove(type);
                filter();
            });
            filterChips_.insert(type, chip);
        }
    }

    void clearAssetFilters() {
        source_->actions().front()->setChecked(true);
        use_->actions().front()->setChecked(true);
        for (auto* action : typeMenu_->actions()) {
            const QSignalBlocker block(action);
            action->setChecked(false);
        }
        selectedTypes_.clear();
    }

    std::optional<QImage> thumbnail(const QModelIndex& index) {
        const auto* asset = assetFor(index);
        if (!asset) return QImage{};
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
            if (asset.projectRuntimeAsset && isSurface(asset) && projectPartImage_) {
                thumbnails_.insert(key, new QImage(assetPartImage(projectPartImage_(asset.id.c_str(), ""), 160)));
                thumbnailBusy_ = false;
                tiles_->viewport()->update();
                return;
            }
            auto result = std::make_shared<QImage>();
            auto* worker = QThread::create([root = projectRoot_, cache = window_.contentBrowserThumbnailCache(), asset, result] {
                try {
                    *result = loadCachedAssetThumbnail(root, asset, cache);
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

    void activateItem(const QTreeWidgetItem* item) {
        if (!item) return;
        if (const auto path = item->data(0, kFolderPathRole); path.isValid()) {
            openFolder(path.toString());
        } else {
            previewItem(assetFor(item));
        }
    }

    void showContextMenu(const QModelIndex& index, QAbstractItemView& view, const QPoint& position) {
        if (!index.isValid()) return;
        QMenu actions(&view);
        const auto global = view.viewport()->mapToGlobal(position);
        if (const auto path = index.data(kFolderPathRole); path.isValid()) {
            auto* open = actions.addAction(QStringLiteral("Open Folder"));
            if (actions.exec(global) == open) openFolder(path.toString());
            return;
        }
        const auto* asset = assetFor(index);
        if (!asset) return;
        view.setCurrentIndex(index);
        const auto id = asset->id;
        auto* preview = asset->previewable3d || isSurface(*asset) || asset->modelSource
            ? actions.addAction(asset->modelSource ? QStringLiteral("Review Import…") : QStringLiteral("Open")) : nullptr;
        if (preview && asset->modelSource) preview->setEnabled(import_->isEnabled());
        auto* place = asset->sceneInstantiable ? actions.addAction(QStringLiteral("Add to Scene")) : nullptr;
        if (place) place->setEnabled(placementEnabled_);
        auto* instances = selectInstances_ && (asset->sceneInstantiable || asset->previewable3d)
            ? actions.addAction(QStringLiteral("Select Scene Instances")) : nullptr;
        if (instances) instances->setEnabled(placementEnabled_);
        auto* parts = hasParts(*asset) ? actions.addAction(QStringLiteral("Asset Parts")) : nullptr;
        if (parts) parts->setEnabled(!inspectionBusy_);
        auto* inspect = isInspectable(*asset) ? actions.addAction(QStringLiteral("Inspect Cooked File")) : nullptr;
        if (inspect) inspect->setEnabled(!inspectionBusy_);
        const auto request = reimportRequest(*asset);
        auto* reimport = request ? actions.addAction(QStringLiteral("Reimport Model…")) : nullptr;
        actions.addSeparator();
        auto* reveal = actions.addAction(QStringLiteral("Show in Folder"));
        const bool favorite = favorites_.contains(QString::fromStdString(id));
        auto* saveFavorite = actions.addAction(favorite ? QStringLiteral("Remove from Favorites") : QStringLiteral("Add to Favorites"));
        auto* copy = actions.addAction(QStringLiteral("Copy Asset ID"));
        auto* copyPath = actions.addAction(QStringLiteral("Copy Asset Path"));
        auto* picked = actions.exec(global);
        if (!picked) return;
        const auto selected = std::ranges::find(assets_, id, &WorkspaceAsset::id);
        if (selected == assets_.end()) return;
        if (picked == copy) QApplication::clipboard()->setText(QString::fromStdString(id));
        if (picked == copyPath) QApplication::clipboard()->setText(QString::fromStdString(selected->path));
        if (picked == reveal) this->reveal(id);
        if (picked == preview) previewItem(&*selected);
        if (picked == place && placementEnabled_) place_(*selected);
        if (picked == saveFavorite) setFavorite(id, !favorite);
        if (instances && picked == instances) selectInstances_(id);
        if (parts && picked == parts) inspectParts(id);
        if (picked == inspect && currentAssetId() == id) inspectAsset(false);
        if (reimport && picked == reimport && import_->isEnabled()) reimportStaticModelDialog(*request);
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
        const auto query = search_->text().trimmed();
        const auto source = static_cast<AssetBrowserSource>(source_->checkedAction()->data().toInt());
        const auto use = static_cast<AssetBrowserUse>(use_->checkedAction()->data().toInt());
        const bool favoritesOnly = category_ == kFavoritesFolder;
        const bool usedOnly = category_ == kUsedFolder;
        if (usedOnly) updateWorkspaceAssetContext(runtime_, describeCatalog_, assets_);
        std::optional<AssetOrigin> origin;
        auto folderPath = std::string{};
        for (const auto candidate : kAssetOrigins) {
            const auto scope = sourceFolder(candidate);
            if (category_ == scope || category_.startsWith(scope + u'/')) {
                origin = candidate;
                folderPath = category_.mid(scope.size() + 1).toStdString();
                break;
            }
        }
        const auto filterCount = selectedTypes_.size() + (source != AssetBrowserSource::All) +
            (use != AssetBrowserUse::All);
        filterButton_->setText(filterCount ? QStringLiteral("Filters (%1)").arg(filterCount) : QStringLiteral("Filters"));
        for (auto it = filterChips_.cbegin(); it != filterChips_.cend(); ++it) {
            it.value()->setVisible(selectedTypes_.contains(it.key()));
        }
        typeFilters_->setVisible(!selectedTypes_.isEmpty());
        const bool browsing = query.isEmpty() && filterCount == 0 && !favoritesOnly && !usedOnly;
        auto indices = filterAssetBrowser(assets_, folderPath, query.toStdString(), 0,
            {source, use, grouping(), !browsing || presentation_.includeSubfolders, origin});
        if (usedOnly) std::erase_if(indices, [&](const auto index) { return !assets_[index].usedInScene; });
        if (browsing && category_.isEmpty() && !presentation_.includeSubfolders) indices.clear();
        if (favoritesOnly) {
            std::erase_if(indices, [&](const auto index) { return !favorites_.contains(QString::fromStdString(assets_[index].id)); });
        }
        if (!selectedTypes_.isEmpty()) {
            std::erase_if(indices, [&](const auto index) { return !selectedTypes_.contains(QString::fromStdString(assets_[index].typeName)); });
        }
        std::stable_sort(indices.begin(), indices.end(), [this](auto left, auto right) {
            return assets_[left].displayName < assets_[right].displayName;
        });
        int folderCount = 0;
        if (browsing) {
            const auto* folder = folderItems_.value(category_);
            folderCount = folder->childCount();
            for (int i = 0; i < folderCount; ++i) {
                const auto* child = folder->child(i);
                auto* item = new QTreeWidgetItem(results_, {child->text(0), QStringLiteral("Folder")});
                item->setData(0, kFolderPathRole, child->data(0, kFolderPathRole));
                item->setData(0, kFolderCountRole, child->data(0, kFolderCountRole));
                item->setIcon(0, child->icon(0));
                item->setToolTip(0, child->toolTip(0));
                item->setFlags(item->flags() & ~Qt::ItemIsDragEnabled);
            }
        }
        for (const auto index : indices) {
            const auto& asset = assets_[index];
            auto* item = new QTreeWidgetItem(results_, {
                QString::fromStdString(asset.displayName), QString::fromStdString(asset.typeName)
            });
            item->setData(0, kAssetIndexRole, static_cast<qulonglong>(index));
            item->setIcon(0, workspaceIcon(workspaceIconKind(QString::fromStdString(asset.typeName))));
            item->setFlags(item->flags().setFlag(Qt::ItemIsDragEnabled, viewportPlacement_ && asset.sceneInstantiable));
            auto tip = QString::fromStdString(asset.displayName + "\n" + asset.path) +
                QStringLiteral("\n%1").arg(QString::fromUtf8(assetOriginLabel(asset.origin)));
            if (viewportPlacement_ && asset.sceneInstantiable) tip += QStringLiteral("\nDrag into Scene to place.");
            item->setToolTip(0, tip);
            if (asset.id == selectedId && !selectedId.empty()) {
                results_->setCurrentItem(item);
            }
        }
        matches_->setText(initialScanPending_ ? QStringLiteral("Loading cooked assets…")
            : assets_.empty() ? QStringLiteral("No project assets")
            : folderCount > 0 ? QStringLiteral("%1 folders · %2 assets").arg(folderCount).arg(indices.size())
            : indices.empty() ? QStringLiteral("No assets match") : QStringLiteral("%1 assets").arg(indices.size()));
        showDetails();
    }

    void showDetails() {
        const auto* asset = assetFor(results_->currentItem());
        const bool modelSource = asset && asset->modelSource;
        previewButton_->setVisible(asset && (modelSource || asset->previewable3d || isSurface(*asset)));
        previewButton_->setEnabled(!modelSource || import_->isEnabled());
        if (modelSource) {
            previewButton_->setText(QStringLiteral("Review Import…"));
        } else {
            previewButton_->setText(asset && isSurface(*asset)
                ? QStringLiteral("Inspect %1").arg(QString::fromStdString(asset->typeName)) : QStringLiteral("Preview"));
        }
        inspectButton_->setVisible(asset && isInspectable(*asset));
        partsButton_->setToolTip(asset && hasParts(*asset)
            ? QStringLiteral("Inspect this asset's meshes, materials, textures and rig.")
            : QStringLiteral("Select a model with inspectable parts."));
        addButton_->setVisible(asset && asset->sceneInstantiable);
        favorite_->setVisible(asset != nullptr);
        inspectButton_->setEnabled(!inspectionBusy_ && asset && isInspectable(*asset));
        partsButton_->setEnabled(!inspectionBusy_ && asset && hasParts(*asset));
        favorite_->setEnabled(asset && !asset->id.empty());
        favorite_->setChecked(asset && favorites_.contains(QString::fromStdString(asset->id)));
        updatePlacementButton(asset);
        const bool inspected = asset && asset->id == inspectedId_;
        const bool hasPackageFiles = inspected && !inspection_.files.empty();
        const bool hasModelParts = inspected && !inspection_.parts.empty();
        detailTabs_->setTabVisible(1, hasPackageFiles);
        detailTabs_->setTabVisible(2, hasModelParts);
        detailTabs_->tabBar()->setVisible(hasPackageFiles || hasModelParts);
        if (hasModelParts && parts_->topLevelItemCount() == 0) populateParts();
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
        auto text = QStringLiteral("%1\nAsset ID  %2\nCategory  %3\nSource  %4")
            .arg(QString::fromStdString(asset->displayName), QString::fromStdString(asset->id),
                 QString::fromStdString(asset->category), QString::fromUtf8(assetOriginLabel(asset->origin)));
        for (const auto& property : asset->properties) {
            text += QStringLiteral("\n%1  %2").arg(QString::fromStdString(property.name), QString::fromStdString(property.value));
        }
        if (inspected) {
            text += QStringLiteral("\n\n") + inspection_.text;
        }
        details_->setPlainText(text);
    }

    void setFavorite(const std::string& id, bool favorite) {
        if (window_.setAssetFavorite(QString::fromStdString(id), favorite)) {
            showFilteredAssets(id);
        } else {
            showDetails();
            window_.statusBar()->showMessage(QStringLiteral("The asset favorite could not be saved."), 5000);
        }
    }

    bool hasParts(const WorkspaceAsset& asset) const {
        if (!asset.projectRuntimeAsset) return asset.path.ends_with(".phlo");
        return projectParts_ && (asset.typeName == "Animated Model" || asset.typeName == "Static Mesh" ||
            asset.typeName == "Environment");
    }

    void populateParts() {
        QHash<QString, QTreeWidgetItem*> groups;
        for (const auto& part : inspection_.parts) {
            const auto type = QString::fromStdString(part.at("type").get<std::string>());
            auto* group = groups.value(type);
            if (!group) {
                group = new QTreeWidgetItem(parts_, {type});
                group->setFlags(group->flags() & ~Qt::ItemIsSelectable);
                group->setIcon(0, workspaceIcon(workspaceIconKind(type)));
                groups.insert(type, group);
            }
            auto* row = new QTreeWidgetItem(group, {QString::fromStdString(part.at("name").get<std::string>())});
            const auto path = QString::fromStdString(part.value("path", std::string{}));
            auto detail = QString::fromStdString(part.value("detail", std::string{}));
            if (!path.isEmpty()) detail += QStringLiteral("\n%1").arg(path);
            row->setToolTip(0, detail.trimmed());
            row->setData(0, Qt::UserRole, detail.trimmed());
            row->setData(0, Qt::UserRole + 1, QString::fromStdString(part.value("preview_path", std::string{})));
            row->setData(0, Qt::UserRole + 2, QString::fromStdString(part.value("image_key", std::string{})));
            row->setData(0, Qt::UserRole + 3, QString::fromStdString(part.value("asset_id", std::string{})));
            row->setIcon(0, workspaceIcon(workspaceIconKind(type)));
        }
        for (auto* group : groups) {
            group->setText(0, QStringLiteral("%1 (%2)").arg(group->text(0)).arg(group->childCount()));
        }
        auto* first = parts_->topLevelItem(0);
        if (first->childCount() == 1) {
            first->setExpanded(true);
            parts_->setCurrentItem(first->child(0));
        } else {
            partDetail_->setPlainText(QStringLiteral("Select a part to see its details."));
        }
    }

    void showPart(const QTreeWidgetItem* row) {
        ++partPreviewRevision_;
        partImage_->hide();
        partImage_->clear();
        partDetail_->setPlainText(row ? row->data(0, Qt::UserRole).toString() : QString{});
        const auto assetId = row ? row->data(0, Qt::UserRole + 3).toString().toStdString() : std::string{};
        browsePart_->setVisible(!assetId.empty() && std::ranges::find(assets_, assetId, &WorkspaceAsset::id) != assets_.end());
        const auto key = row ? row->data(0, Qt::UserRole + 2).toByteArray() : QByteArray{};
        if (!key.isEmpty() && projectPartImage_ && currentAssetId() == inspectedId_) {
            const auto image = assetPartImage(projectPartImage_(inspectedId_.c_str(), key.constData()), 112);
            if (!image.isNull()) {
                partImage_->setPixmap(QPixmap::fromImage(image));
                partImage_->show();
            }
            return;
        }
        const auto path = row ? row->data(0, Qt::UserRole + 1).toString() : QString{};
        if (path.isEmpty()) return;
        auto image = std::make_shared<QImage>();
        auto* worker = QThread::create([root = projectRoot_, path = path.toStdString(), image] {
            WorkspaceAsset source;
            source.id = source.path = path;
            *image = loadAssetThumbnail(root, source);
        });
        connect(worker, &QThread::finished, this, [this, image, revision = partPreviewRevision_] {
            if (revision != partPreviewRevision_ || image->isNull()) return;
            partImage_->setPixmap(QPixmap::fromImage(image->scaled(112, 112, Qt::KeepAspectRatio, Qt::SmoothTransformation)));
            partImage_->show();
        });
        connect(worker, &QThread::finished, worker, &QObject::deleteLater);
        worker->start();
    }

    void inspectAsset(bool showParts) {
        const auto* selected = assetFor(results_->currentItem());
        if (inspectionBusy_ || !selected || !(showParts ? hasParts(*selected) : isInspectable(*selected))) {
            return;
        }
        const auto asset = *selected;
        detailsAction_->setChecked(true);
        inspectionBusy_ = true;
        inspectedId_ = asset.id;
        inspection_ = {QStringLiteral("Inspecting asset…"), {}};
        packageFiles_->clear();
        parts_->clear();
        showPart(nullptr);
        showDetails();

        auto result = std::make_shared<CookedInspection>();
        if (asset.projectRuntimeAsset) {
            try {
                auto records = projectParts_(asset);
                if (records.empty() && asset.previewable3d) {
                    preview_(asset);
                    records = projectParts_(asset);
                }
                auto parsedParts = nlohmann::json::parse(records, nullptr, false);
                if (parsedParts.is_array() && std::ranges::all_of(parsedParts, [](const auto& part) {
                    return part.is_object() && part.contains("type") && part.at("type").is_string()
                        && part.contains("name") && part.at("name").is_string()
                        && std::ranges::all_of(std::array{"path", "detail", "image_key", "asset_id"}, [&](const char* field) {
                            return !part.contains(field) || part.at(field).is_string();
                        });
                })) result->parts = std::move(parsedParts);
                if (result->parts.empty()) result->text = QStringLiteral("This asset has no inspectable parts.");
            } catch (const std::exception& error) {
                result->text = QStringLiteral("Asset inspection failed. %1").arg(QString::fromUtf8(error.what()));
            }
            finishInspection(std::move(*result), showParts);
            return;
        }
        auto* worker = QThread::create([root = projectRoot_, asset, result] {
            try {
                const auto report = inspectWorkspaceAsset(root, asset);
                result->parts = report.value("asset_parts", nlohmann::json::array());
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
        connect(worker, &QThread::finished, this, [this, result, showParts, revision = catalogRevision_] {
            if (catalogRevision_ == revision) {
                finishInspection(std::move(*result), showParts);
            } else {
                inspectionBusy_ = false;
                showDetails();
            }
        });
        connect(worker, &QThread::finished, worker, &QObject::deleteLater);
        worker->start();
    }

    void finishInspection(CookedInspection result, bool showParts) {
        inspectionBusy_ = false;
        inspection_ = std::move(result);
        showDetails();
        if (currentAssetId() != inspectedId_) return;
        const auto index = showParts && !inspection_.parts.empty() ? 2 : !inspection_.files.empty() ? 1 : 0;
        detailTabs_->setCurrentIndex(index);
        if (index == 2 && !partsOpened_) {
            auto sizes = body_->sizes();
            const int width = std::max(0, std::min(420 - sizes[2], sizes[1] - 240));
            sizes[1] -= width;
            sizes[2] += width;
            body_->setSizes(sizes);
            partsOpened_ = true;
        }
    }

    void updatePlacementButton(const WorkspaceAsset* asset) {
        addButton_->setEnabled(placementEnabled_ && asset && asset->sceneInstantiable);
    }

    void previewItem(const WorkspaceAsset* asset) {
        if (!asset) return;
        if (asset->modelSource) {
            if (!import_->isEnabled()) return;
            std::error_code error;
            const auto workspace = std::filesystem::weakly_canonical(projectRoot_ / sourceConfig_.workspace, error);
            const auto source = std::filesystem::canonical(projectRoot_ / paths::fromUtf8(asset->path), error);
            const auto relative = source.lexically_relative(workspace);
            if (error || workspace.empty() || relative.empty() || relative.has_root_path() || *relative.begin() == "..") {
                window_.statusBar()->showMessage(QStringLiteral("The model source is unavailable in this project's Workspace."), 5000);
                return;
            }
            reviewModelImport(staticModelImportMounts(descriptor_, sourceConfig_),
                {.mountId = {}, .assetId = {}, .source = source, .expectedCookedHash = {}});
        } else if (isSurface(*asset)) {
            previewSurface(*asset);
        } else if (asset->previewable3d) {
            preview_(*asset);
        }
    }

    void previewSurface(const WorkspaceAsset& asset) {
        auto* dialog = new QDialog(this);
        dialog->setAttribute(Qt::WA_DeleteOnClose);
        dialog->setWindowTitle(QString::fromStdString(asset.displayName));
        auto* layout = new QVBoxLayout(dialog);
        auto* image = new QLabel(QStringLiteral("Loading preview…"), dialog);
        image->setAccessibleName(QStringLiteral("Surface image"));
        image->setAlignment(Qt::AlignCenter);
        layout->addWidget(image, 1);
        auto* details = new QPlainTextEdit(dialog);
        details->setReadOnly(true);
        details->setAccessibleName(QStringLiteral("Surface details"));
        QString description = QString::fromStdString(asset.typeName);
        for (const auto& property : asset.properties) {
            description += QStringLiteral("\n%1  %2").arg(QString::fromStdString(property.name), QString::fromStdString(property.value));
        }
        details->setPlainText(description);
        details->setFixedHeight(130);
        layout->addWidget(details);
        auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close, dialog);
        connect(buttons, &QDialogButtonBox::rejected, dialog, &QDialog::close);
        layout->addWidget(buttons);
        const auto showImage = [image, material = asset.typeName == "Material"](const QImage& source) {
            if (source.isNull()) {
                image->setText(material ? QStringLiteral("No base color preview available.") : QStringLiteral("Texture preview unavailable."));
                return;
            }
            image->setPixmap(QPixmap::fromImage(source));
        };
        constexpr int extent = 480;
        if (asset.projectRuntimeAsset && projectPartImage_) {
            showImage(assetPartImage(projectPartImage_(asset.id.c_str(), ""), extent));
        } else {
            auto preview = std::make_shared<QImage>();
            auto* worker = QThread::create([root = projectRoot_, asset, preview] {
                try {
                    *preview = loadAssetImage(root, asset, extent);
                } catch (const std::exception&) {
                    // Report unreadable images in the preview.
                }
            });
            connect(worker, &QThread::finished, dialog, [preview, showImage] { showImage(*preview); });
            connect(worker, &QThread::finished, worker, &QObject::deleteLater);
            worker->start(QThread::LowPriority);
        }
        dialog->resize(515, 660);
        dialog->show();
    }

    ProjectWindow& window_;
    const IEditorProjectRuntime& runtime_;
    const ProjectDescriptor& descriptor_;
    std::filesystem::path projectRoot_;
    std::function<void(const WorkspaceAsset&)> preview_;
    std::function<void(const WorkspaceAsset&)> place_;
    std::function<void(std::string_view)> selectInstances_;
    std::function<std::string(const WorkspaceAsset&)> projectParts_;
    std::function<EditorAssetPartImage(const char*, const char*)> projectPartImage_;
    DescribeEditorAssetBrowserFn describeCatalog_;
    std::function<bool(const char*, std::string*)> refreshImport_;
    AssetBrowserSources sourceConfig_;
    bool viewportPlacement_;
    ContentBrowserLayout presentation_;
    std::vector<WorkspaceAsset> assets_;
    QLineEdit* search_ = nullptr;
    QLineEdit* folderSearch_ = nullptr;
    QString category_;
    QStringList history_{QString{}};
    qsizetype historyIndex_ = 0;
    QHash<QString, QTreeWidgetItem*> folderItems_;
    QTreeWidget* folders_ = nullptr;
    QHBoxLayout* breadcrumbs_ = nullptr;
    QToolButton* back_ = nullptr;
    QToolButton* forward_ = nullptr;
    QToolButton* up_ = nullptr;
    QToolButton* filterButton_ = nullptr;
    QActionGroup* source_ = nullptr;
    QActionGroup* use_ = nullptr;
    QMenu* typeMenu_ = nullptr;
    QAction* detailsAction_ = nullptr;
    QSet<QString> selectedTypes_;
    QToolBar* typeFilters_ = nullptr;
    QHash<QString, QAction*> filterChips_;
    QPushButton* import_ = nullptr;
    QPushButton* refresh_ = nullptr;
    QStackedWidget* views_ = nullptr;
    QSplitter* body_ = nullptr;
    QTreeWidget* results_ = nullptr;
    QListView* tiles_ = nullptr;
    QTabWidget* detailTabs_ = nullptr;
    QPlainTextEdit* details_ = nullptr;
    QTreeWidget* packageFiles_ = nullptr;
    QLabel* packageNote_ = nullptr;
    QPushButton* inspectButton_ = nullptr;
    QPushButton* partsButton_ = nullptr;
    QTreeWidget* parts_ = nullptr;
    QLabel* partImage_ = nullptr;
    QPlainTextEdit* partDetail_ = nullptr;
    QPushButton* browsePart_ = nullptr;
    std::uint64_t partPreviewRevision_ = 0;
    bool partsOpened_ = false;
    QPushButton* previewButton_ = nullptr;
    QPushButton* addButton_ = nullptr;
    QLabel* matches_ = nullptr;
    QPushButton* missingContent_ = nullptr;
    QString missingContentDetails_;
    QPushButton* favorite_ = nullptr;
    QStringList favorites_;
    std::uint64_t catalogRevision_ = 0;
    std::uint64_t thumbnailRevision_ = 0;
    QCache<QString, QImage> thumbnails_{256};
    bool thumbnailBusy_ = false;
    std::string inspectedId_;
    CookedInspection inspection_;
    bool inspectionBusy_ = false;
    bool scanning_ = false;
    bool initialScanPending_ = false;
    bool rescanRequested_ = false;
    std::optional<AssetCatalogTimings> startupTimings_;
    std::string assetToReveal_;
    bool placementEnabled_ = true;
    bool usageRefreshPending_ = false;
};

} // namespace

QDockWidget* addAssetBrowser(ProjectWindow& window, const IEditorProjectRuntime& runtime,
                             const ProjectDescriptor& descriptor, const std::filesystem::path& projectRoot,
                             std::function<void(const WorkspaceAsset&)> preview,
                             std::function<void(const WorkspaceAsset&)> place, bool viewportPlacement,
                             std::function<void(std::string_view)> selectInstances,
                             std::function<std::string(const WorkspaceAsset&)> projectParts,
                             std::function<EditorAssetPartImage(const char*, const char*)> projectPartImage,
                             DescribeEditorAssetBrowserFn describeCatalog, const AssetBrowserSources& sources,
                             AssetCatalogStartup startup, std::function<bool(const char*, std::string*)> refreshImport) {
    auto* dock = new QDockWidget(QStringLiteral("Content Browser"), &window);
    dock->setObjectName(QStringLiteral("AssetBrowserDock"));
    dock->setWidget(new AssetBrowser(window, runtime, descriptor, projectRoot, std::move(preview), std::move(place),
                                     viewportPlacement, std::move(selectInstances), std::move(projectParts),
                                     std::move(projectPartImage), describeCatalog, sources, startup,
                                     std::move(refreshImport), dock));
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

void refreshAssetBrowserUsage(QDockWidget& dock) {
    static_cast<AssetBrowser*>(dock.widget())->refreshUsage();
}

void setAssetPlacementEnabled(QDockWidget& dock, bool enabled) {
    static_cast<AssetBrowser*>(dock.widget())->setPlacementEnabled(enabled);
}

std::span<const WorkspaceAsset> assetBrowserAssets(const QDockWidget& dock) {
    return static_cast<const AssetBrowser*>(dock.widget())->assets();
}

std::optional<AssetCatalogTimings> assetBrowserStartupTimings(const QDockWidget& dock) {
    return static_cast<const AssetBrowser*>(dock.widget())->startupTimings();
}

bool revealAssetInBrowser(QDockWidget& dock, std::string_view id) {
    return static_cast<AssetBrowser*>(dock.widget())->showAsset(dock, id);
}

bool canInspectAssetParts(const QDockWidget& dock, std::string_view id) {
    return static_cast<const AssetBrowser*>(dock.widget())->supportsParts(id);
}

bool inspectAssetParts(QDockWidget& dock, std::string_view id) {
    auto& browser = *static_cast<AssetBrowser*>(dock.widget());
    if (!browser.supportsParts(id)) return false;
    dock.show();
    dock.raise();
    return browser.inspectParts(id);
}

} // namespace engine::editor::qt
