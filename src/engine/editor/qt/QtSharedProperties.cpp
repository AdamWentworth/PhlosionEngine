#include "QtSharedProperties.h"

#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <algorithm>
#include <charconv>
#include <cmath>
#include <limits>

namespace engine::editor::qt {
namespace {
using Column = std::vector<const ActorInspectorField*>;

std::vector<Column> commonFields(std::span<const PropertyTarget> targets) {
    std::vector<Column> result;
    for (const auto& key : targets.front().details.fields) {
        if (key.readOnly || key.textValue) continue;
        Column column;
        for (const auto& target : targets) {
            const auto& details = target.details;
            const auto it = std::ranges::find(details.fields, key.id, &ProjectCommandField::id);
            if (it == details.fields.end() || it->readOnly || it->textValue || it->kind != key.kind ||
                it->name != key.name || it->section != key.section ||
                details.category != targets.front().details.category) break;
            column.push_back(&*it);
        }
        if (column.size() == targets.size()) result.push_back(std::move(column));
    }
    return result;
}

QString number(float value) {
    char buffer[64];
    const auto end = std::to_chars(buffer, buffer + sizeof(buffer), value).ptr;
    return QString::fromLatin1(buffer, end - buffer);
}

QString display(const ActorFieldValue& value) {
    if (const auto* real = std::get_if<float>(&value)) return number(*real);
    return std::get<bool>(value) ? QStringLiteral("On") : QStringLiteral("Off");
}
} // namespace

bool editSharedProperties(QWidget& owner, IEditorProjectRuntime& runtime, const EditorSharedPropertyTools& tools,
                          std::span<const PropertyTarget> targets, std::string& error) {
    error.clear();
    if (targets.size() < 2) return false;
    const auto columns = commonFields(targets);
    if (columns.empty()) {
        error = "These objects have no editable Inspector fields in common.";
        return false;
    }
    QDialog dialog(&owner);
    dialog.setWindowTitle(QStringLiteral("Edit Shared Properties"));
    dialog.resize(680, 490);
    auto* layout = new QVBoxLayout(&dialog);
    auto* form = new QFormLayout;
    layout->addLayout(form);
    auto* property = new QComboBox(&dialog);
    property->setObjectName(QStringLiteral("sharedProperty"));
    for (const auto& column : columns) {
        const auto& field = *column.front();
        const auto& section = field.section.empty() ? targets.front().details.category : field.section;
        property->addItem(QString::fromStdString(section.empty() ? field.name : section + " / " + field.name));
    }
    form->addRow(QStringLiteral("Property"), property);
    auto* operation = new QComboBox(&dialog);
    operation->setObjectName(QStringLiteral("sharedOperation"));
    operation->addItems({QStringLiteral("Set value"), QStringLiteral("Add"), QStringLiteral("Scale to (%)")});
    auto* input = new QLineEdit(&dialog);
    input->setObjectName(QStringLiteral("sharedNumber"));
    input->setClearButtonEnabled(true);
    auto* toggle = new QComboBox(&dialog);
    toggle->setObjectName(QStringLiteral("sharedToggle"));
    toggle->addItems({QStringLiteral("Choose a value"), QStringLiteral("On"), QStringLiteral("Off")});
    form->addRow(QStringLiteral("Operation"), operation);
    form->addRow(QStringLiteral("Value"), input);
    form->addRow(QStringLiteral("Value"), toggle);
    auto* hint = new QLabel(&dialog);
    hint->setWordWrap(true);
    layout->addWidget(hint);
    auto* table = new QTreeWidget(&dialog);
    table->setRootIsDecorated(false);
    table->setHeaderLabels({QStringLiteral("Object"), QStringLiteral("Saved"), QStringLiteral("Proposed")});
    table->header()->setStretchLastSection(false);
    table->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    table->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    table->header()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    layout->addWidget(table, 1);
    for (const auto& target : targets) {
        auto* row = new QTreeWidgetItem(table, {QString::fromStdString(target.name)});
        row->setToolTip(0, QString::fromStdString(target.id));
    }
    auto* status = new QLabel(&dialog);
    status->setWordWrap(true);
    status->setTextFormat(Qt::PlainText);
    layout->addWidget(status);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, &dialog);
    auto* preview = buttons->addButton(QStringLiteral("Preview"), QDialogButtonBox::ActionRole);
    preview->setObjectName(QStringLiteral("sharedPreview"));
    auto* save = buttons->button(QDialogButtonBox::Save);
    for (auto* button : buttons->buttons()) static_cast<QPushButton*>(button)->setAutoDefault(false);
    layout->addWidget(buttons);

    bool staged = false;
    std::vector<SharedPropertyChange> edits;
    std::vector<std::string> affected;
    const auto selected = [&]() -> const Column& { return columns[property->currentIndex()]; };
    const auto discard = [&] {
        if (!staged) return;
        tools.preview(&runtime, nullptr, {}, nullptr, nullptr);
        staged = false;
        affected.clear();
        while (table->topLevelItemCount() > static_cast<int>(targets.size()))
            delete table->takeTopLevelItem(table->topLevelItemCount() - 1);
    };
    const auto refresh = [&] {
        discard();
        save->setEnabled(false);
        edits.clear();
        const auto& fields = selected();
        const bool numeric = fields.front()->kind == EditorProjectCommandFieldKind::Float;
        bool valid = false;
        const auto operand = input->text().trimmed().toDouble(&valid);
        valid = numeric ? valid && std::isfinite(operand) : toggle->currentIndex() > 0;
        int changed = 0, invalid = 0;
        for (int i = 0; i < static_cast<int>(targets.size()); ++i) {
            const auto& field = *fields[i];
            auto& edit = edits.emplace_back();
            edit.actor = targets[i].id;
            edit.before = numeric ? ActorFieldValue(field.defaultFloat) : ActorFieldValue(field.defaultBoolean);
            auto* row = table->topLevelItem(i);
            row->setText(1, display(edit.before));
            QString next;
            if (valid && numeric) {
                double value = operand;
                if (operation->currentIndex() == 1) value += field.defaultFloat;
                if (operation->currentIndex() == 2) value = field.defaultFloat * (operand / 100.);
                if (!std::isfinite(value) || std::abs(value) > std::numeric_limits<float>::max() ||
                    static_cast<float>(value) < field.minimum || static_cast<float>(value) > field.maximum) {
                    next = QStringLiteral("Outside %1 to %2").arg(number(field.minimum), number(field.maximum));
                    ++invalid;
                } else {
                    edit.after = static_cast<float>(value);
                }
            } else if (valid) edit.after = toggle->currentIndex() == 1;
            if (valid && next.isEmpty()) {
                if (edit.before != edit.after) ++changed;
                next = display(edit.after);
            }
            row->setText(2, next);
        }
        preview->setEnabled(valid && !invalid && changed > 0);
        status->setText(!valid ? (numeric ? QStringLiteral("Enter a finite number.") : QStringLiteral("Choose On or Off."))
            : invalid ? QStringLiteral("Outside the allowed range for %1 objects. No changes staged.").arg(invalid)
                      : QStringLiteral("%1 of %2 objects would change.").arg(changed).arg(targets.size()));
    };
    const auto choose = [&] {
        const auto& fields = selected();
        const auto& first = *fields.front();
        const bool numeric = first.kind == EditorProjectCommandFieldKind::Float;
        const bool mixed = std::ranges::any_of(fields, [&](const auto* f) {
            return numeric ? first.defaultFloat != f->defaultFloat : first.defaultBoolean != f->defaultBoolean;
        });
        form->setRowVisible(operation, numeric);
        form->setRowVisible(input, numeric);
        form->setRowVisible(toggle, !numeric);
        operation->setCurrentIndex(0);
        toggle->setCurrentIndex(mixed ? 0 : first.defaultBoolean ? 1 : 2);
        input->setText(numeric && !mixed ? number(first.defaultFloat) : QString{});
        auto text = mixed ? QStringLiteral("Mixed values") : QStringLiteral("Same value on all selected objects");
        if (numeric) {
            const float low = (*std::ranges::max_element(fields, {}, &ProjectCommandField::minimum))->minimum;
            const float high = (*std::ranges::min_element(fields, {}, &ProjectCommandField::maximum))->maximum;
            text += low <= high ? QStringLiteral("   ·   Common range %1 to %2").arg(number(low), number(high))
                                : QStringLiteral("   ·   No common range");
        }
        hint->setText(text);
        refresh();
    };
    QObject::connect(property, &QComboBox::currentIndexChanged, &dialog, choose);
    QObject::connect(operation, &QComboBox::currentIndexChanged, &dialog, [&] {
        input->clear();
        input->setPlaceholderText(operation->currentIndex() == 2 ? QStringLiteral("100 keeps the original values")
            : operation->currentIndex() == 1 ? QStringLiteral("Amount to add, e.g. -0.1") : QString{});
        refresh();
    });
    QObject::connect(toggle, &QComboBox::currentIndexChanged, &dialog, refresh);
    QObject::connect(input, &QLineEdit::textChanged, &dialog, refresh);
    QObject::connect(preview, &QPushButton::clicked, &dialog, [&] {
        std::string reason;
        affected.clear();
        if (!tools.preview(&runtime, selected().front()->id.c_str(), edits, &affected, &reason)) {
            status->setText(QString::fromStdString(reason.empty() ? "The project rejected this preview." : reason));
            return;
        }
        staged = true;
        for (const auto& id : affected)
            new QTreeWidgetItem(table, {QString::fromStdString(id), {}, QStringLiteral("Follows parent")});
        preview->setEnabled(false);
        save->setEnabled(true);
        status->setText(QStringLiteral("Preview active. %1 attached objects also change. Save creates one undo step.")
                            .arg(affected.size()));
    });
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, [&] {
        if (!staged) return;
        std::string reason;
        if (!tools.save(&runtime, selected().front()->id.c_str(), edits, affected, &reason)) {
            refresh();
            status->setText(QString::fromStdString(reason.empty() ? "The project rejected this edit." : reason));
            return;
        }
        staged = false;
        dialog.accept();
    });
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    choose();
    const bool saved = dialog.exec() == QDialog::Accepted;
    discard();
    return saved;
}

} // namespace engine::editor::qt
