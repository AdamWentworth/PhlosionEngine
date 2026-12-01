#include "engine/editor/qt/QtAssetPreview.h"
#include "engine/editor/qt/QtProjectCommands.h"

#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDockWidget>
#include <QDoubleSpinBox>
#include <QMainWindow>
#include <QMessageBox>
#include <QPushButton>
#include <QSlider>
#include <QTimer>

#include <array>
#include <cmath>
#include <iostream>

namespace {

using namespace engine::editor;

class Runtime final : public IEditorProjectRuntime {
public:
    bool open(const EditorProjectOpenContext&, std::string*) override { return true; }
    void prewarm(IRenderBackend&, const EditorProjectCameraContext&) override {}
    void update(float) override {}
    void render(const EditorProjectRenderContext&) override {}
    EditorProjectStats stats() const override { return {}; }
    const char* status() const noexcept override { return ""; }

    std::size_t projectCommandCount() const noexcept override { return enabled ? 2 : 0; }
    EditorProjectCommand projectCommand(std::size_t index) const noexcept override {
        static constexpr std::array fields{
            EditorProjectCommandField{.id = "include", .displayName = "Include marker", .defaultBoolean = true},
            EditorProjectCommandField{.id = "amount", .displayName = "Amount", .kind = EditorProjectCommandFieldKind::Float,
                .defaultFloat = 0.5f, .minimumFloat = -1.0f, .maximumFloat = 2.0f, .stepFloat = 0.125f}
        };
        if (index == 0) {
            return {.id = "apply", .displayName = "Apply placement", .category = "Placement", .buttonLabel = "Apply",
                .confirmationText = "Apply this placement?", .fields = fields.data(), .fieldCount = fields.size(),
                .confirmationRequired = true};
        }
        return {.id = "invalid", .displayName = "Invalid", .fields = nullptr, .fieldCount = 1};
    }
    EditorProjectAssetPreviewInfo assetPreviewInfo() const noexcept override {
        return {.assetId = "model", .vertexCount = 120, .triangleCount = 70, .materialCount = 2, .textureCount = 4,
            .boneCount = 6, .animationCount = 2, .animationIndex = options.animationIndex,
            .animationTimeSeconds = 0.25f, .animationDurationSeconds = 4.0f, .ready = true};
    }
    EditorProjectAssetAnimation assetPreviewAnimation(std::size_t index) const noexcept override {
        return {index == 0 ? "Stand" : "Turn", 4.0f};
    }
    void setAssetPreviewOptions(const EditorProjectAssetPreviewOptions& request) override { options = request; }

    bool enabled = true;
    EditorProjectAssetPreviewOptions options{.animationIndex = 0};
};

bool commands() {
    Runtime runtime;
    QMainWindow window;
    int calls = 0;
    bool valuesMatch = false;
    auto* dock = qt::addProjectCommands(window, runtime,
        [&](const QByteArray& id, std::span<const EditorProjectCommandValue> values) {
            ++calls;
            valuesMatch = id == "apply" && values.size() == 2 && QByteArray(values[0].id) == "include"
                && !values[0].booleanValue && QByteArray(values[1].id) == "amount" && values[1].floatValue == 1.125f;
        });
    auto* picker = dock->findChild<QComboBox*>();
    auto* include = dock->findChild<QCheckBox*>();
    auto* amount = dock->findChild<QDoubleSpinBox*>();
    auto* apply = dock->findChild<QPushButton*>();
    if (!picker || picker->count() != 1 || !include || !include->isChecked() || !amount || amount->value() != 0.5
        || amount->minimum() != -1 || amount->maximum() != 2 || amount->singleStep() != 0.125 || !apply) {
        return false;
    }
    include->setChecked(false);
    amount->setValue(1.125);
    const auto answer = [&](QMessageBox::StandardButton button) {
        QTimer::singleShot(0, &window, [&window, button] {
            if (auto* modal = window.findChild<QMessageBox*>(); modal && modal->button(button)) {
                modal->button(button)->click();
            }
        });
        apply->click();
    };
    answer(QMessageBox::Cancel);
    if (calls != 0) {
        return false;
    }
    answer(QMessageBox::Yes);
    if (calls != 1 || !valuesMatch) {
        return false;
    }
    runtime.enabled = false;
    qt::reloadProjectCommands(*dock);
    return dock->isHidden() && !dock->toggleViewAction()->isEnabled();
}

bool assetPreview() {
    Runtime runtime;
    qt::AssetPreview panel;
    panel.open(runtime, QStringLiteral("Preview model"));
    QComboBox* clip = nullptr;
    QComboBox* material = nullptr;
    for (auto* choice : panel.findChildren<QComboBox*>()) {
        if (choice->accessibleName() == QStringLiteral("Animation")) clip = choice;
        if (choice->accessibleName() == QStringLiteral("Material view")) material = choice;
    }
    auto* seek = panel.findChild<QSlider*>();
    auto* play = panel.findChild<QPushButton*>();
    auto* speed = panel.findChild<QDoubleSpinBox*>();
    if (!clip || clip->count() != 3 || clip->currentText() != QStringLiteral("Stand") || !seek || !play || !speed
        || !material) {
        return false;
    }
    play->click();
    clip->setCurrentIndex(2);
    speed->setValue(1.5);
    material->setCurrentIndex(3);
    seek->setValue(seek->maximum() / 2);
    if (runtime.options.animationPlaying || runtime.options.animationIndex != 1
        || runtime.options.playbackSpeed != 1.5f || runtime.options.materialDebugView != 3
        || !runtime.options.seekRequested || std::abs(runtime.options.seekTimeSeconds - 2.0f) > 0.001f) {
        return false;
    }
    panel.closePreview();
    speed->setValue(2.0);
    return runtime.options.playbackSpeed == 1.5f;
}

} // namespace

int main(int argc, char** argv) {
    QApplication app(argc, argv);
    if (!commands()) {
        std::cerr << "Qt project command fields, confirmation, or catalog refresh failed.\n";
        return 1;
    }
    if (!assetPreview()) {
        std::cerr << "Qt asset preview did not deliver the selected playback or display options.\n";
        return 1;
    }
    return 0;
}
