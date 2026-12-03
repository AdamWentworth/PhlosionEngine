#include "QtGroupTransform.h"

#include "engine/editor/EditorSceneTransforms.h"

#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QLabel>
#include <QPushButton>

#include <algorithm>
#include <functional>
#include <limits>
#include <utility>

namespace engine::editor::qt {
namespace {

class GroupTransformDialog final : public QDialog {
public:
    GroupTransformDialog(QWidget& owner, const QString& title, const QString& coordinateSystem,
                         std::span<SceneTransformEdit> edits, EditorSceneTransforms& commands)
        : QDialog(&owner), form(this), edits_(edits), commands_(commands) {
        setWindowTitle(title);
        auto* context = new QLabel(QStringLiteral("%1 objects · %2").arg(edits.size()).arg(coordinateSystem), this);
        context->setTextFormat(Qt::PlainText);
        form.addRow(context);
    }

    void edit(const QString& action, std::function<bool(std::string&)> prepare, std::function<void()> flush = {}) {
        prepare_ = std::move(prepare);
        error_ = new QLabel(this);
        error_->setTextFormat(Qt::PlainText);
        error_->setWordWrap(true);
        error_->hide();
        form.addRow(error_);
        auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
        buttons->button(QDialogButtonBox::Ok)->setText(action);
        form.addRow(buttons);
        connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
        connect(buttons, &QDialogButtonBox::accepted, this, [this, flush = std::move(flush)] {
            if (flush) {
                flush();
            }
            commands_.cancel();
            std::string error;
            if (!prepare_(error)) {
                showError(error);
            } else if (std::ranges::none_of(edits_, [](const auto& edit) { return edit.after != edit.before.transform; })) {
                reject();
            } else if (commands_.applyBatch(edits_, error)) {
                accept();
            } else {
                showError(error);
            }
        });
    }

    void preview() {
        if (!commands_.supportsBatchPreview()) {
            return;
        }
        commands_.cancel();
        std::string error;
        if (prepare_(error)) {
            commands_.previewBatch(edits_, error);
        }
        showError(error);
    }

    bool confirm() {
        const bool saved = exec() == QDialog::Accepted;
        commands_.cancel();
        return saved;
    }

    QFormLayout form;

private:
    void showError(const std::string& error) {
        error_->setText(QString::fromStdString(error));
        error_->setVisible(!error.empty());
    }

    std::span<SceneTransformEdit> edits_;
    EditorSceneTransforms& commands_;
    std::function<bool(std::string&)> prepare_;
    QLabel* error_ = nullptr;
};

} // namespace

bool showTranslateSelectionDialog(QWidget& owner, const QString& coordinateSystem,
    const std::array<bool, 3>& editableAxes, std::span<SceneTransformEdit> edits, EditorSceneTransforms& commands) {
    GroupTransformDialog dialog(owner, QStringLiteral("Translate Selected Objects"), coordinateSystem, edits, commands);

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
        dialog.form.addRow(axes[axis], field);
        fields[axis] = field;
    }

    dialog.edit(QStringLiteral("Move Objects"), [&](std::string&) {
        for (auto& edit : edits) {
            for (std::size_t axis = 0; axis < fields.size(); ++axis) {
                edit.after.translation[axis] = edit.before.transform.translation[axis] + static_cast<float>(fields[axis]->value());
            }
        }
        return true;
    }, [&] {
        for (auto* field : fields) {
            field->interpretText();
        }
    });
    for (auto* field : fields) {
        QObject::connect(field, &QDoubleSpinBox::valueChanged, &dialog, [&] { dialog.preview(); });
    }
    return dialog.confirm();
}

bool showArrangeSelectionDialog(QWidget& owner, const QString& coordinateSystem,
    const std::array<bool, 3>& editableAxes, std::span<SceneTransformEdit> edits, EditorSceneTransforms& commands) {
    if (edits.size() < 2 || std::ranges::none_of(editableAxes, [](bool editable) { return editable; })) {
        return false;
    }
    GroupTransformDialog dialog(owner, QStringLiteral("Arrange Selected Objects"), coordinateSystem, edits, commands);
    auto* axis = new QComboBox(&dialog);
    axis->setAccessibleName(QStringLiteral("Axis"));
    const std::array names{QStringLiteral("X"), QStringLiteral("Y"), QStringLiteral("Z")};
    for (std::size_t index = 0; index < names.size(); ++index) {
        if (editableAxes[index]) {
            axis->addItem(names[index], static_cast<int>(index));
        }
    }
    dialog.form.addRow(QStringLiteral("Axis"), axis);

    auto* mode = new QComboBox(&dialog);
    mode->setAccessibleName(QStringLiteral("Arrangement"));
    mode->addItem(QStringLiteral("Align to minimum origin"), static_cast<int>(ScenePositionArrangement::AlignMinimum));
    mode->addItem(QStringLiteral("Align to midpoint"), static_cast<int>(ScenePositionArrangement::AlignCenter));
    mode->addItem(QStringLiteral("Align to maximum origin"), static_cast<int>(ScenePositionArrangement::AlignMaximum));
    if (edits.size() >= 3) {
        mode->addItem(QStringLiteral("Distribute origins evenly"), static_cast<int>(ScenePositionArrangement::Distribute));
    }
    mode->setCurrentIndex(1);
    dialog.form.addRow(QStringLiteral("Arrangement"), mode);
    dialog.edit(QStringLiteral("Arrange Objects"), [&](std::string& error) {
        return arrangeScenePositions(edits, static_cast<std::size_t>(axis->currentData().toInt()),
            static_cast<ScenePositionArrangement>(mode->currentData().toInt()), error);
    });
    QObject::connect(axis, &QComboBox::currentIndexChanged, &dialog, [&] { dialog.preview(); });
    QObject::connect(mode, &QComboBox::currentIndexChanged, &dialog, [&] { dialog.preview(); });
    dialog.preview();
    return dialog.confirm();
}

} // namespace engine::editor::qt
