#include "QtProjectCommands.h"

#include "engine/editor/EditorProjectCommands.h"

#include <QAction>
#include <QCheckBox>
#include <QComboBox>
#include <QDockWidget>
#include <QDoubleSpinBox>
#include <QEvent>
#include <QFormLayout>
#include <QLabel>
#include <QMainWindow>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QPointer>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QVBoxLayout>

#include <algorithm>
#include <utility>
#include <vector>

namespace engine::editor::qt {
namespace {

class ProjectCommands final : public QWidget {
public:
    ProjectCommands(const IEditorProjectRuntime& runtime, ExecuteProjectCommand execute, QDockWidget& dock, QMenu* menu)
        : QWidget(&dock), runtime_(runtime), execute_(std::move(execute)), dock_(dock), menu_(menu) {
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
        commands_ = projectCommandCatalog(runtime_);
        if (menu_) {
            menu_->clear();
            menu_->setEnabled(isEnabled() && !commands_.empty());
        }
        for (const auto& command : commands_) {
            const auto name = QString::fromStdString(command.name);
            const auto label = command.category.empty() ? name
                : QStringLiteral("%1 / %2").arg(QString::fromStdString(command.category), name);
            const auto id = QByteArray::fromStdString(command.id);
            picker_->addItem(label, id);
            if (menu_) {
                auto escaped = label;
                escaped.replace(QStringLiteral("&"), QStringLiteral("&&"));
                auto* action = menu_->addAction(escaped);
                connect(action, &QAction::triggered, this, [this, id] { selectCommand(id); });
            }
        }
        picker_->setCurrentIndex(commands_.empty() ? -1 : std::max(0, picker_->findData(previous)));
        showCommand();
        return !commands_.empty();
    }

protected:
    void changeEvent(QEvent* event) override {
        if (menu_ && event->type() == QEvent::EnabledChange) {
            menu_->setEnabled(isEnabled() && !commands_.empty());
        }
        QWidget::changeEvent(event);
    }

private:
    void selectCommand(const QByteArray& id) {
        const auto index = picker_->findData(id);
        if (index < 0 || !isEnabled()) {
            return;
        }
        picker_->setCurrentIndex(index);
        if (commands_[static_cast<std::size_t>(index)].fields.empty()) {
            run();
        } else {
            dock_.show();
            dock_.raise();
            inputs_.front()->setFocus();
        }
    }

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
        description_->setText(QString::fromStdString(command.description));
        description_->setVisible(!command.description.empty());
        run_->setText(QString::fromStdString(command.button.empty() ? command.name : command.button));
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
            const auto label = QString::fromStdString(field.name);
            input->setAccessibleName(label);
            input->setToolTip(QString::fromStdString(field.description));
            form_->addRow(label, input);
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
            EditorProjectCommandValue value{.id = field.id.c_str()};
            if (field.kind == EditorProjectCommandFieldKind::Boolean) {
                value.booleanValue = static_cast<QCheckBox*>(inputs_[fieldIndex])->isChecked();
            } else {
                value.floatValue = static_cast<float>(static_cast<QDoubleSpinBox*>(inputs_[fieldIndex])->value());
            }
            values.push_back(value);
        }
        if (command.confirmationRequired) {
            const auto name = QString::fromStdString(command.name);
            QMessageBox confirm(QMessageBox::Question, name, {}, QMessageBox::Yes | QMessageBox::Cancel, this);
            confirm.setTextFormat(Qt::PlainText);
            confirm.setText(command.confirmation.empty() ? QStringLiteral("Run %1?").arg(name)
                                                         : QString::fromStdString(command.confirmation));
            confirm.setDefaultButton(QMessageBox::Cancel);
            if (confirm.exec() != QMessageBox::Yes) {
                return;
            }
        }
        execute_(QByteArray::fromStdString(command.id), values);
    }

    const IEditorProjectRuntime& runtime_;
    ExecuteProjectCommand execute_;
    QDockWidget& dock_;
    QPointer<QMenu> menu_;
    std::vector<ProjectCommandDefinition> commands_;
    std::vector<QWidget*> inputs_;
    QComboBox* picker_ = nullptr;
    QLabel* description_ = nullptr;
    QFormLayout* form_ = nullptr;
    QPushButton* run_ = nullptr;
};

} // namespace

QDockWidget* addProjectCommands(QMainWindow& window, const IEditorProjectRuntime& runtime, ExecuteProjectCommand execute, QMenu* menu) {
    auto* dock = new QDockWidget(QStringLiteral("Project Tools"), &window);
    dock->setObjectName(QStringLiteral("ProjectToolsDock"));
    auto* commands = new ProjectCommands(runtime, std::move(execute), *dock, menu);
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
