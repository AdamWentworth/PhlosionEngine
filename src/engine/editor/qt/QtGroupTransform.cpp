#include "QtGroupTransform.h"

#include "engine/editor/EditorSceneTransforms.h"

#include <QCheckBox>
#include <QHeaderView>
#include <QScopeGuard>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QLabel>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSpinBox>

#include <algorithm>
#include <functional>
#include <limits>
#include <utility>

namespace engine::editor::qt {
namespace {

class AffectedObjects final : public QTreeWidget {
public:
    explicit AffectedObjects(QWidget* parent) : QTreeWidget(parent) {
        setAccessibleName(QStringLiteral("Other objects affected"));
        setRootIsDecorated(false);
        setUniformRowHeights(true);
        setSelectionMode(QAbstractItemView::NoSelection);
        setMaximumHeight(126);
        hide();
    }

    void display(std::span<const SceneTransformEdit> edits) {
        clear();
        setVisible(!edits.empty());
        if (edits.empty()) return;
        setHeaderLabel(QStringLiteral("Also affected (%1)").arg(edits.size()));
        for (const auto& edit : edits) {
            const auto id = QString::fromStdString(edit.before.stableId);
            auto* item = new QTreeWidgetItem(this, {id});
            item->setToolTip(0, id);
        }
    }
};

class GroupTransformDialog final : public QDialog {
public:
    GroupTransformDialog(QWidget& owner, const QString& title, const QString& coordinateSystem,
                         std::span<SceneTransformEdit> edits, EditorSceneTransforms& commands)
        : QDialog(&owner), form(this), edits_(edits), commands_(commands) {
        setWindowTitle(title);
        const auto count = edits.size() == 1 ? QStringLiteral("1 object") : QStringLiteral("%1 objects").arg(edits.size());
        auto* context = new QLabel(count + QStringLiteral(" · ") + coordinateSystem, this);
        context->setTextFormat(Qt::PlainText);
        form.addRow(context);
    }

    void edit(const QString& action, std::function<bool(std::string&)> prepare, std::function<void()> flush = {}) {
        prepare_ = std::move(prepare);
        affected_ = new AffectedObjects(this);
        form.addRow(affected_);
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
            } else if (recheck(error) && commands_.applyBatch(edits_, error)) {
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
        dependents_.clear();
        if (prepare_(error)) commands_.previewWithDependents(edits_, dependents_, error);
        affected_->display(dependents_);
        showError(error);
    }

    bool confirm() {
        const bool saved = exec() == QDialog::Accepted;
        commands_.cancel();
        return saved;
    }

    QFormLayout form;

private:
    bool recheck(std::string& error) {
        if (!commands_.supportsBatchPreview()) return true;
        std::vector<SceneTransformEdit> current;
        if (!commands_.previewWithDependents(edits_, current, error)) return false;
        commands_.cancel();
        if (dependents_ == current) return true;
        error = "The other affected objects changed. Reopen the selection to review them.";
        return false;
    }

    void showError(const std::string& error) {
        error_->setText(QString::fromStdString(error));
        error_->setVisible(!error.empty());
    }

    std::span<SceneTransformEdit> edits_;
    EditorSceneTransforms& commands_;
    std::function<bool(std::string&)> prepare_;
    std::vector<SceneTransformEdit> dependents_;
    AffectedObjects* affected_ = nullptr;
    QLabel* error_ = nullptr;
};

QDoubleSpinBox* gapField(QFormLayout& form) {
    auto* gap = new QDoubleSpinBox(form.parentWidget());
    gap->setObjectName(QStringLiteral("meshGap"));
    gap->setAccessibleName(QStringLiteral("Gap between meshes"));
    gap->setDecimals(6);
    gap->setRange(0, static_cast<double>(std::numeric_limits<float>::max()));
    gap->setSingleStep(0.01);
    gap->setKeyboardTracking(false);
    form.addRow(QStringLiteral("Edge gap"), gap);
    form.setRowVisible(gap, false);
    return gap;
}

std::array<QDoubleSpinBox*, 3> offsetFields(QFormLayout& form, const std::array<bool, 3>& editableAxes) {
    constexpr auto limit = static_cast<double>(std::numeric_limits<float>::max());
    std::array<QDoubleSpinBox*, 3> fields{};
    const std::array axes{QStringLiteral("X offset"), QStringLiteral("Y offset"), QStringLiteral("Z offset")};
    for (std::size_t axis = 0; axis < fields.size(); ++axis) {
        auto* field = new QDoubleSpinBox(form.parentWidget());
        field->setDecimals(6);
        field->setRange(-limit, limit);
        field->setSingleStep(0.1);
        field->setKeyboardTracking(false);
        field->setAccessibleName(axes[axis]);
        field->setEnabled(editableAxes[axis]);
        form.addRow(axes[axis], field);
        fields[axis] = field;
    }
    return fields;
}

} // namespace

bool showPlacementCheck(QWidget& owner, std::span<const SceneTransformEdit> selection, EditorSceneTransforms& commands,
    IEditorProjectRuntime& runtime, ResolveEditorSurfaceSnapFn resolve, CheckEditorScenePlacementFn inspect,
    PlacementSelection& selectionResult) {
    selectionResult = {};
    if (selection.empty() || !inspect || commands.hasPreview()) return false;
    const auto revert = qScopeGuard([&] { commands.cancel(); });
    std::vector<const char*> ids;
    for (const auto& edit : selection) ids.push_back(edit.before.stableId.c_str());
    std::string reason;
    const auto proposal = commands.proposeSurfaceSnap(selection, resolve, reason);
    const auto moved = proposal ? std::ranges::count_if(*proposal, [](const auto& edit) {
        return edit.before.transform != edit.after;
    }) : 0;

    QDialog dialog(&owner);
    dialog.setWindowTitle(QStringLiteral("Check Placement"));
    dialog.resize(840, 410);
    QVBoxLayout layout(&dialog);
    QLabel heading(&dialog);
    heading.setTextFormat(Qt::PlainText);
    layout.addWidget(&heading);
    QTreeWidget table(&dialog);
    table.setAccessibleName(QStringLiteral("Placement checks"));
    table.setSelectionMode(QAbstractItemView::SingleSelection);
    table.setSelectionBehavior(QAbstractItemView::SelectRows);
    table.setRootIsDecorated(false);
    table.setHeaderLabels({QStringLiteral("Object"), QStringLiteral("Support"), QStringLiteral("Gap"),
                           QStringLiteral("Edges supported"), QStringLiteral("Clearance")});
    table.header()->setSectionResizeMode(QHeaderView::ResizeToContents);
    table.header()->setStretchLastSection(true);
    layout.addWidget(&table, 1);
    QLabel hint(QStringLiteral("Edge samples and bounds flag possible issues. Check the fit in Scene before saving."), &dialog);
    hint.setWordWrap(true);
    layout.addWidget(&hint);
    QHBoxLayout pairTools;
    QComboBox obstacles(&dialog);
    obstacles.setObjectName(QStringLiteral("placementObstacles"));
    obstacles.setAccessibleName(QStringLiteral("Obstacles for the selected object"));
    obstacles.setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    QPushButton frame(QStringLiteral("Frame Pair in Scene"), &dialog);
    frame.setObjectName(QStringLiteral("framePlacementPair"));
    frame.setAutoDefault(false);
    pairTools.addWidget(&obstacles, 1);
    pairTools.addWidget(&frame);
    layout.addLayout(&pairTools);
    QCheckBox preview(QStringLiteral("Preview Snap to Surface (%1 moving)").arg(moved), &dialog);
    preview.setEnabled(moved && commands.supportsBatchPreview());
    layout.addWidget(&preview);
    AffectedObjects affected(&dialog);
    layout.addWidget(&affected);
    std::vector<SceneTransformEdit> dependents;
    QLabel message(&dialog);
    message.setWordWrap(true);
    message.setTextFormat(Qt::PlainText);
    layout.addWidget(&message);
    QDialogButtonBox buttons(QDialogButtonBox::Save | QDialogButtonBox::Cancel, &dialog);
    auto* save = buttons.button(QDialogButtonBox::Save);
    save->setText(QStringLiteral("Save Snap"));
    auto* select = buttons.addButton(QStringLiteral("Select Flagged Objects"), QDialogButtonBox::ActionRole);
    layout.addWidget(&buttons);
    std::vector<ScenePlacementCheck> checks;
    std::vector<std::string> flagged;
    const auto showObstacles = [&] {
        obstacles.clear();
        const int row = table.indexOfTopLevelItem(table.currentItem());
        const bool active = row >= 0 && static_cast<std::size_t>(row) < checks.size();
        if (active) {
            for (const auto& other : checks[row].conflicts) {
                if (other.stableId.empty() || other.stableId == ids[row]) continue;
                const auto id = QByteArray::fromStdString(other.stableId);
                const auto label = QString::fromStdString(other.reason + " · " + other.name);
                obstacles.addItem(label + QStringLiteral("   —   ") + QString::fromUtf8(id), id);
                obstacles.setItemData(obstacles.count() - 1, QString::fromUtf8(id), Qt::ToolTipRole);
            }
        }
        const bool hasPair = obstacles.count() > 0;
        obstacles.setVisible(hasPair);
        frame.setVisible(hasPair);
        frame.setEnabled(hasPair && !preview.isChecked());
        frame.setToolTip(preview.isChecked()
            ? QStringLiteral("Turn off the snap preview to inspect the current placement.")
            : QStringLiteral("Select both objects and frame their current positions without saving."));
    };
    QObject::connect(&table, &QTreeWidget::currentItemChanged, &frame, showObstacles);
    QObject::connect(&frame, &QPushButton::clicked, &dialog, [&] {
        const int row = table.indexOfTopLevelItem(table.currentItem());
        const auto other = obstacles.currentData().toByteArray();
        if (preview.isChecked() || row < 0 || static_cast<std::size_t>(row) >= ids.size() || other.isEmpty()) return;
        selectionResult = {{ids[row], other.toStdString()}, true};
        dialog.reject();
    });
    const auto query = [&](auto& output) {
        output.assign(ids.size(), ScenePlacementCheck{});
        return inspect(&runtime, ids.data(), ids.size(), output.data(), &reason);
    };
    const auto fail = [&] {
        commands.cancel();
        save->setEnabled(false);
        select->setEnabled(false);
        const QSignalBlocker stop(&preview);
        preview.setChecked(false);
        preview.setEnabled(false);
        table.clear();
        showObstacles();
        affected.hide();
        heading.setText(QStringLiteral("Review unavailable"));
        message.setText(reason.empty() ? QStringLiteral("Unable to inspect this selection.") : QString::fromStdString(reason));
        message.show();
    };
    const auto refresh = [&] {
        commands.cancel();
        const bool staged = preview.isChecked();
        dependents.clear();
        if ((staged && !commands.previewWithDependents(*proposal, dependents, reason)) || !query(checks)) {
            fail();
            return;
        }
        affected.display(dependents);
        flagged.clear();
        const int previousRow = table.indexOfTopLevelItem(table.currentItem());
        table.clear();
        QTreeWidgetItem* firstConflict = nullptr;
        for (std::size_t i = 0; i < checks.size(); ++i) {
            const auto& item = checks[i];
            const auto support = item.gap ? QString::fromStdString(item.supportName) : QStringLiteral("No flat support");
            const auto gap = item.gap ? QString::number(*item.gap, 'g', 4) : QStringLiteral("—");
            const auto edges = item.samples ? QStringLiteral("%1 / %2").arg(item.supported).arg(item.samples)
                                            : QStringLiteral("—");
            QStringList warnings;
            for (const auto& conflict : item.conflicts)
                warnings << QString::fromStdString(conflict.reason + " · " + conflict.name);
            const bool issue = !item.gap || *item.gap != 0 || !item.samples || item.supported != item.samples || !warnings.empty();
            if (issue) flagged.emplace_back(ids[i]);
            auto* row = new QTreeWidgetItem(&table, {QString::fromStdString(item.name), support, gap, edges,
                warnings.isEmpty() ? QStringLiteral("No crossing found") : warnings.join(QStringLiteral(", "))});
            if (proposal) {
                const auto position = [](const auto& p) {
                    return QStringLiteral("(%1, %2, %3)").arg(p[0], 0, 'g', 6).arg(p[1], 0, 'g', 6).arg(p[2], 0, 'g', 6);
                };
                const auto& edit = proposal->at(i);
                row->setToolTip(2, position(edit.before.transform.translation) + QStringLiteral(" → ") + position(edit.after.translation));
            }
            row->setToolTip(0, QString::fromUtf8(ids[i]));
            row->setToolTip(1, QString::fromStdString(item.supportId));
            row->setToolTip(4, warnings.join(QLatin1Char('\n')));
            if (!warnings.empty() && !firstConflict) firstConflict = row;
            if (issue) {
                auto font = row->font(0);
                font.setBold(true);
                row->setFont(0, font);
            }
        }
        auto* initial = previousRow >= 0 ? table.topLevelItem(previousRow) : firstConflict;
        table.setCurrentItem(initial ? initial : table.topLevelItem(0));
        heading.setText(QStringLiteral("%1   ·   %2 of %3 flagged   ·   %4")
            .arg(staged ? QStringLiteral("Snap preview") : QStringLiteral("Current placement"))
            .arg(flagged.size()).arg(ids.size()).arg(QString::fromStdString(selection.front().before.coordinateSystem)));
        message.setText(proposal ? QString() : QString::fromStdString(reason));
        message.setVisible(!proposal);
        select->setEnabled(!flagged.empty());
        save->setEnabled(staged);
    };
    QObject::connect(&preview, &QCheckBox::toggled, &dialog, refresh);
    QObject::connect(select, &QPushButton::clicked, &dialog, [&] { selectionResult.ids = flagged; dialog.reject(); });
    QObject::connect(&buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    QObject::connect(&buttons, &QDialogButtonBox::accepted, &dialog, [&] {
        commands.cancel();
        // Recheck both the drop and the surrounding objects before the single save.
        std::vector<ScenePlacementCheck> current;
        std::vector<SceneTransformEdit> related;
        if (!proposal || commands.proposeSurfaceSnap(selection, resolve, reason) != proposal ||
            !commands.previewWithDependents(*proposal, related, reason) || related != dependents ||
            !query(current) || current != checks) {
            if (reason.empty()) reason = "Placement changed. Close and check it again.";
            fail();
            return;
        }
        commands.cancel();
        if (!commands.applyBatch(*proposal, reason)) {
            fail();
            return;
        }
        dialog.accept();
    });
    refresh();
    return dialog.exec() == QDialog::Accepted;
}

bool showRepeatSelectionDialog(QWidget& owner, const QString& coordinateSystem, std::span<const char* const> ids,
    IEditorProjectRuntime& runtime, const EditorSceneRepeatTools& tools, std::vector<std::string>& created,
    MeasureEditorSceneMeshFn measure) {
    created.clear();
    const auto limit = tools.maxCopies(&runtime, ids.data(), ids.size());
    if (!limit) return false;
    QDialog dialog(&owner);
    dialog.setWindowTitle(QStringLiteral("Repeat Selection"));
    QFormLayout form(&dialog);
    auto* context = new QLabel(QStringLiteral("Offset per copy · %1").arg(coordinateSystem), &dialog);
    context->setTextFormat(Qt::PlainText);
    form.addRow(context);
    auto* copies = new QSpinBox(&dialog);
    copies->setRange(1, static_cast<int>(std::min<std::uint32_t>(limit, std::numeric_limits<int>::max())));
    copies->setAccessibleName(QStringLiteral("Copies"));
    copies->setKeyboardTracking(false);
    form.addRow(QStringLiteral("Copies"), copies);
    const auto measureSelection = [&] {
        std::vector<SceneMeshBounds> bounds;
        if (measure) for (const auto* id : ids) {
            if (!measure(&runtime, id, &bounds.emplace_back())) return std::vector<SceneMeshBounds>{};
        }
        return bounds;
    };
    const auto bounds = measureSelection();
    QComboBox* direction = nullptr;
    QDoubleSpinBox* gap = nullptr;
    if (!bounds.empty()) {
        direction = new QComboBox(&dialog);
        direction->setObjectName(QStringLiteral("repeatDirection"));
        direction->addItems({QStringLiteral("Manual offsets"), QStringLiteral("Along +X"), QStringLiteral("Along −X"),
            QStringLiteral("Along +Y"), QStringLiteral("Along −Y"), QStringLiteral("Along +Z"), QStringLiteral("Along −Z")});
        form.addRow(QStringLiteral("Spacing"), direction);
        gap = gapField(form);
    }
    const auto fields = offsetFields(form, {true, true, true});
    fields[0]->setValue(1);
    auto* message = new QLabel(&dialog);
    message->setTextFormat(Qt::PlainText);
    message->setWordWrap(true);
    form.addRow(message);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    auto* save = buttons->button(QDialogButtonBox::Ok);
    form.addRow(buttons);
    bool staged = false;
    const auto cancel = [&] {
        if (staged) tools.preview(&runtime, nullptr, nullptr);
        staged = false;
    };
    const auto request = [&]() -> std::optional<EditorSceneRepeat> {
        EditorSceneRepeat repeat{ids.data(), ids.size(), static_cast<std::uint32_t>(copies->value()), {}};
        if (direction && direction->currentIndex() > 0) {
            const auto mode = static_cast<std::size_t>(direction->currentIndex() - 1);
            const auto distance = sceneRepeatDistance(bounds, mode / 2, gap->value());
            if (!distance || measureSelection() != bounds) return std::nullopt;
            repeat.offset[mode / 2] = mode % 2 ? -*distance : *distance;
        } else {
            for (std::size_t i = 0; i < fields.size(); ++i)
                repeat.offset[i] = static_cast<float>(fields[i]->value());
        }
        return repeat;
    };
    const auto invalid = [&] {
        save->setEnabled(false);
        message->setText(QStringLiteral("The mesh measurements changed or the repeat distance is invalid."));
        message->show();
    };
    const auto preview = [&] {
        cancel();
        const auto repeat = request();
        std::string error;
        if (!repeat) return invalid();
        staged = tools.preview(&runtime, &*repeat, &error);
        save->setEnabled(staged);
        save->setText(QStringLiteral("Create %1").arg(repeat->count * repeat->copies));
        message->setText(QString::fromStdString(error));
        message->setVisible(!error.empty());
    };
    if (direction) {
        QObject::connect(direction, &QComboBox::currentIndexChanged, &dialog, [&] {
            const bool automatic = direction->currentIndex() > 0;
            form.setRowVisible(gap, automatic);
            for (auto* field : fields) form.setRowVisible(field, !automatic);
            preview();
        });
        QObject::connect(gap, &QDoubleSpinBox::valueChanged, &dialog, preview);
    }
    for (auto* field : fields) QObject::connect(field, &QDoubleSpinBox::valueChanged, &dialog, preview);
    QObject::connect(copies, &QSpinBox::valueChanged, &dialog, preview);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, [&] {
        copies->interpretText();
        for (auto* field : fields) field->interpretText();
        if (gap) gap->interpretText();
        std::string error;
        cancel();
        const auto repeat = request();
        if (!repeat) return invalid();
        if (tools.apply(&runtime, *repeat, &created, &error)) dialog.accept();
        else {
            message->setText(QString::fromStdString(error));
            message->show();
        }
    });
    preview();
    const bool saved = dialog.exec() == QDialog::Accepted;
    cancel();
    return saved;
}

bool showTranslateSelectionDialog(QWidget& owner, const QString& coordinateSystem,
    const std::array<bool, 3>& editableAxes, std::span<SceneTransformEdit> edits, EditorSceneTransforms& commands) {
    GroupTransformDialog dialog(owner, QStringLiteral("Translate Selected Objects"), coordinateSystem, edits, commands);
    const auto fields = offsetFields(dialog.form, editableAxes);

    dialog.edit(edits.size() == 1 ? QStringLiteral("Move Object") : QStringLiteral("Move Objects"), [&](std::string&) {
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
    using Mode = ScenePositionArrangement;
    const auto bounds = commands.measure(edits);
    const int edgeStart = mode->count();
    if (!bounds.empty()) {
        mode->addItem(QStringLiteral("Align low edges"), static_cast<int>(Mode::AlignLowEdge));
        mode->addItem(QStringLiteral("Align mesh centers"), static_cast<int>(Mode::AlignBoundsCenter));
        mode->addItem(QStringLiteral("Align high edges"), static_cast<int>(Mode::AlignHighEdge));
        if (edits.size() >= 3)
            mode->addItem(QStringLiteral("Equal gaps within span"), static_cast<int>(Mode::EqualGaps));
        mode->addItem(QStringLiteral("Fixed gap from low edge"), static_cast<int>(Mode::FixedGap));
    }
    mode->setCurrentIndex(1);
    dialog.form.addRow(QStringLiteral("Arrangement"), mode);
    auto* gap = bounds.empty() ? nullptr : gapField(dialog.form);
    dialog.edit(QStringLiteral("Arrange Objects"), [&](std::string& error) {
        if (mode->currentIndex() >= edgeStart && commands.measure(edits) != bounds) {
            error = "Mesh measurements changed. Reopen Arrange Selected Objects.";
            return false;
        }
        return arrangeScenePositions(edits, static_cast<std::size_t>(axis->currentData().toInt()),
            static_cast<Mode>(mode->currentData().toInt()), error, bounds, gap ? gap->value() : 0);
    }, [&] { if (gap) gap->interpretText(); });
    if (gap) QObject::connect(gap, &QDoubleSpinBox::valueChanged, &dialog, [&] { dialog.preview(); });
    QObject::connect(axis, &QComboBox::currentIndexChanged, &dialog, [&] { dialog.preview(); });
    QObject::connect(mode, &QComboBox::currentIndexChanged, &dialog, [&] {
        if (gap) dialog.form.setRowVisible(gap, mode->currentData().toInt() == static_cast<int>(Mode::FixedGap));
        dialog.preview();
    });
    dialog.preview();
    return dialog.confirm();
}

} // namespace engine::editor::qt
