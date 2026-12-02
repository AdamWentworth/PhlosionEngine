#pragma once

#include "engine/editor/EditorProjectPlugin.h"

#include <QWidget>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QFormLayout;
class QLabel;
class QPushButton;
class QSlider;

namespace engine::editor::qt {

class AssetPreview final : public QWidget {
public:
    explicit AssetPreview(QWidget* parent = nullptr);

    void open(IEditorProjectRuntime& runtime, const QString& name,
              const EditorProjectAssetPreviewOptions* startup = nullptr);
    void closePreview() { runtime_ = nullptr; }
    void updatePreview(const EditorProjectAssetPreviewInfo& info);

private:
    void submitOptions(bool seek = false);

    IEditorProjectRuntime* runtime_ = nullptr;
    QLabel* name_ = nullptr;
    QLabel* stats_ = nullptr;
    QLabel* status_ = nullptr;
    QFormLayout* form_ = nullptr;
    QComboBox* clip_ = nullptr;
    QPushButton* play_ = nullptr;
    QSlider* seek_ = nullptr;
    QLabel* time_ = nullptr;
    QDoubleSpinBox* speed_ = nullptr;
    QComboBox* quality_ = nullptr;
    QComboBox* lighting_ = nullptr;
    QComboBox* material_ = nullptr;
    QCheckBox* mesh_ = nullptr;
    QCheckBox* materials_ = nullptr;
    QCheckBox* textures_ = nullptr;
    QCheckBox* wireframe_ = nullptr;
    QCheckBox* skeleton_ = nullptr;
    std::size_t clipCount_ = 0;
    float duration_ = 0.0f;
};

} // namespace engine::editor::qt
