#include "QtAssetPreview.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSlider>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

namespace engine::editor::qt {
namespace {

constexpr int kTimelineSteps = 1000;

} // namespace

AssetPreview::AssetPreview(QWidget* parent) : QWidget(parent) {
    auto* layout = new QVBoxLayout(this);
    name_ = new QLabel(this);
    stats_ = new QLabel(this);
    status_ = new QLabel(this);
    for (auto* label : {name_, stats_, status_}) {
        label->setTextFormat(Qt::PlainText);
        label->setWordWrap(true);
    }
    layout->addWidget(name_);
    auto* transport = new QHBoxLayout;
    layout->addLayout(transport);
    layout->addWidget(stats_);
    layout->addWidget(status_);
    form_ = new QFormLayout;
    form_->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    layout->addLayout(form_);
    const auto addChoice = [this](const QString& title, const QStringList& names = {}) {
        auto* choice = new QComboBox(this);
        choice->setAccessibleName(title);
        choice->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        choice->setMinimumContentsLength(12);
        choice->addItems(names);
        form_->addRow(title, choice);
        connect(choice, &QComboBox::currentIndexChanged, this, [this] { submitOptions(); });
        return choice;
    };
    clip_ = addChoice(QStringLiteral("Animation"));
    play_ = new QPushButton(QStringLiteral("Pause"), this);
    play_->setCheckable(true);
    transport->addWidget(play_);
    connect(play_, &QPushButton::toggled, this, [this](bool playing) {
        play_->setText(playing ? QStringLiteral("Pause") : QStringLiteral("Play"));
        submitOptions();
    });
    previewSound_ = new QCheckBox(QStringLiteral("Preview sound"), this);
    transport->addWidget(previewSound_);
    transport->addStretch();
    connect(previewSound_, &QCheckBox::toggled, this, [this](bool enabled) {
        if (!runtime_ || !sound_) return;
        if (!soundOnly_) pairedSoundEnabled_ = enabled;
        sound_(runtime_, enabled ? EditorAssetPreviewSoundAction::Enable : EditorAssetPreviewSoundAction::Disable);
        updatePreview(runtime_->assetPreviewInfo());
    });
    soundStatus_ = new QLabel(this);
    soundStatus_->setTextFormat(Qt::PlainText);
    soundStatus_->setWordWrap(true);
    form_->addRow(soundStatus_);
    seek_ = new QSlider(Qt::Horizontal, this);
    seek_->setAccessibleName(QStringLiteral("Preview timeline"));
    seek_->setRange(0, kTimelineSteps);
    form_->addRow(QStringLiteral("Timeline"), seek_);
    time_ = new QLabel(this);
    form_->addRow(time_);
    connect(seek_, &QSlider::valueChanged, this, [this] { submitOptions(true); });
    speed_ = new QDoubleSpinBox(this);
    speed_->setAccessibleName(QStringLiteral("Preview playback speed"));
    speed_->setRange(0.1, 3.0);
    speed_->setSingleStep(0.1);
    speed_->setValue(1.0);
    speed_->setKeyboardTracking(false);
    form_->addRow(QStringLiteral("Speed"), speed_);
    connect(speed_, &QDoubleSpinBox::valueChanged, this, [this] { submitOptions(); });
    quality_ = addChoice(QStringLiteral("Quality"), {QStringLiteral("Low"), QStringLiteral("Medium"),
        QStringLiteral("High"), QStringLiteral("Ultra")});
    lighting_ = addChoice(QStringLiteral("Lighting"), {QStringLiteral("Source Bridge"), QStringLiteral("Neutral Studio"),
        QStringLiteral("Albedo-biased"), QStringLiteral("Grazing Check"), QStringLiteral("Authored Stage")});
    material_ = addChoice(QStringLiteral("Material view"), {QStringLiteral("Composite"), QStringLiteral("Raw base color"),
        QStringLiteral("Resolved albedo"), QStringLiteral("Normal"), QStringLiteral("Roughness"), QStringLiteral("Metallic"),
        QStringLiteral("Ambient occlusion"), QStringLiteral("Emission / aux mask")});
    const auto addToggle = [this](const QString& title) {
        auto* check = new QCheckBox(title, this);
        form_->addRow(check);
        connect(check, &QCheckBox::toggled, this, [this] { submitOptions(); });
        return check;
    };
    mesh_ = addToggle(QStringLiteral("Show mesh"));
    materials_ = addToggle(QStringLiteral("Show materials"));
    textures_ = addToggle(QStringLiteral("Show textures"));
    wireframe_ = addToggle(QStringLiteral("Show wireframe"));
    skeleton_ = addToggle(QStringLiteral("Show skeleton"));
    layout->addStretch();
}

void AssetPreview::open(IEditorProjectRuntime& runtime, const QString& name,
                        const EditorProjectAssetPreviewOptions* startup, EditorAssetPreviewSoundFn sound, bool startWithSound) {
    closePreview();
    name_->setText(name);
    clip_->clear();
    clipCount_ = 0;
    speed_->setValue(1.0);
    if (startup) {
        runtime.setAssetPreviewOptions(*startup);
    }
    const auto info = runtime.assetPreviewInfo();
    soundOnly_ = info.kind == EditorProjectAssetPreviewKind::Sound;
    play_->setChecked(startup ? startup->animationPlaying : !soundOnly_);
    play_->setText(play_->isChecked() ? QStringLiteral("Pause") : QStringLiteral("Play"));
    quality_->setCurrentIndex(std::clamp(info.graphicsQuality, 0, quality_->count() - 1));
    lighting_->setCurrentIndex(std::clamp(info.lightingProfile, 0, lighting_->count() - 1));
    material_->setCurrentIndex(std::clamp(info.materialDebugView, 0, material_->count() - 1));
    mesh_->setChecked(true);
    materials_->setChecked(true);
    textures_->setChecked(true);
    wireframe_->setChecked(false);
    skeleton_->setChecked(false);
    runtime_ = &runtime;
    sound_ = sound;
    {
        const QSignalBlocker block(previewSound_);
        previewSound_->setChecked(startup ? startWithSound : soundOnly_ || pairedSoundEnabled_);
    }
    updatePreview(info);
    if (!startup) {
        submitOptions();
    }
    if (sound_ && soundInfo().cueCount && previewSound_->isChecked())
        sound_(runtime_, EditorAssetPreviewSoundAction::Enable);
}

void AssetPreview::closePreview() {
    if (runtime_ && sound_) sound_(runtime_, EditorAssetPreviewSoundAction::Disable);
    runtime_ = nullptr;
    sound_ = nullptr;
}

EditorAssetPreviewSoundInfo AssetPreview::soundInfo() const {
    return runtime_ && sound_ ? sound_(runtime_, EditorAssetPreviewSoundAction::Query) : EditorAssetPreviewSoundInfo{};
}

void AssetPreview::updatePreview(const EditorProjectAssetPreviewInfo& info) {
    if (!runtime_) {
        return;
    }
    if (clipCount_ != info.animationCount) {
        const QSignalBlocker block(clip_);
        clipCount_ = info.animationCount;
        clip_->clear();
        if (clipCount_ > 0) {
            clip_->addItem(QStringLiteral("Bind pose"), -1);
        }
        for (std::size_t index = 0; index < clipCount_; ++index) {
            const auto animation = runtime_->assetPreviewAnimation(index);
            const auto label = animation.name && *animation.name ? QString::fromUtf8(animation.name)
                : QStringLiteral("Animation %1").arg(index + 1);
            clip_->addItem(label, static_cast<int>(index));
        }
    }
    if (clipCount_ > 0) {
        const QSignalBlocker block(clip_);
        clip_->setCurrentIndex(std::max(0, clip_->findData(info.animationIndex)));
    }
    duration_ = std::isfinite(info.animationDurationSeconds) ? std::max(0.0f, info.animationDurationSeconds) : 0.0f;
    const auto elapsed = std::isfinite(info.animationTimeSeconds) ? std::max(0.0f, info.animationTimeSeconds) : 0.0f;
    if (!seek_->isSliderDown()) {
        const QSignalBlocker block(seek_);
        seek_->setValue(duration_ > 0 ? qRound(std::min(elapsed / duration_, 1.0f) * kTimelineSteps) : 0);
    }
    time_->setText(QStringLiteral("%1 / %2 s").arg(elapsed, 0, 'f', 2).arg(duration_, 0, 'f', 2));
    if (soundOnly_ && duration_ > 0 && elapsed >= duration_ && play_->isChecked()) {
        const QSignalBlocker block(play_);
        play_->setChecked(false);
        play_->setText(QStringLiteral("Play"));
    }
    status_->setText(info.status && *info.status ? QString::fromUtf8(info.status)
        : info.ready ? QString{} : QStringLiteral("Loading preview…"));
    status_->setVisible(!status_->text().isEmpty());
    const bool effect = info.kind == EditorProjectAssetPreviewKind::VisualEffect;
    stats_->setText(effect ? QStringLiteral("%1 active elements").arg(info.activeElementCount)
        : QStringLiteral("%1 vertices · %2 triangles\n%3 materials · %4 textures")
            .arg(info.vertexCount).arg(info.triangleCount).arg(info.materialCount).arg(info.textureCount));
    stats_->setVisible(info.ready && !soundOnly_);
    const bool animated = clipCount_ > 0 || effect || duration_ > 0;
    form_->setRowVisible(clip_, info.ready && clipCount_ > 0);
    play_->setVisible(info.ready && animated);
    const auto audio = soundInfo();
    previewSound_->setVisible(info.ready && audio.cueCount > 0);
    soundStatus_->setText(audio.status ? QString::fromUtf8(audio.status) : QString{});
    form_->setRowVisible(soundStatus_, !soundStatus_->text().isEmpty());
    form_->setRowVisible(speed_, info.ready && animated);
    form_->setRowVisible(seek_, info.ready && duration_ > 0);
    form_->setRowVisible(time_, info.ready && duration_ > 0);
    const bool model = info.ready && info.kind == EditorProjectAssetPreviewKind::Model;
    form_->setRowVisible(quality_, model);
    form_->setRowVisible(lighting_, model);
    form_->setRowVisible(material_, model);
    form_->setRowVisible(mesh_, model);
    form_->setRowVisible(materials_, model);
    form_->setRowVisible(textures_, model);
    form_->setRowVisible(wireframe_, model);
    form_->setRowVisible(skeleton_, model && info.boneCount > 0);
}

void AssetPreview::submitOptions(bool seek) {
    if (!runtime_) {
        return;
    }
    textures_->setEnabled(materials_->isChecked());
    material_->setEnabled(textures_->isEnabled() && textures_->isChecked());
    runtime_->setAssetPreviewOptions({
        .animationIndex = clip_->count() > 0 ? clip_->currentData().toInt() : -1,
        .graphicsQuality = quality_->currentIndex(),
        .materialDebugView = material_->currentIndex(),
        .lightingProfile = lighting_->currentIndex(),
        .playbackSpeed = static_cast<float>(speed_->value()),
        .seekTimeSeconds = duration_ * static_cast<float>(seek_->value()) / kTimelineSteps,
        .seekRequested = seek && duration_ > 0,
        .animationPlaying = play_->isChecked(),
        .showMesh = mesh_->isChecked(),
        .showMaterials = materials_->isChecked(),
        .showTextures = textures_->isEnabled() && textures_->isChecked(),
        .showWireframe = wireframe_->isChecked(),
        .showSkeleton = skeleton_->isChecked()
    });
}

} // namespace engine::editor::qt
