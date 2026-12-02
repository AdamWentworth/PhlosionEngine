#include "QtGroupTranslation.h"

#include "engine/editor/EditorSceneTransforms.h"

#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QLabel>
#include <QPushButton>

#include <algorithm>
#include <limits>

namespace engine::editor::qt {

bool showTranslateSelectionDialog(QWidget& owner, const QString& coordinateSystem,
    const std::array<bool, 3>& editableAxes, std::span<SceneTransformEdit> edits, EditorSceneTransforms& commands) {
    QDialog dialog(&owner);
    dialog.setWindowTitle(QStringLiteral("Translate Selected Objects"));
    QFormLayout form(&dialog);
    QLabel coordinates(QStringLiteral("%1 objects · %2").arg(edits.size()).arg(coordinateSystem), &dialog);
    coordinates.setTextFormat(Qt::PlainText);
    form.addRow(&coordinates);

    constexpr auto limit = static_cast<double>(std::numeric_limits<float>::max());
    std::array<QDoubleSpinBox*, 3> fields{};
    const std::array axes{QStringLiteral("X offset"), QStringLiteral("Y offset"), QStringLiteral("Z offset")};
    for (std::size_t axis = 0; axis < fields.size(); ++axis) {
        auto* field = new QDoubleSpinBox(&dialog);
        field->setDecimals(6);
        field->setRange(-limit, limit);
        field->setSingleStep(0.1);
        field->setKeyboardTracking(false);
        field->setAccessibleName(axes[axis]);
        field->setEnabled(editableAxes[axis]);
        form.addRow(axes[axis], field);
        fields[axis] = field;
    }

    QLabel errorLabel(&dialog);
    errorLabel.setTextFormat(Qt::PlainText);
    errorLabel.setWordWrap(true);
    errorLabel.hide();
    form.addRow(&errorLabel);
    QDialogButtonBox buttons(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    buttons.button(QDialogButtonBox::Ok)->setText(QStringLiteral("Move Objects"));
    form.addRow(&buttons);

    const auto updateOffsets = [&] {
        for (auto& edit : edits) {
            for (std::size_t axis = 0; axis < fields.size(); ++axis) {
                edit.after.translation[axis] = edit.before.transform.translation[axis] + static_cast<float>(fields[axis]->value());
            }
        }
    };
    const auto showError = [&](const std::string& error) {
        errorLabel.setText(QString::fromStdString(error));
        errorLabel.setVisible(!error.empty());
    };

    if (commands.supportsBatchPreview()) {
        for (auto* field : fields) {
            QObject::connect(field, &QDoubleSpinBox::valueChanged, &dialog, [&](double) {
                updateOffsets();
                commands.cancel();
                std::string error;
                commands.previewBatch(edits, error);
                showError(error);
            });
        }
    }
    QObject::connect(&buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    QObject::connect(&buttons, &QDialogButtonBox::accepted, &dialog, [&] {
        for (auto* field : fields) {
            field->interpretText();
        }
        updateOffsets();
        commands.cancel();
        if (std::ranges::none_of(edits, [](const auto& edit) { return edit.after != edit.before.transform; })) {
            dialog.reject();
            return;
        }
        std::string error;
        if (!commands.applyBatch(edits, error)) {
            showError(error);
            return;
        }
        dialog.accept();
    });

    const bool saved = dialog.exec() == QDialog::Accepted;
    commands.cancel();
    return saved;
}

} // namespace engine::editor::qt
