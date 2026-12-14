#include "QtMeshMaterial.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFileInfo>
#include <QFormLayout>
#include <QImage>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QVBoxLayout>

#include <algorithm>

namespace engine::editor::qt {
namespace {

QString meshName(const std::string& asset) {
    return QFileInfo(QString::fromStdString(asset)).completeBaseName();
}

QString sourceName(const std::string& asset, std::uint32_t slot) {
    return QStringLiteral("%1  ·  Slot %2").arg(meshName(asset)).arg(slot);
}

QIcon thumbnail(const MeshMaterialSource& source) {
    constexpr int side = static_cast<int>(MeshSlotTint::previewSize);
    if (source.preview.size() != side * side * 3) return {};
    return QIcon(QPixmap::fromImage(QImage(source.preview.data(), side, side, side * 3, QImage::Format_RGB888)));
}

} // namespace

std::optional<MeshMaterialEdit> chooseMeshMaterial(QWidget* parent, const MeshMaterialSelection& selection,
                                                   PublishedMeshMaterials* library) {
    if (library) library->chosen.clear();
    if (selection.targets.empty() || selection.slotsByIndex.empty()) return std::nullopt;
    QDialog dialog(parent);
    dialog.setWindowTitle(QStringLiteral("Assign Material"));
    dialog.resize(660, 590);
    auto* layout = new QVBoxLayout(&dialog);
    auto* title = new QLabel(QStringLiteral("%1  ·  %2").arg(meshName(selection.asset),
        selection.targets.size() == 1 ? QStringLiteral("1 placement")
                                     : QStringLiteral("%1 placements").arg(selection.targets.size())));
    title->setTextFormat(Qt::PlainText);
    title->setToolTip(QString::fromStdString(selection.asset));
    auto font = title->font();
    font.setBold(true);
    title->setFont(font);
    layout->addWidget(title);
    auto* showTargets = new QCheckBox(QStringLiteral("Show affected placements"));
    auto* affected = new QListWidget;
    affected->setObjectName(QStringLiteral("materialTargets"));
    affected->setAccessibleName(QStringLiteral("Affected placements"));
    affected->setMaximumHeight(92);
    for (const auto& id : selection.targets) affected->addItem(QString::fromStdString(id));
    affected->hide();
    QObject::connect(showTargets, &QCheckBox::toggled, affected, &QWidget::setVisible);
    layout->addWidget(showTargets);
    layout->addWidget(affected);
    auto* form = new QFormLayout;
    auto* target = new QComboBox;
    target->setObjectName(QStringLiteral("materialSlot"));
    target->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    for (const auto& slot : selection.slotsByIndex) {
        const auto original = std::ranges::find_if(selection.sources, [&](const auto& item) {
            return item.asset == selection.asset && item.slot == slot.index;
        });
        target->addItem(original == selection.sources.end() ? QIcon{} : thumbnail(*original),
                        QStringLiteral("Slot %1  ·  %2").arg(slot.index).arg(QString::fromStdString(slot.label)));
    }
    auto* current = new QLabel;
    current->setTextFormat(Qt::PlainText);
    current->setObjectName(QStringLiteral("currentMaterial"));
    current->setWordWrap(true);
    auto* part = new QComboBox;
    part->setObjectName(QStringLiteral("materialPart"));
    part->addItems({QStringLiteral("Full material"), QStringLiteral("Base color map only")});
    form->addRow(QStringLiteral("Target slot"), target);
    form->addRow(QStringLiteral("Current"), current);
    form->addRow(QStringLiteral("Replace"), part);
    QComboBox* origin = nullptr;
    if (library && library->inspect && !library->assets.empty()) {
        origin = new QComboBox;
        origin->setObjectName(QStringLiteral("materialLibrary"));
        origin->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        origin->addItem(QStringLiteral("Materials in this scene"));
        origin->insertSeparator(1);
        std::ranges::sort(library->assets, {}, meshName);
        for (const auto& asset : library->assets) {
            const auto path = QString::fromStdString(asset);
            origin->addItem(meshName(asset) + QStringLiteral("  ·  Published mesh"), path);
            origin->setItemData(origin->count() - 1, path, Qt::ToolTipRole);
        }
        form->addRow(QStringLiteral("Source"), origin);
    }
    layout->addLayout(form);
    auto* search = new QLineEdit;
    search->setObjectName(QStringLiteral("materialSearch"));
    search->setPlaceholderText(QStringLiteral("Search materials by mesh, slot or material name"));
    search->setClearButtonEnabled(true);
    layout->addWidget(search);
    auto* list = new QListWidget;
    list->setObjectName(QStringLiteral("materialSources"));
    list->setAccessibleName(QStringLiteral("Compatible materials"));
    list->setIconSize({48, 48});
    list->setSpacing(2);
    list->setUniformItemSizes(true);
    list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    list->setTextElideMode(Qt::ElideRight);
    layout->addWidget(list, 1);
    auto* note = new QLabel;
    note->setTextFormat(Qt::PlainText);
    note->setWordWrap(true);
    layout->addWidget(note);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    auto* restore = buttons->addButton(QStringLiteral("Restore Imported"), QDialogButtonBox::ResetRole);
    restore->setObjectName(QStringLiteral("restoreMaterial"));
    auto* accept = buttons->button(QDialogButtonBox::Ok);
    accept->setText(QStringLiteral("Assign"));
    layout->addWidget(buttons);
    std::optional<MeshMaterialEdit> edit;
    const auto slot = [&]() -> const MeshMaterialSlot& {
        return selection.slotsByIndex.at(static_cast<std::size_t>(target->currentIndex()));
    };
    const auto* sources = &selection.sources;
    std::vector<MeshMaterialSource> published;
    std::string sourceError;
    const auto source = [&]() -> const MeshMaterialSource* {
        auto* item = list->currentItem();
        return item ? &sources->at(item->data(Qt::UserRole).toUInt()) : nullptr;
    };
    const auto assignment = [&] {
        return MeshMaterialLink{source()->asset, source()->slot, part->currentIndex() == 1};
    };
    const auto enable = [&] {
        accept->setEnabled(slot().editable && source() &&
            !std::ranges::all_of(slot().assignments, [&](const auto& value) { return value == assignment(); }));
    };
    const auto filter = [&] {
        list->clear();
        const auto terms = search->text().simplified().split(' ', Qt::SkipEmptyParts);
        const bool color = part->currentIndex() == 1;
        if (slot().editable) for (std::size_t i = 0; i < sources->size(); ++i) {
            const auto& candidate = (*sources)[i];
            if ((candidate.asset == selection.asset && candidate.slot == slot().index) ||
                (color && !candidate.hasBaseColorMap)) continue;
            const auto text = sourceName(candidate.asset, candidate.slot) +
                (candidate.hasBaseColorMap ? QStringLiteral("  ·  Color map") : QStringLiteral("  ·  No color map")) +
                QChar::LineFeed + QString::fromStdString(candidate.label);
            if (!std::ranges::all_of(terms, [&](const auto& term) { return text.contains(term, Qt::CaseInsensitive); }))
                continue;
            auto* item = new QListWidgetItem(thumbnail(candidate), text, list);
            item->setToolTip(QString::fromStdString(candidate.asset));
            item->setData(Qt::UserRole, static_cast<unsigned>(i));
            item->setSizeHint({1, 56});
        }
        if (!slot().editable)
            note->setText(QStringLiteral("This slot is unavailable. Restore Imported removes its saved assignment."));
        else if (!sourceError.empty())
            note->setText(QString::fromStdString(sourceError));
        else if (list->count() == 0)
            note->setText(QStringLiteral("No compatible sources match. Try another search or replacement type."));
        else if (color)
            note->setText(QStringLiteral("Only the color texture changes. UVs, vertex colors, other maps and tints stay on the target."));
        else
            note->setText(QStringLiteral("Uses the source maps and surface properties. UVs, baked vertex colors and tints stay on the target."));
        enable();
    };
    const auto refresh = [&] {
        const auto& values = slot().assignments;
        const bool assigned = std::ranges::any_of(values, [](const auto& value) { return value.has_value(); });
        restore->setEnabled(assigned);
        part->setEnabled(slot().editable);
        if (origin) origin->setEnabled(slot().editable);
        search->setEnabled(slot().editable);
        current->setToolTip({});
        if (!assigned) current->setText(QStringLiteral("Imported material"));
        else if (!std::ranges::all_of(values, [&](const auto& value) { return value == values.front(); }))
            current->setText(QStringLiteral("Mixed assignments"));
        else {
            const auto& link = *values.front();
            auto text = sourceName(link.asset, link.slot);
            text += link.baseColorOnly ? QStringLiteral("  ·  Base color map") : QStringLiteral("  ·  Full material");
            if (!std::ranges::any_of(selection.sources, [&](const auto& item) {
                return item.asset == link.asset && item.slot == link.slot && (!link.baseColorOnly || item.hasBaseColorMap);
            })) text += QStringLiteral("  ·  Unavailable");
            current->setText(text);
            current->setToolTip(QString::fromStdString(link.asset));
        }
        const auto inactive = std::ranges::count_if(values, [](const auto& link) {
            return link && link->needsReview;
        });
        if (inactive)
            current->setText(current->text() + QStringLiteral(" · %1 inactive after reimport. Reassign or restore.").arg(inactive));
        filter();
    };
    if (origin) QObject::connect(origin, &QComboBox::currentIndexChanged, &dialog, [&] {
        list->clear();
        published.clear();
        sourceError.clear();
        sources = &selection.sources;
        if (origin->currentIndex() > 0) {
            sources = &published;
            const auto path = origin->currentData().toString().toStdString();
            if (!library->inspect(library->runtime, path.c_str(), &published, &sourceError) ||
                std::ranges::any_of(published, [&](const auto& item) { return item.asset != path; })) {
                published.clear();
                if (sourceError.empty()) sourceError = "Could not inspect the published mesh.";
            } else if (published.empty()) {
                sourceError = "This mesh has no compatible material slots.";
            }
        }
        search->clear();
        filter();
    });
    QObject::connect(target, &QComboBox::currentIndexChanged, &dialog, refresh);
    QObject::connect(part, &QComboBox::currentIndexChanged, &dialog, filter);
    QObject::connect(search, &QLineEdit::textChanged, &dialog, filter);
    QObject::connect(list, &QListWidget::currentRowChanged, &dialog, enable);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, [&] {
        if (!accept->isEnabled() || !source()) return;
        edit = MeshMaterialEdit{slot().index, assignment()};
        if (sources == &published) library->chosen = published;
        dialog.accept();
    });
    QObject::connect(restore, &QPushButton::clicked, &dialog, [&] {
        edit = MeshMaterialEdit{slot().index, std::nullopt};
        dialog.accept();
    });
    refresh();
    search->setFocus();
    dialog.exec();
    return edit;
}

} // namespace engine::editor::qt
