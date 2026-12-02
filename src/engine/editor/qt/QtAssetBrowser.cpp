#include "QtAssetBrowser.h"

#include "engine/editor/EditorAssetBrowser.h"

#include <QComboBox>
#include <QDockWidget>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMainWindow>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSignalBlocker>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <utility>

namespace engine::editor::qt {
namespace {

class AssetBrowser final : public QWidget {
public:
    AssetBrowser(const IEditorProjectRuntime& runtime, const ProjectDescriptor& descriptor,
                 std::filesystem::path projectRoot, std::function<void(const WorkspaceAsset&)> preview,
                 std::function<void(const WorkspaceAsset&)> place, QWidget* parent)
        : QWidget(parent), runtime_(runtime), descriptor_(descriptor), projectRoot_(std::move(projectRoot)),
          preview_(std::move(preview)), place_(std::move(place)) {
        auto* layout = new QVBoxLayout(this);
        auto* filters = new QHBoxLayout;
        search_ = new QLineEdit(this);
        search_->setPlaceholderText(QStringLiteral("Search assets"));
        search_->setAccessibleName(QStringLiteral("Search assets"));
        search_->setClearButtonEnabled(true);
        filters->addWidget(search_, 1);
        category_ = new QComboBox(this);
        category_->setAccessibleName(QStringLiteral("Asset category"));
        filters->addWidget(category_);
        auto* refresh = new QPushButton(QStringLiteral("Refresh"), this);
        filters->addWidget(refresh);
        layout->addLayout(filters);

        auto* body = new QHBoxLayout;
        results_ = new QTreeWidget(this);
        results_->setHeaderLabels({QStringLiteral("Asset"), QStringLiteral("Type")});
        results_->setAccessibleName(QStringLiteral("Assets"));
        results_->setRootIsDecorated(false);
        results_->setUniformRowHeights(true);
        results_->header()->setStretchLastSection(false);
        results_->header()->setSectionResizeMode(0, QHeaderView::Stretch);
        results_->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
        body->addWidget(results_, 3);

        auto* details = new QVBoxLayout;
        details_ = new QPlainTextEdit(this);
        details_->setAccessibleName(QStringLiteral("Asset details"));
        details_->setReadOnly(true);
        details->addWidget(details_, 1);
        auto* actions = new QHBoxLayout;
        previewButton_ = new QPushButton(QStringLiteral("Preview"), this);
        addButton_ = new QPushButton(QStringLiteral("Add to Scene"), this);
        actions->addWidget(previewButton_);
        actions->addWidget(addButton_);
        actions->addStretch();
        details->addLayout(actions);
        body->addLayout(details, 2);
        layout->addLayout(body, 1);

        matches_ = new QLabel(this);
        layout->addWidget(matches_);

        connect(refresh, &QPushButton::clicked, this, [this] { reload(true); });
        connect(search_, &QLineEdit::textChanged, this, &AssetBrowser::filter);
        connect(category_, &QComboBox::currentIndexChanged, this, &AssetBrowser::filter);
        connect(results_, &QTreeWidget::currentItemChanged, this, &AssetBrowser::showDetails);
        connect(results_, &QTreeWidget::itemActivated, this, [this](QTreeWidgetItem* item) { previewItem(item); });
        connect(previewButton_, &QPushButton::clicked, this, [this] { previewItem(results_->currentItem()); });
        connect(addButton_, &QPushButton::clicked, this, [this] {
            if (const auto* asset = assetFor(results_->currentItem()); placementEnabled_ && asset && asset->sceneInstantiable) {
                place_(*asset);
            }
        });
        reload(true);
    }

    void reload(bool rescanMounted) {
        const auto currentCategory = category_->currentData();
        const QSignalBlocker block(category_);
        {
            const QSignalBlocker blockResults(results_);
            results_->clear();
        }
        if (rescanMounted) {
            assets_ = discoverCookedAssets(projectRoot_, descriptor_);
        } else {
            std::erase_if(assets_, [](const WorkspaceAsset& asset) { return asset.projectRuntimeAsset; });
        }
        appendProjectAssets(runtime_, assets_);
        addButton_->setVisible(std::ranges::any_of(assets_, &WorkspaceAsset::sceneInstantiable));
        category_->clear();
        category_->addItem(QStringLiteral("All categories"), QString{});
        for (const auto& category : assetBrowserCategories(assets_)) {
            const auto path = QString::fromStdString(category.path);
            category_->addItem(path, path);
        }
        category_->setCurrentIndex(std::max(0, category_->findData(currentCategory)));
        filter();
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

    void filter() {
        const auto* selected = assetFor(results_->currentItem());
        const auto selectedId = selected ? selected->id : std::string{};
        const QSignalBlocker block(results_);
        results_->clear();
        const auto indices = filterAssetBrowser(assets_, category_->currentData().toString().toStdString(),
                                                search_->text().trimmed().toStdString());
        for (const auto index : indices) {
            const auto& asset = assets_[index];
            auto* item = new QTreeWidgetItem(results_, {
                QString::fromStdString(asset.displayName), QString::fromStdString(asset.typeName)
            });
            item->setData(0, Qt::UserRole, static_cast<qulonglong>(index));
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
        updatePlacementButton(asset);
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
        details_->setPlainText(text);
    }

    void updatePlacementButton(const WorkspaceAsset* asset) {
        addButton_->setEnabled(placementEnabled_ && asset && asset->sceneInstantiable);
    }

    void previewItem(const QTreeWidgetItem* item) {
        if (const auto* asset = assetFor(item); asset && asset->previewable3d) {
            preview_(*asset);
        }
    }

    const IEditorProjectRuntime& runtime_;
    const ProjectDescriptor& descriptor_;
    std::filesystem::path projectRoot_;
    std::function<void(const WorkspaceAsset&)> preview_;
    std::function<void(const WorkspaceAsset&)> place_;
    std::vector<WorkspaceAsset> assets_;
    QLineEdit* search_ = nullptr;
    QComboBox* category_ = nullptr;
    QTreeWidget* results_ = nullptr;
    QPlainTextEdit* details_ = nullptr;
    QPushButton* previewButton_ = nullptr;
    QPushButton* addButton_ = nullptr;
    QLabel* matches_ = nullptr;
    bool placementEnabled_ = true;
};

} // namespace

QDockWidget* addAssetBrowser(QMainWindow& window, const IEditorProjectRuntime& runtime,
                             const ProjectDescriptor& descriptor, const std::filesystem::path& projectRoot,
                             std::function<void(const WorkspaceAsset&)> preview,
                             std::function<void(const WorkspaceAsset&)> place) {
    auto* dock = new QDockWidget(QStringLiteral("Asset Browser"), &window);
    dock->setObjectName(QStringLiteral("AssetBrowserDock"));
    dock->setWidget(new AssetBrowser(runtime, descriptor, projectRoot, std::move(preview), std::move(place), dock));
    window.addDockWidget(Qt::BottomDockWidgetArea, dock);
    return dock;
}

void reloadAssetBrowser(QDockWidget& dock, bool rescanMounted) {
    static_cast<AssetBrowser*>(dock.widget())->reload(rescanMounted);
}

void setAssetPlacementEnabled(QDockWidget& dock, bool enabled) {
    static_cast<AssetBrowser*>(dock.widget())->setPlacementEnabled(enabled);
}

std::span<const WorkspaceAsset> assetBrowserAssets(const QDockWidget& dock) {
    return static_cast<const AssetBrowser*>(dock.widget())->assets();
}

} // namespace engine::editor::qt
