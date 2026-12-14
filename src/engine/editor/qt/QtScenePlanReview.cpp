#include "QtScenePlanReview.h"

#include "engine/editor/EditorSceneTransformScript.h"

#include <QDialog>
#include <QDialogButtonBox>
#include <QHeaderView>
#include <QLabel>
#include <QPushButton>
#include <QScopeGuard>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace engine::editor::qt {
namespace {

QString coordinates(const std::array<float, 3>& values) {
    return QStringLiteral("%1, %2, %3").arg(QString::number(values[0], 'g', 9),
        QString::number(values[1], 'g', 9), QString::number(values[2], 'g', 9));
}

void appendChange(QTreeWidgetItem& tree, const SceneTransformEdit& edit) {
    auto* object = new QTreeWidgetItem(&tree, {QString::fromStdString(edit.before.stableId)});
    const auto& before = edit.before.transform;
    const auto& after = edit.after;
    const auto addAxis = [&](const QString& name, const std::array<float, 3>& saved, const std::array<float, 3>& proposed) {
        if (saved != proposed) {
            new QTreeWidgetItem(object, {name, coordinates(saved), coordinates(proposed)});
        }
    };
    addAxis(QStringLiteral("Position"), before.translation, after.translation);
    addAxis(QStringLiteral("Rotation (degrees)"), before.rotationDegrees, after.rotationDegrees);
    addAxis(QStringLiteral("Scale"), before.scale, after.scale);
    if (before.suppressed != after.suppressed) {
        const auto visible = QStringLiteral("Visible");
        const auto hidden = QStringLiteral("Hidden");
        new QTreeWidgetItem(object, {QStringLiteral("Visibility"), before.suppressed ? hidden : visible,
            after.suppressed ? hidden : visible});
    }
    object->setExpanded(true);
}

} // namespace

bool reviewSceneTransformPlan(QWidget& owner, const GuardedSceneTransformPlan& plan,
                              const std::string& projectId, const std::string& sceneId,
                              EditorSceneTransforms& commands, QString& error) {
    error.clear();
    const auto edits = plan.resolve(projectId, sceneId, commands);
    std::size_t changed = 0;
    const SceneTransformEdit* single = nullptr;
    std::string reason;
    if (!commands.validateBatch(edits, reason)) {
        error = QString::fromStdString(reason);
        return false;
    }
    for (const auto& edit : edits) {
        if (edit.before.transform != edit.after) {
            ++changed;
            single = &edit;
        }
    }
    if (changed == 0) {
        error = QStringLiteral("The plan already matches the saved transforms.");
        return false;
    }

    const auto revert = qScopeGuard([&] { commands.cancel(); });
    const bool batch = commands.supportsBatchPreview();
    const bool canPreview = batch || changed == 1;
    std::vector<SceneTransformEdit> dependents;
    if ((batch && !plan.preview(edits, commands, dependents, reason)) ||
        (!batch && changed == 1 && commands.preview(single->before, single->after, reason) == SceneTransformPreview::Rejected)) {
        error = QString::fromStdString(reason);
        return false;
    }

    QDialog dialog(&owner);
    dialog.setWindowTitle(QStringLiteral("Review Scene Transform Plan"));
    dialog.resize(590, 390);
    QVBoxLayout layout(&dialog);
    QLabel status(QStringLiteral("Previewing changes in Scene"), &dialog);
    status.setVisible(canPreview);
    layout.addWidget(&status);
    QTreeWidget table(&dialog);
    table.setAccessibleName(QStringLiteral("Proposed scene transforms"));
    table.setHeaderLabels({QStringLiteral("Object or field"), QStringLiteral("Saved"), QStringLiteral("Proposed")});
    table.setUniformRowHeights(true);
    table.header()->setSectionResizeMode(QHeaderView::Stretch);
    for (const auto& edit : edits) {
        if (edit.before.transform != edit.after) {
            appendChange(*table.invisibleRootItem(), edit);
        }
    }
    if (!dependents.empty()) {
        auto* related = new QTreeWidgetItem(&table, {QStringLiteral("Also affected (%1)").arg(dependents.size())});
        for (const auto& edit : dependents) appendChange(*related, edit);
        related->setExpanded(true);
    }
    layout.addWidget(&table, 1);
    QLabel failure(&dialog);
    failure.setTextFormat(Qt::PlainText);
    failure.setWordWrap(true);
    failure.hide();
    layout.addWidget(&failure);
    QDialogButtonBox buttons(QDialogButtonBox::Save | QDialogButtonBox::Cancel, &dialog);
    buttons.button(QDialogButtonBox::Save)->setText(QStringLiteral("Save Changes"));
    layout.addWidget(&buttons);
    QObject::connect(&buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    QObject::connect(&buttons, &QDialogButtonBox::accepted, &dialog, [&] {
        commands.cancel();
        status.hide();
        try {
            if (plan.resolve(projectId, sceneId, commands) != edits) {
                failure.setText(QStringLiteral("The scene changed during review. Prepare the plan again."));
                failure.show();
                return;
            }
        } catch (const std::exception& e) {
            failure.setText(QString::fromUtf8(e.what()));
            failure.show();
            return;
        }
        if (batch) {
            std::vector<SceneTransformEdit> current;
            const bool checked = plan.preview(edits, commands, current, reason);
            commands.cancel();
            if (!checked || current != dependents) {
                failure.setText(checked ? QStringLiteral("The affected objects changed. Review the plan again.")
                                        : QString::fromStdString(reason));
                failure.show();
                return;
            }
        }
        if (!commands.applyBatch(edits, reason)) {
            failure.setText(QString::fromStdString(reason));
            failure.show();
            return;
        }
        dialog.accept();
    });
    return dialog.exec() == QDialog::Accepted;
}

} // namespace engine::editor::qt
