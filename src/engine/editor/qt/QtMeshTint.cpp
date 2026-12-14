#include "QtMeshTint.h"

#include <QColorDialog>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QRegularExpressionValidator>
#include <QSignalBlocker>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

namespace engine::editor::qt {
namespace {
QColor displayColor(const MeshTintColor& color) {
    const auto encode = [](float x) {
        return x <= .0031308f ? x * 12.92f : 1.055f * std::pow(x, 1.f / 2.4f) - .055f;
    };
    return QColor::fromRgbF(encode(color[0]), encode(color[1]), encode(color[2]));
}

MeshTintColor linearColor(QColor color) {
    const auto decode = [](float x) {
        return x <= .04045f ? x / 12.92f : std::pow((x + .055f) / 1.055f, 2.4f);
    };
    return {decode(color.redF()), decode(color.greenF()), decode(color.blueF())};
}

QIcon swatch(QColor color) {
    if (!color.isValid()) return {};
    QPixmap icon(18, 18);
    icon.fill(color);
    return QIcon(icon);
}
} // namespace

void showMeshTintButtons(QPushButton& edit, QPushButton& select, const MeshTintSelection* state, int count) {
    edit.setVisible(state);
    select.setVisible(state && state->sameMeshIds.size() > static_cast<std::size_t>(count));
    if (!state) return;
    const auto label = state->mixedSource || state->mixedColor ? QStringLiteral("Mixed") :
        state->sharedName.empty() ? QStringLiteral("Local") : QString::fromStdString(state->sharedName);
    edit.setText(QStringLiteral("Material Tint · %1…").arg(edit.fontMetrics().elidedText(label, Qt::ElideRight, 135)));
    edit.setToolTip(QStringLiteral("Change the color multiplier on selected meshes or share it by name.\n%1").arg(label));
    edit.setIcon(state->mixedColor ? QIcon{} : swatch(displayColor(state->color)));
    select.setText(QStringLiteral("Select Same Mesh (%1)").arg(state->sameMeshIds.size()));
    select.setToolTip(QStringLiteral("Select all placements of this mesh in this scene, including disabled actors."));
}

std::optional<MeshTintChoice> chooseMeshTint(QWidget* owner, const MeshTintSelection& whole, int count,
                                             const MeshTintSurfaces& surfaces) {
    using Op = MeshTintOperation;
    QDialog dialog(owner);
    dialog.setWindowTitle(QStringLiteral("Material Tint"));
    dialog.setMinimumWidth(400);
    auto* layout = new QVBoxLayout(&dialog);
    auto* summary = new QLabel;
    summary->setWordWrap(true);
    layout->addWidget(summary);
    auto* form = new QFormLayout;
    layout->addLayout(form);
    auto* surface = new QComboBox(&dialog);
    surface->setObjectName(QStringLiteral("tintSurface"));
    surface->addItem(QStringLiteral("Whole mesh"));
    constexpr int side = MeshSlotTint::previewSize;
    surface->setIconSize(QSize(side, side));
    for (const auto& material : surfaces.materials) {
        QIcon icon;
        if (material.preview.size() == side * side * 3) {
            const QImage image(material.preview.data(), side, side, side * 3, QImage::Format_RGB888);
            icon = QPixmap::fromImage(image.copy());
        }
        surface->addItem(icon, QString::fromStdString(material.label), material.index);
    }
    surface->setToolTip(QStringLiteral("Previews show the original base texture or a sample of the mesh colors before tinting."));
    form->addRow(QStringLiteral("Surface"), surface);
    form->setRowVisible(surface, !surfaces.materials.empty());
    const auto current = [&]() -> const MeshTintSelection& {
        const auto index = surface->currentIndex();
        return index > 0 ? surfaces.materials.at(static_cast<std::size_t>(index - 1)).state : whole;
    };
    auto* source = new QLabel;
    source->setTextFormat(Qt::PlainText);
    source->setWordWrap(true);
    form->addRow(QStringLiteral("Current tint"), source);
    auto* action = new QComboBox;
    action->setObjectName(QStringLiteral("tintScope"));
    form->addRow(QStringLiteral("Apply to"), action);
    auto* name = new QLineEdit;
    name->setMaxLength(64);
    name->setObjectName(QStringLiteral("tintName"));
    name->setPlaceholderText(QStringLiteral("e.g. Market amber"));
    form->addRow(QStringLiteral("New name"), name);
    auto* palette = new QComboBox;
    palette->setObjectName(QStringLiteral("tintChoices"));
    form->addRow(QStringLiteral("Shared tint"), palette);

    auto* colorRow = new QHBoxLayout;
    auto* pick = new QPushButton(QStringLiteral("Choose…"));
    auto* hex = new QLineEdit;
    hex->setObjectName(QStringLiteral("tintHex"));
    hex->setAccessibleName(QStringLiteral("Tint hex color"));
    hex->setValidator(new QRegularExpressionValidator(QRegularExpression(QStringLiteral("#?[0-9A-Fa-f]{6}")), hex));
    hex->setPlaceholderText(QStringLiteral("Mixed"));
    auto* white = new QPushButton(QStringLiteral("White"));
    white->setToolTip(QStringLiteral("Remove the color multiplier for this surface."));
    colorRow->addWidget(pick);
    colorRow->addWidget(hex);
    colorRow->addWidget(white);
    form->addRow(QStringLiteral("Color (sRGB)"), colorRow);
    auto* info = new QLabel;
    info->setTextFormat(Qt::PlainText);
    info->setWordWrap(true);
    layout->addWidget(info);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    layout->addWidget(buttons);
    auto* apply = buttons->button(QDialogButtonBox::Ok);
    apply->setText(QStringLiteral("Apply"));
    const auto chosen = [hex] {
        if (!hex->hasAcceptableInput()) return QColor{};
        return QColor(QStringLiteral("#") + hex->text().right(6));
    };
    MeshTintEdit edit;
    auto update = [&] {
        const auto& state = current();
        const auto op = static_cast<Op>(action->currentData().toInt());
        const auto color = chosen();
        const bool tint = op != Op::Unlink && op != Op::Assign;
        form->setRowVisible(name, op == Op::Create);
        form->setRowVisible(palette, op == Op::Assign);
        form->setRowVisible(colorRow, tint);
        pick->setIcon(swatch(color));
        edit = {.operation = op};
        // Keep the original precision when sharing an existing linear color.
        if (tint && color.isValid())
            edit.color = !state.mixedColor && color.rgb() == displayColor(state.color).rgb()
                ? state.color : linearColor(color);
        bool valid = !tint || color.isValid();
        QString hint;
        if (op == Op::Create) {
            edit.name = name->text().trimmed().toStdString();
            const bool used = std::ranges::find(state.choices, edit.name, &SharedMeshTint::name) != state.choices.end();
            valid &= !used && !edit.name.empty() && edit.name.size() <= 64;
            hint = used ? QStringLiteral("That name is in use. Choose another or use the existing tint.") :
                QStringLiteral("Link the selection to one new color in this scene.");
        } else if (op == Op::EditShared) {
            const auto linked = std::ranges::find(state.choices, state.sharedName, &SharedMeshTint::name);
            edit.name = linked->name;
            hint = QStringLiteral("Changing %1 affects all %2 linked uses, including unselected ones.")
                .arg(QString::fromStdString(edit.name)).arg(linked->users);
        } else if (op == Op::Assign) {
            edit.name = state.choices.at(static_cast<std::size_t>(palette->currentIndex())).name;
            hint = QStringLiteral("The selection will follow future changes to this tint.");
        } else if (op == Op::Unlink) {
            hint = QStringLiteral("Keep each current color. Future shared edits will leave these meshes alone.");
        } else {
            hint = QStringLiteral("Choose a new color to override the selection and remove shared links.");
        }
        if (op == Op::SetLocal || op == Op::EditShared)
            valid &= state.mixedColor || edit.color != state.color;
        if (op == Op::Assign)
            valid &= state.mixedSource || edit.name != state.sharedName;
        info->setText(hint);
        apply->setEnabled(valid);
    };
    QObject::connect(action, &QComboBox::currentIndexChanged, &dialog, update);
    QObject::connect(palette, &QComboBox::currentIndexChanged, &dialog, update);
    QObject::connect(name, &QLineEdit::textChanged, &dialog, update);
    QObject::connect(hex, &QLineEdit::textChanged, &dialog, update);
    QObject::connect(white, &QPushButton::clicked, &dialog, [hex] { hex->setText(QStringLiteral("#FFFFFF")); });
    QObject::connect(pick, &QPushButton::clicked, &dialog, [&] {
        const auto color = QColorDialog::getColor(chosen().isValid() ? chosen() : QColor(Qt::white), &dialog,
                                                  QStringLiteral("Choose material tint"));
        if (color.isValid()) hex->setText(color.name().toUpper());
    });
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    const auto loadSurface = [&] {
        const QSignalBlocker blockAction(action), blockPalette(palette), blockName(name), blockHex(hex);
        const auto& state = current();
        summary->setText(surface->currentIndex() == 0
            ? QStringLiteral("%1 selected · Color multiplies the mesh’s original textures.").arg(count)
            : QStringLiteral("%1 selected · This slot multiplies its original material and the whole mesh tint.").arg(count));
        source->setText(state.mixedSource ? QStringLiteral("Mixed links") :
            state.sharedName.empty() ? QStringLiteral("Local") : QString::fromStdString(state.sharedName));
        action->clear();
        palette->clear();
        name->clear();
        hex->setText(state.mixedColor ? QString{} : displayColor(state.color).name().toUpper());
        action->addItem(QStringLiteral("Change selection only"), int(Op::SetLocal));
        action->addItem(QStringLiteral("Create a shared tint"), int(Op::Create));
        if (!state.choices.empty()) action->addItem(QStringLiteral("Use an existing tint"), int(Op::Assign));
        const auto linked = std::ranges::find(state.choices, state.sharedName, &SharedMeshTint::name);
        if (linked != state.choices.end()) action->addItem(QStringLiteral("Edit shared tint"), int(Op::EditShared));
        if (state.mixedSource || !state.sharedName.empty())
            action->addItem(QStringLiteral("Unlink and keep colors"), int(Op::Unlink));
        for (const auto& tint : state.choices)
            palette->addItem(swatch(displayColor(tint.color)), QStringLiteral("%1  ·  %2 linked")
                .arg(QString::fromStdString(tint.name)).arg(tint.users));
        if (linked != state.choices.end()) palette->setCurrentIndex(static_cast<int>(linked - state.choices.begin()));
        update();
    };
    QObject::connect(surface, &QComboBox::currentIndexChanged, &dialog, loadSurface);
    loadSurface();
    if (dialog.exec() == QDialog::Accepted && apply->isEnabled()) {
        MeshTintChoice choice{edit, std::nullopt};
        if (surface->currentIndex() > 0) choice.slot = surface->currentData().toUInt();
        return choice;
    }
    return std::nullopt;
}

} // namespace engine::editor::qt
