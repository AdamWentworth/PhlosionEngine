#include "QtAssetBrowser.h"
#include "QtProjectWindow.h"

#include "engine/editor/EditorAssetBrowser.h"

#include <nlohmann/json.hpp>
#include <QApplication>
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
#include <QMenu>
#include <QMimeData>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSignalBlocker>
#include <QStatusBar>
#include <QTabBar>
#include <QTabWidget>
#include <QThread>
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

class AssetResults final : public QTreeWidget {
public:
    AssetResults(QWidget* parent, std::function<QByteArray()> currentPlaceableId)
        : QTreeWidget(parent), currentPlaceableId_(std::move(currentPlaceableId)) {}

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
        category_ = new QComboBox(this);
        category_->setAccessibleName(QStringLiteral("Asset category"));
        filters->addWidget(category_);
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
        refresh_ = new QPushButton(QStringLiteral("Refresh"), this);
        refresh_->setObjectName(QStringLiteral("RefreshAssetCatalog"));
        filters->addWidget(refresh_);
        layout->addLayout(filters);

        auto* body = new QHBoxLayout;
        results_ = new AssetResults(this, [this] {
            const auto* asset = assetFor(results_->currentItem());
            return placementEnabled_ && asset && asset->sceneInstantiable ? QByteArray::fromStdString(asset->id) : QByteArray{};
        });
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
        body->addWidget(results_, 3);

        auto* details = new QVBoxLayout;
        detailTabs_ = new QTabWidget(this);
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
        body->addLayout(details, 2);
        layout->addLayout(body, 1);

        matches_ = new QLabel(this);
        auto* footer = new QHBoxLayout;
        footer->addWidget(matches_, 1);
        favoritesOnly_ = new QCheckBox(QStringLiteral("Favorites only"), this);
        favoritesOnly_->setObjectName(QStringLiteral("FavoriteAssetsOnly"));
        footer->addWidget(favoritesOnly_);
        layout->addLayout(footer);

        connect(refresh_, &QPushButton::clicked, this, &AssetBrowser::rescan);
        connect(search_, &QLineEdit::textChanged, this, &AssetBrowser::filter);
        connect(category_, &QComboBox::currentIndexChanged, this, &AssetBrowser::filter);
        connect(source_, &QComboBox::currentIndexChanged, this, &AssetBrowser::filter);
        connect(use_, &QComboBox::currentIndexChanged, this, &AssetBrowser::filter);
        connect(favoritesOnly_, &QCheckBox::toggled, this, &AssetBrowser::filter);
        connect(favorite_, &QPushButton::clicked, this, &AssetBrowser::setFavorite);
        connect(results_, &QTreeWidget::currentItemChanged, this, &AssetBrowser::showDetails);
        connect(packageFiles_, &QTreeWidget::currentItemChanged, this, [this](const QTreeWidgetItem* selected) {
            packageNote_->setText(selected ? selected->toolTip(1) : QString{});
            packageNote_->setVisible(!packageNote_->text().isEmpty());
        });
        connect(results_, &QTreeWidget::itemActivated, this, [this](QTreeWidgetItem* item) { previewItem(item); });
        connect(results_, &QTreeWidget::customContextMenuRequested, this, [this](const QPoint& position) {
            const auto* asset = assetFor(results_->itemAt(position));
            if (!asset) return;
            const auto id = QString::fromStdString(asset->id);
            QMenu actions(results_);
            auto* copy = actions.addAction(QStringLiteral("Copy Asset ID"));
            if (actions.exec(results_->viewport()->mapToGlobal(position)) == copy) {
                QApplication::clipboard()->setText(id);
            }
        });
        connect(previewButton_, &QPushButton::clicked, this, [this] { previewItem(results_->currentItem()); });
        connect(inspectButton_, &QPushButton::clicked, this, &AssetBrowser::inspectCookedFile);
        connect(addButton_, &QPushButton::clicked, this, [this] {
            if (const auto* asset = assetFor(results_->currentItem()); placementEnabled_ && asset && asset->sceneInstantiable) {
                place_(*asset);
            }
        });
        reload(discoverCookedAssets(projectRoot_, descriptor_));
    }

    void reload(std::optional<std::vector<WorkspaceAsset>> cookedAssets = std::nullopt) {
        const auto currentCategory = category_->currentData();
        const auto selectedId = currentAssetId();
        ++catalogRevision_;
        inspectedId_.clear();
        inspection_ = {};
        const QSignalBlocker block(category_);
        {
            const QSignalBlocker blockResults(results_);
            results_->clear();
        }
        if (cookedAssets) {
            assets_ = std::move(*cookedAssets);
        } else {
            std::erase_if(assets_, [](const WorkspaceAsset& asset) { return asset.projectRuntimeAsset; });
        }
        appendProjectAssets(runtime_, assets_);
        addButton_->setVisible(std::ranges::any_of(assets_, &WorkspaceAsset::sceneInstantiable));
        inspectButton_->setVisible(std::ranges::any_of(assets_, [](const WorkspaceAsset& asset) {
            return !asset.projectRuntimeAsset;
        }));
        category_->clear();
        category_->addItem(QStringLiteral("All categories"), QString{});
        for (const auto& category : assetBrowserCategories(assets_)) {
            const auto path = QString::fromStdString(category.path);
            category_->addItem(path, path);
        }
        category_->setCurrentIndex(std::max(0, category_->findData(currentCategory)));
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

    std::string currentAssetId() const {
        const auto* selected = assetFor(results_->currentItem());
        return selected ? selected->id : std::string{};
    }

    void filter() { showFilteredAssets(currentAssetId()); }

    void showFilteredAssets(std::string_view selectedId) {
        const QSignalBlocker block(results_);
        results_->clear();
        favorites_ = window_.favoriteAssets();
        auto indices = filterAssetBrowser(assets_, category_->currentData().toString().toStdString(),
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
            item->setFlags(item->flags().setFlag(Qt::ItemIsDragEnabled, viewportPlacement_ && asset.sceneInstantiable));
            if (viewportPlacement_ && asset.sceneInstantiable) {
                item->setToolTip(0, QStringLiteral("Drag into the Scene viewport to position this asset."));
            }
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
        inspectButton_->setEnabled(!inspectionBusy_ && asset && !asset->projectRuntimeAsset);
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
        if (inspectionBusy_ || !selected || selected->projectRuntimeAsset) {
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

    void previewItem(const QTreeWidgetItem* item) {
        if (const auto* asset = assetFor(item); asset && asset->previewable3d) {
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
    QComboBox* category_ = nullptr;
    QComboBox* source_ = nullptr;
    QComboBox* use_ = nullptr;
    QPushButton* refresh_ = nullptr;
    QTreeWidget* results_ = nullptr;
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
