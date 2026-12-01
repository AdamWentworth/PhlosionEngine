#include "QtProjectCommands.h"

#include "engine/editor/EditorProjectPlugin.h"

#include <QAction>
#include <QCheckBox>
#include <QComboBox>
#include <QDockWidget>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QLabel>
#include <QMainWindow>
#include <QMessageBox>
#include <QPushButton>
#include <QScrollArea>
#include <QSet>
#include <QSignalBlocker>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

namespace engine::editor::qt {
namespace {

struct CommandField {
    QByteArray id;
    QString name;
    QString description;
    EditorProjectCommandFieldKind kind;
    bool defaultBoolean;
    float defaultFloat;
    float minimum;
    float maximum;
    float step;
};

struct Command {
    QByteArray id;
    QString name;
    QString category;
    QString description;
    QString button;
    QString confirmation;
    bool confirmationRequired;
    std::vector<CommandField> fields;
};

bool validField(const EditorProjectCommandField& field) {
    if (!field.id || !*field.id || !field.displayName || !*field.displayName) {
        return false;
    }
    return field.kind == EditorProjectCommandFieldKind::Boolean
        || (field.kind == EditorProjectCommandFieldKind::Float && std::isfinite(field.defaultFloat)
            && std::isfinite(field.minimumFloat) && std::isfinite(field.maximumFloat)
            && field.minimumFloat <= field.maximumFloat && std::isfinite(field.stepFloat) && field.stepFloat > 0);
}

class ProjectCommands final : public QWidget {
public:
    ProjectCommands(const IEditorProjectRuntime& runtime, ExecuteProjectCommand execute, QWidget* parent)
        : QWidget(parent), runtime_(runtime), execute_(std::move(execute)) {
        auto* layout = new QVBoxLayout(this);
        picker_ = new QComboBox(this);
        picker_->setAccessibleName(QStringLiteral("Project command"));
        picker_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        picker_->setMinimumContentsLength(15);
        layout->addWidget(picker_);
        auto* scroll = new QScrollArea(this);
        scroll->setFrameShape(QFrame::NoFrame);
        scroll->setWidgetResizable(true);
        auto* body = new QWidget(scroll);
        auto* contents = new QVBoxLayout(body);
        description_ = new QLabel(body);
        description_->setTextFormat(Qt::PlainText);
        description_->setWordWrap(true);
        contents->addWidget(description_);
        form_ = new QFormLayout;
        contents->addLayout(form_);
        run_ = new QPushButton(body);
        contents->addWidget(run_, 0, Qt::AlignLeft);
        contents->addStretch();
        scroll->setWidget(body);
        layout->addWidget(scroll, 1);
        connect(picker_, &QComboBox::currentIndexChanged, this, &ProjectCommands::showCommand);
        connect(run_, &QPushButton::clicked, this, &ProjectCommands::run);
    }

    bool reload() {
        const auto previous = picker_->currentData().toByteArray();
        const QSignalBlocker block(picker_);
        picker_->clear();
        commands_.clear();
        for (std::size_t index = 0; index < runtime_.projectCommandCount(); ++index) {
            const auto input = runtime_.projectCommand(index);
            if (!input.id || !*input.id || !input.displayName || !*input.displayName
                || (input.fieldCount > 0 && !input.fields) || picker_->findData(QByteArray(input.id)) != -1) {
                continue;
            }
            Command command{
                input.id, QString::fromUtf8(input.displayName), QString::fromUtf8(input.category),
                QString::fromUtf8(input.description), QString::fromUtf8(input.buttonLabel),
                QString::fromUtf8(input.confirmationText), input.confirmationRequired, {}
            };
            QSet<QByteArray> ids;
            for (std::size_t fieldIndex = 0; fieldIndex < input.fieldCount; ++fieldIndex) {
                const auto& field = input.fields[fieldIndex];
                if (!validField(field) || ids.contains(QByteArray(field.id))) {
                    break;
                }
                ids.insert(QByteArray(field.id));
                command.fields.push_back({field.id, QString::fromUtf8(field.displayName), QString::fromUtf8(field.description),
                    field.kind, field.defaultBoolean, field.defaultFloat, field.minimumFloat, field.maximumFloat, field.stepFloat});
            }
            if (command.fields.size() != input.fieldCount) {
                continue;
            }
            picker_->addItem(command.category.isEmpty() ? command.name
                : QStringLiteral("%1 / %2").arg(command.category, command.name), command.id);
            commands_.push_back(std::move(command));
        }
        picker_->setCurrentIndex(commands_.empty() ? -1 : std::max(0, picker_->findData(previous)));
        showCommand();
        return !commands_.empty();
    }

private:
    void showCommand() {
        while (form_->rowCount() > 0) {
            form_->removeRow(0);
        }
        inputs_.clear();
        const auto index = picker_->currentIndex();
        run_->setEnabled(index >= 0);
        if (index < 0) {
            description_->clear();
            run_->setText(QStringLiteral("Run"));
            return;
        }
        const auto& command = commands_[static_cast<std::size_t>(index)];
        description_->setText(command.description);
        description_->setVisible(!command.description.isEmpty());
        run_->setText(command.button.isEmpty() ? command.name : command.button);
        for (const auto& field : command.fields) {
            QWidget* input = nullptr;
            if (field.kind == EditorProjectCommandFieldKind::Boolean) {
                auto* check = new QCheckBox(this);
                check->setChecked(field.defaultBoolean);
                input = check;
            } else {
                auto* number = new QDoubleSpinBox(this);
                number->setDecimals(8);
                number->setRange(field.minimum, field.maximum);
                number->setSingleStep(field.step);
                number->setValue(field.defaultFloat);
                number->setKeyboardTracking(false);
                input = number;
            }
            input->setAccessibleName(field.name);
            input->setToolTip(field.description);
            form_->addRow(field.name, input);
            inputs_.push_back(input);
        }
    }

    void run() {
        const auto index = picker_->currentIndex();
        if (index < 0) {
            return;
        }
        const auto command = commands_[static_cast<std::size_t>(index)];
        std::vector<EditorProjectCommandValue> values;
        values.reserve(command.fields.size());
        for (std::size_t fieldIndex = 0; fieldIndex < command.fields.size(); ++fieldIndex) {
            const auto& field = command.fields[fieldIndex];
            EditorProjectCommandValue value{.id = field.id.constData()};
            if (field.kind == EditorProjectCommandFieldKind::Boolean) {
                value.booleanValue = static_cast<QCheckBox*>(inputs_[fieldIndex])->isChecked();
            } else {
                value.floatValue = static_cast<float>(static_cast<QDoubleSpinBox*>(inputs_[fieldIndex])->value());
            }
            values.push_back(value);
        }
        if (command.confirmationRequired) {
            QMessageBox confirm(QMessageBox::Question, command.name, {}, QMessageBox::Yes | QMessageBox::Cancel, this);
            confirm.setTextFormat(Qt::PlainText);
            confirm.setText(command.confirmation.isEmpty() ? QStringLiteral("Run %1?").arg(command.name) : command.confirmation);
            confirm.setDefaultButton(QMessageBox::Cancel);
            if (confirm.exec() != QMessageBox::Yes) {
                return;
            }
        }
        execute_(command.id, values);
    }

    const IEditorProjectRuntime& runtime_;
    ExecuteProjectCommand execute_;
    std::vector<Command> commands_;
    std::vector<QWidget*> inputs_;
    QComboBox* picker_ = nullptr;
    QLabel* description_ = nullptr;
    QFormLayout* form_ = nullptr;
    QPushButton* run_ = nullptr;
};

} // namespace

QDockWidget* addProjectCommands(QMainWindow& window, const IEditorProjectRuntime& runtime, ExecuteProjectCommand execute) {
    auto* dock = new QDockWidget(QStringLiteral("Project Tools"), &window);
    dock->setObjectName(QStringLiteral("ProjectToolsDock"));
    auto* commands = new ProjectCommands(runtime, std::move(execute), dock);
    dock->setWidget(commands);
    window.addDockWidget(Qt::RightDockWidgetArea, dock);
    const bool available = commands->reload();
    dock->toggleViewAction()->setEnabled(available);
    dock->setVisible(available);
    return dock;
}

void reloadProjectCommands(QDockWidget& dock) {
    const bool available = static_cast<ProjectCommands*>(dock.widget())->reload();
    const bool previouslyAvailable = dock.toggleViewAction()->isEnabled();
    dock.toggleViewAction()->setEnabled(available);
    if (!available || !previouslyAvailable) {
        dock.setVisible(available);
    }
}

} // namespace engine::editor::qt
