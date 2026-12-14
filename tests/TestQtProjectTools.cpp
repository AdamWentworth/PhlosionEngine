#include "engine/assets/phlosion/PhlosionMeshAsset.h"
#include "engine/assets/phlosion/PhlosionSceneArchive.h"
#include "engine/editor/ProjectDescriptor.h"
#include "engine/editor/EditorSceneTransformScript.h"
#include "engine/editor/EditorSceneTransforms.h"
#include "engine/editor/qt/QtAssetBrowser.h"
#include "engine/render/gltf/CookedStaticScene.h"
#include "engine/render/gltf/GltfSceneAsset.h"
#include "engine/editor/qt/QtAssetPreview.h"
#include "engine/editor/qt/QtAssetThumbnail.h"
#include "engine/editor/qt/QtCookManifest.h"
#include "engine/editor/qt/QtSceneAttachments.h"
#include "engine/editor/qt/QtGroupTransform.h"
#include "engine/editor/qt/QtProjectCommands.h"
#include "engine/editor/qt/QtProjectPlay.h"
#include "engine/editor/qt/QtProjectWindow.h"
#include "engine/editor/qt/QtScenePick.h"
#include "engine/editor/qt/QtSharedProperties.h"
#include "engine/editor/qt/QtFixtureLights.h"
#include "engine/editor/qt/QtScenePlanReview.h"
#include "engine/editor/qt/QtSceneSourceMonitor.h"
#include "engine/editor/qt/QtViewportImageComparison.h"

#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QDockWidget>
#include <QDoubleSpinBox>
#include <QEventLoop>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QKeyEvent>
#include <QLineEdit>
#include <nlohmann/json.hpp>
#include <QLabel>
#include <QListView>
#include <QListWidget>
#include <QMainWindow>
#include <QMenu>
#include <QMenuBar>
#include <QMouseEvent>
#include <QToolBar>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QToolButton>
#include <ktx.h>
#include <stb_image_write.h>
#include <QSaveFile>
#include <QScopeGuard>
#include <QSettings>
#include <QSlider>
#include <QTemporaryDir>
#include <QTimer>
#include <QSpinBox>
#include <QTreeWidget>

#include <array>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <stdexcept>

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

    std::size_t assetCount() const noexcept override { return 1; }
    EditorProjectAsset asset(std::size_t index) const noexcept override {
        return index == 0 ? EditorProjectAsset{.id = "fixture/marker", .displayName = "Runtime Marker", .typeName = "Mesh",
            .category = "Markers/Runtime", .path = "fixture://marker", .previewable = true, .sceneInstantiable = true}
            : EditorProjectAsset{};
    }

    std::size_t projectCommandCount() const noexcept override { return enabled ? 3 : 0; }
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
        if (index == 1) {
            return {.id = "describe", .displayName = "Show marker status"};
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
    bool previewSoundEnabled = false;
    bool previewHasSound = true;
    EditorProjectAssetPreviewOptions options{.animationIndex = 0};
};

class GroupRuntime final : public IEditorProjectRuntime {
public:
    using Positions = std::array<std::array<float, 3>, 2>;
    static constexpr Positions original{{{0.f, 2.f, -3.f}, {1.f, 2.f, 3.f}}};

    bool open(const EditorProjectOpenContext&, std::string*) override { return true; }
    void prewarm(IRenderBackend&, const EditorProjectCameraContext&) override {}
    void update(float) override {}
    void render(const EditorProjectRenderContext&) override {}
    EditorProjectStats stats() const override { return {}; }
    const char* status() const noexcept override { return ""; }
    std::size_t layoutObjectCount() const noexcept override { return saved.size(); }
    EditorProjectLayoutObject layoutObject(std::size_t index) const noexcept override {
        return {.stableId = index == 0 ? "first" : "second",
            .coordinateSystem = "Fixture metres",
            .capabilities = EditorProjectLayoutTranslate | EditorProjectLayoutLockTranslationY,
            .translation = (draft ? *draft : saved)[index]};
    }

    static bool stage(IEditorProjectRuntime* runtime, const EditorProjectLayoutEdit* edits, std::size_t count,
                      std::string* error) {
        auto& group = *static_cast<GroupRuntime*>(runtime);
        if (!edits) {
            group.draft.reset();
            return true;
        }
        auto pending = group.saved;
        for (const auto& edit : std::span(edits, count)) {
            if (edit.translation[0] > 10.f) {
                *error = "Move exceeds the allowed range.";
                return false;
            }
            pending[std::string_view(edit.stableId) == "first" ? 0 : 1] = edit.translation;
        }
        if (group.linked && count == 1 && std::string_view(edits[0].stableId) == "first")
            pending[1][0] += pending[0][0] - group.saved[0][0];
        group.draft = pending;
        return true;
    }

    static bool apply(IEditorProjectRuntime* runtime, const EditorProjectLayoutEdit* edits, std::size_t count,
                      std::string* error) {
        if (!stage(runtime, edits, count, error)) {
            return false;
        }
        auto& group = *static_cast<GroupRuntime*>(runtime);
        group.saved = *group.draft;
        group.draft.reset();
        ++group.saves;
        return true;
    }

    Positions saved = original;
    std::optional<Positions> draft;
    bool linked = false;
    std::vector<SharedPropertyChange> propertyDraft;
    std::vector<SceneFixtureLight> lights;
    std::vector<SceneFixtureLightEdit> lightDraft;
    bool geometryChanged = false;
    std::optional<EditorSceneRepeat> repeat;
    unsigned saves = 0;
};

bool measureFixture(const IEditorProjectRuntime*, const char* id, SceneMeshBounds* bounds) {
    if (std::string_view(id) == "first") *bounds = {{-.5f, 0, -4}, {.5f, 2, -2}};
    else *bounds = {{0, 0, 2}, {2, 2, 4}};
    return true;
}

bool groupRepeat(bool save, bool edges = false) {
    GroupRuntime runtime;
    const char* ids[]{"first", "second"};
    const EditorSceneRepeatTools tools{
        [](const IEditorProjectRuntime*, const char* const*, std::size_t count) { return count == 2 ? 4u : 0u; },
        [](IEditorProjectRuntime* instance, const EditorSceneRepeat* request, std::string* error) {
            auto& group = *static_cast<GroupRuntime*>(instance);
            if (!request) {
                group.repeat.reset();
                return true;
            }
            if (group.repeat || request->offset[0] > 10) {
                *error = "Invalid preview.";
                return false;
            }
            group.repeat = *request;
            return true;
        },
        [](IEditorProjectRuntime* instance, const EditorSceneRepeat& request, std::vector<std::string>* created, std::string*) {
            auto& group = *static_cast<GroupRuntime*>(instance);
            if (group.repeat || request.count != 2 || request.copies != 3 || (request.offset[0] != -.125f && request.offset[0] != -2.75f)) return false;
            ++group.saves;
            for (std::uint32_t i = 0; i < request.copies; ++i) {
                for (auto* id : std::span(request.objects, request.count)) created->push_back(id + std::to_string(i));
            }
            return true;
        }};
    QWidget window;
    bool inspected = false;
    QTimer::singleShot(0, &window, [&] {
        auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if (!dialog) return;
        const auto fields = dialog->findChildren<QDoubleSpinBox*>();
        auto* copies = dialog->findChild<QSpinBox*>();
        auto* buttons = dialog->findChild<QDialogButtonBox*>();
        if (!runtime.repeat || fields.size() != (edges ? 4 : 3) || !copies || copies->maximum() != 4 || !buttons) {
            dialog->reject();
            return;
        }
        auto* x = fields[edges ? 1 : 0];
        x->setValue(11);
        if (runtime.repeat || buttons->button(QDialogButtonBox::Ok)->isEnabled()) {
            dialog->reject();
            return;
        }
        copies->setValue(3);
        x->setValue(-.125);
        if (edges) {
            auto* direction = dialog->findChild<QComboBox*>("repeatDirection");
            if (!direction) { dialog->reject(); return; }
            direction->setCurrentIndex(2);
            fields.front()->setValue(.25);
        }
        inspected = runtime.repeat && runtime.repeat->copies == 3 &&
            runtime.repeat->offset[0] == (edges ? -2.75f : -.125f);
        buttons->button(save ? QDialogButtonBox::Ok : QDialogButtonBox::Cancel)->click();
    });
    QTimer::singleShot(2000, &window, [&] {
        if (auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget())) dialog->reject();
    });
    std::vector<std::string> created;
    const bool saved = qt::showRepeatSelectionDialog(window, QStringLiteral("Fixture metres"), ids, runtime, tools, created,
        edges ? measureFixture : nullptr);
    return inspected && saved == save && !runtime.repeat && runtime.saves == static_cast<unsigned>(save)
        && (save ? created.size() == 6 && created.back() == "second2" : created.empty());
}

bool checkAttachmentDialog() {
    if (qt::chooseSceneParent(nullptr, {})) return false;
    QWidget window;
    const SceneAttachmentSelection selection{
        {{"shelf", "Shelf", "old"}}, {{"bottle", "Bottle", "shelf"}},
        {{"new", "Bay 2", ""}, {"old", "Bay 1", ""}}};
    for (int mode = 0; mode < 3; ++mode) {
        bool reviewed = false;
        QTimer::singleShot(0, &window, [&] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dialog) return;
            auto* list = dialog->findChild<QListWidget*>("attachmentParents");
            auto* search = dialog->findChild<QLineEdit*>("attachmentSearch");
            auto* accept = dialog->findChild<QPushButton*>("attachObjects");
            auto* detach = dialog->findChild<QPushButton*>("detachObjects");
            auto* changes = dialog->findChild<QTreeWidget*>("attachmentTargets");
            if (!list || !search || !accept || !detach || !changes || changes->topLevelItemCount() != 2 ||
                changes->topLevelItem(1)->text(2) != "Keep" || !detach->isEnabled() ||
                list->count() != 2 || accept->isEnabled()) return dialog->reject();
            list->setCurrentRow(0);
            if (accept->isEnabled()) return dialog->reject();
            list->setCurrentRow(1);
            if (!accept->isEnabled()) return dialog->reject();
            search->setText("Bay OLD");
            if (accept->isEnabled() || !list->item(1)->isHidden() || list->item(0)->isHidden()) return dialog->reject();
            search->setText("new");
            list->setCurrentRow(1);
            reviewed = true;
            if (!mode) dialog->reject();
            else if (mode == 1) accept->click();
            else detach->click();
        });
        const auto result = qt::chooseSceneParent(&window, selection);
        if (!reviewed || (mode == 0 ? result.has_value() : result != (mode == 1 ? "new" : ""))) return false;
    }
    return true;
}

enum class PlacementResult { Save, Cancel, SelectFlagged, FramePair, Stale };

bool checkPlacementDialog(PlacementResult result) {
    GroupRuntime runtime;
    EditorSceneTransforms commands(runtime, GroupRuntime::apply, GroupRuntime::stage);
    const auto first = commands.inspect("first").value();
    const auto second = commands.inspect("second").value();
    const std::array edits{SceneTransformEdit{first, first.transform}, SceneTransformEdit{second, second.transform}};
    const auto resolve = [](const IEditorProjectRuntime*, const char* const*, std::size_t count,
                            std::array<float, 3>* positions, std::string*) {
        if (count != 2) return false;
        positions[0] = {0, 2, -2};
        positions[1] = {1, 2, 4};
        return true;
    };
    const auto check = [](const IEditorProjectRuntime* project, const char* const* ids, std::size_t count,
                          ScenePlacementCheck* checks, std::string*) {
        const auto& data = *static_cast<const GroupRuntime*>(project);
        for (std::size_t i = 0; i < count; ++i) {
            checks[i] = {ids[i], "fixture", "Shelf", data.draft ? 0.f : 1.f, i ? 6u : 8u, 8u, {}};
        }
        checks[1].conflicts.push_back({"other-door", "Door", "Swing"});
        checks[1].conflicts.push_back({"door", "Door", "Swing"});
        return true;
    };
    QMainWindow window;
    bool inspected = false;
    QTimer::singleShot(0, &window, [&] {
        auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if (!dialog) return;
        auto* preview = dialog->findChild<QCheckBox*>();
        auto* buttons = dialog->findChild<QDialogButtonBox*>();
        auto* tree = dialog->findChild<QTreeWidget*>();
        if (!preview || !buttons || !tree || tree->topLevelItemCount() != 2 || runtime.draft ||
            buttons->button(QDialogButtonBox::Save)->isEnabled()) return dialog->reject();
        preview->setChecked(true);
        inspected = runtime.draft && runtime.saves == 0 && tree->topLevelItem(0)->text(2) == QStringLiteral("0") &&
            tree->topLevelItem(1)->text(3) == QStringLiteral("6 / 8") &&
            tree->topLevelItem(1)->text(4).contains(QStringLiteral("Door"));
        preview->setChecked(false);
        inspected = inspected && !runtime.draft && runtime.saved == GroupRuntime::original;
        preview->setChecked(true);
        if (result == PlacementResult::FramePair) {
            auto* obstacles = dialog->findChild<QComboBox*>("placementObstacles");
            auto* frame = dialog->findChild<QPushButton*>("framePlacementPair");
            if (!frame || !obstacles || frame->isEnabled()) return dialog->reject();
            preview->setChecked(false);
            tree->setCurrentItem(tree->topLevelItem(0));
            if (frame->isEnabled() || !obstacles->isHidden()) return dialog->reject();
            preview->setChecked(true);
            preview->setChecked(false);
            if (tree->currentItem() != tree->topLevelItem(0) || frame->isEnabled()) return dialog->reject();
            tree->setCurrentItem(tree->topLevelItem(1));
            if (!frame->isEnabled() || obstacles->count() != 2 || obstacles->isHidden() ||
                obstacles->itemText(0) == obstacles->itemText(1)) return dialog->reject();
            obstacles->setCurrentIndex(1);
            return frame->click();
        }
        if (result == PlacementResult::Cancel) return dialog->reject();
        if (result == PlacementResult::SelectFlagged) {
            for (auto* button : buttons->buttons())
                if (buttons->buttonRole(button) == QDialogButtonBox::ActionRole) return button->click();
            return dialog->reject();
        }
        if (result == PlacementResult::Stale) runtime.saved[0][0] = 3;
        buttons->button(QDialogButtonBox::Save)->click();
        if (result == PlacementResult::Stale) {
            inspected = inspected && !runtime.draft && !buttons->button(QDialogButtonBox::Save)->isEnabled();
            dialog->reject();
        }
    });
    qt::PlacementSelection selected;
    const bool saved = qt::showPlacementCheck(window, edits, commands, runtime, resolve, check, selected);
    auto expected = GroupRuntime::original;
    if (result == PlacementResult::Save) expected = {{{0, 2, -2}, {1, 2, 4}}};
    if (result == PlacementResult::Stale) expected[0][0] = 3;
    return inspected && !runtime.draft && runtime.saved == expected && saved == (result == PlacementResult::Save) &&
        runtime.saves == unsigned(saved) && selected.framePair == (result == PlacementResult::FramePair) &&
        (result == PlacementResult::SelectFlagged ? selected.ids == std::vector<std::string>{"second"} :
         selected.framePair ? selected.ids == std::vector<std::string>{"second", "door"} : selected.ids.empty());
}

bool groupTranslation(bool save, bool previewSupport, bool single = false, bool linked = false) {
    GroupRuntime runtime;
    runtime.linked = linked;
    EditorSceneTransforms commands(runtime, GroupRuntime::apply, previewSupport ? GroupRuntime::stage : nullptr);
    const auto first = commands.inspect("first").value();
    const auto second = commands.inspect("second").value();
    std::array edits{SceneTransformEdit{first, first.transform}, SceneTransformEdit{second, second.transform}};
    GroupRuntime::Positions moved{{{0.5f, 2.f, -4.f}, {1.5f, 2.f, 2.f}}};
    if (single) moved[1] = GroupRuntime::original[1];
    if (linked) moved[1][0] += .5f;
    QMainWindow window;
    bool inspected = false;
    QTimer::singleShot(0, &window, [&] {
        auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if (!dialog) return;
        const auto fields = dialog->findChildren<QDoubleSpinBox*>();
        auto* buttons = dialog->findChild<QDialogButtonBox*>();
        if (fields.size() != 3 || !buttons || fields[1]->isEnabled()) {
            dialog->reject();
            return;
        }
        if (previewSupport) {
            fields[0]->setValue(15);
            const auto labels = dialog->findChildren<QLabel*>();
            if (runtime.draft || std::ranges::none_of(labels, [](const QLabel* label) {
                    return label->text() == QStringLiteral("Move exceeds the allowed range.");
                })) {
                dialog->reject();
                return;
            }
        }
        fields[0]->setValue(0.5);
        fields[2]->setValue(-1);
        inspected = runtime.saved == GroupRuntime::original && runtime.saves == 0 &&
            (previewSupport ? runtime.draft == moved : !runtime.draft);
        const auto* related = dialog->findChild<QTreeWidget*>();
        inspected = inspected && related && related->isVisible() == linked &&
            (!linked || (related->topLevelItemCount() == 1 && related->topLevelItem(0)->text(0) == QStringLiteral("second")));
        buttons->button(save ? QDialogButtonBox::Ok : QDialogButtonBox::Cancel)->click();
    });
    QTimer::singleShot(2000, &window, [&] {
        if (auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget())) dialog->reject();
    });
    const bool saved = qt::showTranslateSelectionDialog(window, QStringLiteral("Fixture metres"),
        {true, false, true}, std::span(edits).first(single ? 1 : 2), commands);
    return inspected && saved == save && !commands.hasPreview() && !runtime.draft &&
        runtime.saves == static_cast<unsigned>(save) && runtime.saved == (save ? moved : GroupRuntime::original);
}

bool groupArrangement(bool save, bool previewSupport, bool edges = false) {
    GroupRuntime runtime;
    EditorSceneTransforms commands(runtime, GroupRuntime::apply, previewSupport ? GroupRuntime::stage : nullptr,
        edges ? measureFixture : nullptr);
    const auto first = commands.inspect("first").value();
    const auto second = commands.inspect("second").value();
    std::array edits{SceneTransformEdit{first, first.transform}, SceneTransformEdit{second, second.transform}};
    constexpr GroupRuntime::Positions centered{{{0.5f, 2.f, -3.f}, {0.5f, 2.f, 3.f}}};
    const GroupRuntime::Positions aligned{{{0.f, 2.f, edges ? -3.f : 3.f}, {1.f, 2.f, edges ? -.75f : 3.f}}};
    QMainWindow window;
    bool inspected = false;
    QTimer::singleShot(0, &window, [&] {
        auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if (!dialog) return;
        const auto fields = dialog->findChildren<QComboBox*>();
        auto* buttons = dialog->findChild<QDialogButtonBox*>();
        if (!buttons || fields.size() != 2 || fields[0]->count() != 2 || fields[0]->itemText(1) != QStringLiteral("Z") ||
            fields[1]->count() != (edges ? 7 : 3) || (previewSupport ? runtime.draft != centered : runtime.draft.has_value())) {
            dialog->reject();
            return;
        }
        fields[0]->setCurrentIndex(1);
        fields[1]->setCurrentIndex(edges ? 6 : 2);
        if (edges) {
            auto* gap = dialog->findChild<QDoubleSpinBox*>("meshGap");
            if (!gap || !gap->isVisible()) { dialog->reject(); return; }
            gap->setValue(.25);
        }
        inspected = runtime.saved == GroupRuntime::original && runtime.saves == 0 &&
            (previewSupport ? runtime.draft == aligned : !runtime.draft);
        buttons->button(save ? QDialogButtonBox::Ok : QDialogButtonBox::Cancel)->click();
    });
    QTimer::singleShot(2000, &window, [&] {
        if (auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget())) dialog->reject();
    });
    const bool saved = qt::showArrangeSelectionDialog(window, QStringLiteral("Fixture metres"),
        {true, false, true}, edits, commands);
    return inspected && saved == save && !commands.hasPreview() && !runtime.draft &&
        runtime.saves == static_cast<unsigned>(save) && runtime.saved == (save ? aligned : GroupRuntime::original);
}

bool reviewTransformPlan(bool save, bool arrangement = false) {
    QTemporaryDir folder;
    if (!folder.isValid()) {
        return false;
    }
    QFile input(folder.filePath(QStringLiteral("proposed edits.json")));
    const QByteArray planJson = arrangement ? R"({
        "project_id":"fixture-project", "scene_id":"fixture/scene",
        "arrangement":{"coordinate_system":"Fixture metres","axis":"x","mode":"midpoint"},
        "edits":[
            {"object_id":"first", "expected":{"translation":[0,2,-3],"rotation_degrees":[0,0,0],"scale":[1,1,1],"suppressed":false}},
            {"object_id":"second", "expected":{"translation":[1,2,3],"rotation_degrees":[0,0,0],"scale":[1,1,1],"suppressed":false}}
        ]
    })" : R"({
        "project_id":"fixture-project", "scene_id":"fixture/scene",
        "edits":[
            {"object_id":"first", "expected":{"translation":[0,2,-3],"rotation_degrees":[0,0,0],"scale":[1,1,1],"suppressed":false},
             "update":{"translation":[0.5,2,-4],"rotation_degrees":null}},
            {"object_id":"second", "expected":{"translation":[1,2,3],"rotation_degrees":[0,0,0],"scale":[1,1,1],"suppressed":false},
             "update":{"translation":[1.5,2,2]}}
        ]
    })";
    if (!input.open(QIODevice::WriteOnly) || input.write(planJson) != planJson.size()) {
        return false;
    }
    input.close();

    GroupRuntime runtime;
    EditorSceneTransforms commands(runtime, GroupRuntime::apply, GroupRuntime::stage);
    const auto plan = GuardedSceneTransformPlan::read(QFileInfo(input).filesystemFilePath());
    constexpr GroupRuntime::Positions translated{{{0.5f, 2.f, -4.f}, {1.5f, 2.f, 2.f}}};
    constexpr GroupRuntime::Positions aligned{{{0.5f, 2.f, -3.f}, {0.5f, 2.f, 3.f}}};
    const auto& moved = arrangement ? aligned : translated;
    QMainWindow window;
    bool inspected = false;
    QTimer::singleShot(0, &window, [&] {
        auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if (!dialog) return;
        const auto* table = dialog->findChild<QTreeWidget*>();
        auto* buttons = dialog->findChild<QDialogButtonBox*>();
        if (!table || table->topLevelItemCount() != 2 || !buttons) {
            dialog->reject();
            return;
        }
        const auto* object = table->topLevelItem(0);
        inspected = runtime.saved == GroupRuntime::original && runtime.draft == moved && runtime.saves == 0 &&
            object->text(0) == QStringLiteral("first") && object->childCount() == 1 &&
            object->child(0)->text(1) == QStringLiteral("0, 2, -3") &&
            object->child(0)->text(2) == (arrangement ? QStringLiteral("0.5, 2, -3") : QStringLiteral("0.5, 2, -4"));
        buttons->button(save ? QDialogButtonBox::Save : QDialogButtonBox::Cancel)->click();
    });
    QTimer::singleShot(2000, &window, [&] {
        if (auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget())) dialog->reject();
    });
    QString error;
    const bool accepted = qt::reviewSceneTransformPlan(window, plan, "fixture-project", "fixture/scene", commands, error);
    if (!inspected || accepted != save || !error.isEmpty() || commands.hasPreview() || runtime.draft ||
        runtime.saved != (save ? moved : GroupRuntime::original) || runtime.saves != static_cast<unsigned>(save)) {
        return false;
    }
    if (save) {
        try {
            plan.resolve("fixture-project", "fixture/scene", commands);
        } catch (const std::runtime_error& stale) {
            return std::string_view(stale.what()).find("transform changed") != std::string_view::npos;
        }
        return false;
    }
    return true;
}

bool reviewMeasuredArrangement(bool stale) {
    QTemporaryDir folder;
    if (!folder.isValid()) return false;
    QFile input(folder.filePath(QStringLiteral("shelf.json")));
    const QByteArray planJson = R"({
        "project_id":"fixture-project", "scene_id":"fixture/scene",
        "arrangement":{"coordinate_system":"Fixture metres","axis":"x","mode":"fixed_gap","gap":0.25},
        "edits":[
            {"object_id":"first", "expected_bounds":{"minimum":[-0.5,0,-4],"maximum":[0.5,2,-2]},
             "expected":{"translation":[0,2,-3],"rotation_degrees":[0,0,0],"scale":[1,1,1],"suppressed":false}},
            {"object_id":"second","expected_bounds":{"minimum":[0,0,2],"maximum":[2,2,4]},
             "expected":{"translation":[1,2,3],"rotation_degrees":[0,0,0],"scale":[1,1,1],"suppressed":false}}
        ]
    })";
    if (!input.open(QIODevice::WriteOnly) || input.write(planJson) != planJson.size()) return false;
    input.close();

    GroupRuntime runtime;
    EditorSceneTransforms commands(runtime, GroupRuntime::apply, GroupRuntime::stage,
        [](const IEditorProjectRuntime* instance, const char* id, SceneMeshBounds* bounds) {
            if (!measureFixture(instance, id, bounds)) return false;
            if (static_cast<const GroupRuntime*>(instance)->geometryChanged && std::string_view(id) == "first")
                bounds->maximum[2] += 1.f;
            return true;
        });
    const auto plan = GuardedSceneTransformPlan::read(QFileInfo(input).filesystemFilePath());
    constexpr GroupRuntime::Positions proposed{{{0.f, 2.f, -3.f}, {1.75f, 2.f, 3.f}}};
    QMainWindow window;
    bool reviewed = false;
    QTimer::singleShot(0, &window, [&] {
        auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if (!dialog) return;
        auto* buttons = dialog->findChild<QDialogButtonBox*>();
        if (!buttons || runtime.saved != GroupRuntime::original || runtime.draft != proposed)
            return dialog->reject();
        runtime.geometryChanged = stale;
        buttons->button(QDialogButtonBox::Save)->click();
        if (stale) {
            reviewed = dialog->isVisible() && !runtime.draft &&
                std::ranges::any_of(dialog->findChildren<QLabel*>(), [](const QLabel* label) {
                    return label->isVisible() && label->text().contains(QStringLiteral("Mesh bounds changed for first"));
                });
            dialog->reject();
        } else {
            reviewed = true;
        }
    });
    QTimer::singleShot(2000, &window, [&] {
        if (auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget())) dialog->reject();
    });
    QString error;
    const bool saved = qt::reviewSceneTransformPlan(window, plan, "fixture-project", "fixture/scene", commands, error);
    return reviewed && saved == !stale && error.isEmpty() && !commands.hasPreview() && !runtime.draft &&
        runtime.saved == (stale ? GroupRuntime::original : proposed) && runtime.saves == static_cast<unsigned>(!stale);
}

bool reviewLinkedTransform(bool detach) {
    const auto plan = GuardedSceneTransformPlan::parse(nlohmann::json::parse(R"({
        "project_id":"fixture-project", "scene_id":"fixture/scene",
        "expected_dependents":{"second":{"translation":[1,2,3],"rotation_degrees":[0,0,0],"scale":[1,1,1],"suppressed":false}},
        "edits":[{"object_id":"first", "update":{"translation":[0.5,2,-3]},
            "expected":{"translation":[0,2,-3],"rotation_degrees":[0,0,0],"scale":[1,1,1],"suppressed":false}}]
    })"));
    GroupRuntime runtime;
    runtime.linked = true;
    EditorSceneTransforms commands(runtime, GroupRuntime::apply, GroupRuntime::stage);
    constexpr GroupRuntime::Positions proposed{{{.5f, 2.f, -3.f}, {1.5f, 2.f, 3.f}}};
    QMainWindow window;
    bool reviewed = false;
    QTimer::singleShot(0, &window, [&] {
        auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if (!dialog) return;
        auto* table = dialog->findChild<QTreeWidget*>();
        auto* buttons = dialog->findChild<QDialogButtonBox*>();
        if (!buttons || !table || table->topLevelItemCount() != 2 ||
            runtime.draft != proposed || runtime.saved != GroupRuntime::original) return dialog->reject();
        const auto* related = table->topLevelItem(1);
        reviewed = related->childCount() == 1 && related->child(0)->text(0) == QStringLiteral("second") &&
            related->child(0)->childCount() == 1 && related->child(0)->child(0)->text(2) == QStringLiteral("1.5, 2, 3");
        runtime.linked = !detach;
        buttons->button(QDialogButtonBox::Save)->click();
        if (detach) {
            reviewed = reviewed && !runtime.draft && dialog->isVisible() &&
                std::ranges::any_of(dialog->findChildren<QLabel*>(), [](const QLabel* label) {
                    return label->isVisible() && label->text().contains(QStringLiteral("dependent objects"));
                });
            dialog->reject();
        }
    });
    QTimer::singleShot(2000, &window, [&] {
        if (auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget())) dialog->reject();
    });
    QString error;
    const bool saved = qt::reviewSceneTransformPlan(window, plan, "fixture-project", "fixture/scene", commands, error);
    return reviewed && saved == !detach && error.isEmpty() && !commands.hasPreview() && !runtime.draft &&
        runtime.saved == (detach ? GroupRuntime::original : proposed) && runtime.saves == static_cast<unsigned>(!detach);
}

bool sceneSurfacePicks() {
    using namespace engine::editor;
    QWidget owner;
    const std::vector<ScenePick> hits{{"window", "Glass & trim", ScenePickKind::PassThrough},
                                      {"bottle", "Bottle"}, {"rear", "Bottle"}};
    const auto pick = [&](bool choose) { return qt::pickSceneEntry(hits, choose, {}, &owner); };
    if (pick(false) != "bottle" || qt::pickSceneEntry({}, true, {}, &owner) ||
        qt::pickSceneEntry({}, false, {}, &owner) != "" ||
        qt::pickSceneEntry(std::span(hits).first(1), false, {}, &owner) != "window") return false;
    bool ready = false;
    QTimer::singleShot(0, &owner, [&] {
        auto* menu = owner.findChild<QMenu*>();
        if (!menu) return;
        const auto entries = menu->actions();
        if (entries.size() == 4 && entries[1]->text().contains("&&") &&
            menu->defaultAction() == entries[2] && entries[3]->toolTip() == "rear") {
            ready = true;
            menu->setActiveAction(entries[1]);
            QKeyEvent enter(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
            QApplication::sendEvent(menu, &enter);
        }
        menu->close();
    });
    if (pick(true) != "window" || !ready) return false;
    qt::GameStartChoice play;
    play.request.label = "Play Here";
    bool verified = false;
    QTimer::singleShot(0, &owner, [&] {
        auto* menu = owner.findChild<QMenu*>();
        if (!menu) return;
        const auto choices = menu->actions();
        verified = choices.size() == 6 && choices.back()->text() == "Play Here" &&
                   menu->defaultAction() == choices[2];
        menu->setActiveAction(choices.back());
        QKeyEvent enter(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
        QApplication::sendEvent(menu, &enter);
        menu->close();
    });
    if (qt::pickSceneEntry(hits, true, {}, &owner, &play) || !play.chosen || !verified) return false;
    play.request.blockedReason = "No ground";
    verified = false;
    QTimer::singleShot(0, &owner, [&] {
        auto* menu = owner.findChild<QMenu*>();
        if (!menu) return;
        const auto choices = menu->actions();
        verified = choices.size() == 1 && !choices.front()->isEnabled() &&
                   choices.front()->toolTip() == "No ground";
        menu->close();
    });
    if (qt::pickSceneEntry({}, true, {}, &owner, &play) || play.chosen || !verified) return false;
    QTimer::singleShot(0, &owner, [&] { if (auto* menu = owner.findChild<QMenu*>()) menu->close(); });
    return !pick(true);
}

enum class SharedAction { Cancel, Save, Stale };

bool sharedProperties(SharedAction action) {
    GroupRuntime runtime;
    const EditorSharedPropertyTools tools{
        [](const IEditorProjectRuntime*, const char*) { return true; },
        [](IEditorProjectRuntime* r, const char* field, std::span<const SharedPropertyChange> edits,
           std::vector<std::string>* affected, std::string*) {
            auto& draft = static_cast<GroupRuntime*>(r)->propertyDraft;
            if (!draft.empty() && !edits.empty()) return false;
            draft.assign(edits.begin(), edits.end());
            if (field && std::string_view(field) == "size") affected->push_back("attached");
            return true;
        },
        [](IEditorProjectRuntime* r, const char*, std::span<const SharedPropertyChange> edits,
           std::span<const std::string> affected, std::string* error) {
            auto& group = *static_cast<GroupRuntime*>(r);
            if (group.geometryChanged || edits.size() != 2 || group.propertyDraft.size() != 2 ||
                !affected.empty()) {
                *error = "Review the changed selection.";
                return false;
            }
            group.propertyDraft.clear();
            ++group.saves;
            return true;
        }};
    using Kind = EditorProjectCommandFieldKind;
    const ActorInspectorField size{{"size", "Size", {}, Kind::Float, false, 2, 1, 6, .5f}, "Mesh"};
    const ActorInspectorField solid{{"solid", "Solid", {}, Kind::Boolean, false}, "Collision"};
    const ActorInspectorField count{{"count", "Triangles", {}, Kind::Float}, "Stats", {}, true};
    const ActorInspectorField color{{"color", "Color", {}, Kind::Float}, "Material"};
    const ActorInspectorField note{{"label", "Name", {}, Kind::Boolean}, "Text", "demo"};
    std::vector<qt::PropertyTarget> targets{
        {"first", "Left", {{}, {size, solid, count, color, note}}},
        {"second", "Right", {{}, {solid, size, color, count, note}}}};
    auto& fields = targets.back().details.fields;
    fields[0].defaultBoolean = true;
    fields[1].defaultFloat = 4;
    fields[1].maximum = 5;
    fields[2].section = "Other";
    QMainWindow window;
    bool reviewed = false;
    QTimer::singleShot(0, &window, [&] {
        auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if (!dialog) return;
        auto* property = dialog->findChild<QComboBox*>("sharedProperty");
        auto* op = dialog->findChild<QComboBox*>("sharedOperation");
        auto* input = dialog->findChild<QLineEdit*>("sharedNumber");
        auto* toggle = dialog->findChild<QComboBox*>("sharedToggle");
        auto* preview = dialog->findChild<QPushButton*>("sharedPreview");
        auto* table = dialog->findChild<QTreeWidget*>();
        auto* buttons = dialog->findChild<QDialogButtonBox*>();
        if (!property || !op || !input || !toggle || !preview || !table || !buttons ||
            property->count() != 2 || !input->text().isEmpty() || preview->isEnabled()) return dialog->reject();
        auto* save = buttons->button(QDialogButtonBox::Save);
        auto& draft = runtime.propertyDraft;
        input->setText("5.25");
        if (save->isEnabled() || preview->isEnabled() || !draft.empty() ||
            !table->topLevelItem(1)->text(2).startsWith("Outside")) return dialog->reject();
        op->setCurrentIndex(1);
        input->setText("-0.5");
        preview->click();
        if (draft.size() != 2 || draft[0].after != ActorFieldValue(1.5f) || draft[1].after != ActorFieldValue(3.5f) ||
            table->topLevelItemCount() != 3 || !save->isEnabled()) return dialog->reject();
        op->setCurrentIndex(2);
        input->setText("nan");
        if (preview->isEnabled() || save->isEnabled() || !draft.empty() || table->topLevelItemCount() != 2)
            return dialog->reject();
        input->setText("50");
        preview->click();
        if (draft.size() != 2 || draft[0].after != ActorFieldValue(1.f) || draft[1].after != ActorFieldValue(2.f))
            return dialog->reject();
        property->setCurrentIndex(1);
        if (preview->isEnabled() || save->isEnabled() || !draft.empty()) return dialog->reject();
        toggle->setCurrentIndex(1);
        preview->click();
        if (draft.size() != 2 || draft[0].before != ActorFieldValue(false) || draft[0].after != ActorFieldValue(true) ||
            draft[1].before != draft[1].after || !save->isEnabled()) return dialog->reject();
        reviewed = true;
        if (action == SharedAction::Cancel) return dialog->reject();
        runtime.geometryChanged = action == SharedAction::Stale;
        save->click();
        if (action == SharedAction::Stale)
            reviewed = !save->isEnabled() && preview->isEnabled() && draft.empty();
        if (dialog->isVisible()) dialog->reject();
    });
    std::string reason;
    const bool saved = qt::editSharedProperties(window, runtime, tools, targets, reason);
    if (!reviewed || saved != (action == SharedAction::Save) || runtime.saves != static_cast<unsigned>(saved) ||
        !runtime.propertyDraft.empty() || !reason.empty()) return false;
    targets.back().details.fields.clear();
    return !qt::editSharedProperties(window, runtime, tools, targets, reason) && !reason.empty();
}

enum class LightResult { Cancel, Save, Emitters, Stale };

bool fixtureLights(LightResult result) {
    GroupRuntime runtime;
    const std::vector<SceneLightOwner> links{{"lens", "Lens"}, {"case", "Display case"}};
    runtime.lights = {
        {"left", "Left strip", "Rect", true, {10, 2, {.4f, .7f, .9f}}, links},
        {"right", "Right strip", "Rect", true, {14, 3, {.1f, .4f, .8f}}, links},
        {"spot", "Hall spot", "Spot", true, {22, 4, {1, .7f, .2f}}, {}}
    };
    const auto original = runtime.lights;
    const EditorFixtureLightTools tools{
        [](const IEditorProjectRuntime* r, std::vector<SceneFixtureLight>* out) {
            if (out) *out = static_cast<const GroupRuntime*>(r)->lights;
            return true;
        },
        [](IEditorProjectRuntime* r, std::span<const SceneFixtureLightEdit> changes, std::string* error) {
            auto& state = *static_cast<GroupRuntime*>(r);
            if (!state.lightDraft.empty() && !changes.empty()) return false;
            if (!changes.empty() && changes.front().after.intensity > 30) {
                *error = "Intensity too high.";
                return false;
            }
            state.lightDraft.assign(changes.begin(), changes.end());
            return true;
        },
        [](IEditorProjectRuntime* r, std::span<const SceneFixtureLightEdit> changes, std::string* error) {
            auto& state = *static_cast<GroupRuntime*>(r);
            if (!state.lightDraft.empty()) return false;
            for (const auto& change : changes) {
                if (std::ranges::find(state.lights, change.before) == state.lights.end()) {
                    *error = "Stale fixture.";
                    return false;
                }
            }
            for (const auto& change : changes) std::ranges::find(state.lights, change.before)->values = change.after;
            ++state.saves;
            return true;
        }};
    QMainWindow window;
    std::vector<std::string> select;
    bool reviewed = false;
    QTimer::singleShot(0, &window, [&] {
        auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if (!dialog) return;
        auto* table = dialog->findChild<QTreeWidget*>();
        auto* mode = dialog->findChild<QComboBox*>();
        auto* search = dialog->findChild<QLineEdit*>();
        auto* buttons = dialog->findChild<QDialogButtonBox*>();
        QDoubleSpinBox* gain = nullptr;
        QDoubleSpinBox *range = nullptr, *red = nullptr;
        for (auto* box : dialog->findChildren<QDoubleSpinBox*>()) {
            if (box->accessibleName() == QStringLiteral("Intensity")) gain = box;
            if (box->accessibleName() == QStringLiteral("Range")) range = box;
            if (box->accessibleName() == QStringLiteral("R")) red = box;
        }
        QCheckBox* color = nullptr;
        for (auto* box : dialog->findChildren<QCheckBox*>())
            if (box->text() == QStringLiteral("Set linear RGB")) color = box;
        if (!table || !mode || !search || !buttons || !gain || !range || !red || !color ||
            table->topLevelItemCount() != 3 || !table->topLevelItem(2)->isHidden()) return dialog->reject();
        auto* save = buttons->button(QDialogButtonBox::Save);
        auto& draft = runtime.lightDraft;
        gain->setValue(400);
        if (save->isEnabled() || !draft.empty()) return dialog->reject();
        gain->setValue(50);
        if (!save->isEnabled() || draft.size() != 2 || draft[0].after.intensity != 5 ||
            draft[1].after.intensity != 7) return dialog->reject();
        mode->setCurrentIndex(1);
        if (save->isEnabled() || !draft.empty()) return dialog->reject();
        mode->setCurrentIndex(2);
        if (save->isEnabled() || draft.size() != 2 || draft[0].after.intensity || draft[1].after.intensity)
            return dialog->reject();
        mode->setCurrentIndex(0);
        if (result == LightResult::Emitters) {
            for (auto* button : dialog->findChildren<QPushButton*>()) {
                if (button->text() == QStringLiteral("Select Emitters")) {
                    reviewed = true;
                    return button->click();
                }
            }
            return dialog->reject();
        }
        search->setText(QStringLiteral("Right"));
        range->setValue(75);
        auto* source = table->topLevelItem(1);
        if (source->icon(5).isNull()) return dialog->reject();
        table->itemDoubleClicked(source, 5);
        if (!color->isChecked() || red->value() != .1) return dialog->reject();
        red->setValue(.25);
        if (draft.size() != 1 || draft[0].before != original[1] || draft[0].after !=
            SceneLightValues{7, 2.25f, {.25f, .4f, .8f}} || runtime.lights != original) return dialog->reject();
        reviewed = true;
        if (result == LightResult::Cancel) return dialog->reject();
        if (result == LightResult::Stale) runtime.lights[1].owners.clear();
        save->click();
        if (result == LightResult::Stale) {
            reviewed = dialog->isVisible() && !save->isEnabled();
            dialog->reject();
        }
    });
    QTimer::singleShot(2000, &window, [&] {
        if (auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget())) dialog->reject();
    });
    const char* ids[]{"case", "left"};
    const auto saved = qt::editFixtureLights(window, runtime, tools, ids, select);
    auto expected = original;
    if (result == LightResult::Save) expected[1].values = {7, 2.25f, {.25f, .4f, .8f}};
    if (result == LightResult::Stale) expected[1].owners.clear();
    return reviewed && saved == (result == LightResult::Save) && runtime.saves == unsigned(saved) &&
        runtime.lightDraft.empty() && runtime.lights == expected &&
        (result == LightResult::Emitters ? select == std::vector<std::string>{"lens"} : select.empty());
}

bool viewportImageComparison(const QString& editor) {
    QImage reference(2, 2, QImage::Format_RGBA8888);
    reference.fill(QColor(25, 50, 75, 200));
    QImage candidate = reference;
    candidate.setPixelColor(0, 1, QColor(25, 50, 75, 192));
    candidate.setPixelColor(1, 0, QColor(180, 20, 75, 200));
    const auto result = qt::compareViewportImagePixels(reference, candidate);
    const auto identical = qt::compareViewportImagePixels(reference, reference);
    if (result.changedPixels != 2 || result.maximumChannelError != 155 ||
        result.meanChannelError != 193.0 / 16.0 ||
        qGray(result.amplified.pixel(0, 1)) != 32 || qGray(result.amplified.pixel(1, 0)) != 255 ||
        qGray(result.amplified.pixel(0, 0)) != 0 ||
        identical.changedPixels != 0 || identical.meanChannelError != 0 || identical.maximumChannelError != 0) {
        return false;
    }
    QTemporaryDir folder;
    if (!folder.isValid()) {
        return false;
    }
    const auto before = folder.filePath(QStringLiteral("Reference à.png"));
    const auto after = folder.filePath(QStringLiteral("Candidate photo.png"));
    const auto other = folder.filePath(QStringLiteral("Different size.png"));
    QImage smaller(1, 2, QImage::Format_RGB888);
    smaller.fill(Qt::black);
    if (!reference.save(before, "png") || !candidate.save(after, "png") || !smaller.save(other, "png")) {
        return false;
    }
    const auto compare = [&](const QString& path, bool requireIdentical, int expectedExit) {
        QStringList args{QStringLiteral("--compare-viewport-images=") + before, path};
        if (requireIdentical) {
            args.push_back(QStringLiteral("--require-identical"));
        }
        QProcess process;
        auto environment = QProcessEnvironment::systemEnvironment();
        environment.insert(QStringLiteral("QT_QPA_PLATFORM"), QStringLiteral("unused-in-headless-compare"));
        process.setProcessEnvironment(environment);
        process.start(editor, args);
        if (!process.waitForFinished(10000) || process.exitStatus() != QProcess::NormalExit ||
            process.exitCode() != expectedExit) {
            std::cerr << process.errorString().toStdString() << '\n' << process.readAllStandardError().toStdString();
            return false;
        }
        const auto output = process.readAllStandardOutput();
        if (expectedExit == 2) {
            return output.isEmpty() && !process.readAllStandardError().isEmpty();
        }
        const bool same = path == before;
        const auto report = QJsonDocument::fromJson(output).object();
        return report.value(QStringLiteral("schema")).toString() == QStringLiteral("phlosion-viewport-image-comparison-v1") &&
            report.value(QStringLiteral("identical")).toBool(!same) == same &&
            report.value(QStringLiteral("width")).toInt() == 2 && report.value(QStringLiteral("height")).toInt() == 2 &&
            report.value(QStringLiteral("changed_pixels")).toInt(-1) == (same ? 0 : 2) &&
            report.value(QStringLiteral("maximum_channel_error")).toInt(-1) == (same ? 0 : 155) &&
            report.value(QStringLiteral("mean_channel_error")).toDouble(-1) == (same ? 0.0 : 193.0 / 16.0);
    };
    return compare(before, true, 0) && compare(after, false, 0) && compare(after, true, 1) &&
        compare(other, false, 2) && compare(folder.filePath(QStringLiteral("missing.png")), false, 2);
}

bool assetThumbnails() {
    using namespace engine::assets::phlosion;
    QTemporaryDir folder;
    if (!folder.isValid() || !QDir(folder.path()).mkpath(QStringLiteral("content/thumbnails/fixture"))) return false;
    const auto root = QDir(folder.path()).filesystemPath();
    const auto thumbnailFor = [&](const char* id, const char* path) {
        WorkspaceAsset entry;
        entry.id = id;
        entry.path = path;
        return qt::loadAssetThumbnail(root, entry);
    };
    QImage image(32, 16, QImage::Format_RGBA8888);
    image.fill(QColor(44, 140, 190));
    if (!image.save(folder.filePath(QStringLiteral("color.png")))
        || !image.save(folder.filePath(QStringLiteral("content/thumbnails/fixture/marker.png")))) return false;
    const auto texture = thumbnailFor("texture", "color.png");
    const auto authored = thumbnailFor("fixture/marker", "fixture://marker");
    const auto missing = thumbnailFor("missing", "missing.png");
    if (texture.isNull() || texture.pixelColor(16, 8) != image.pixelColor(16, 8) || texture != authored
        || !missing.isNull()) return false;

    WorkspaceAsset cachedAsset;
    cachedAsset.id = "texture";
    cachedAsset.path = "color.png";
    const auto cache = folder.filePath(QStringLiteral("cache"));
    const auto cached = qt::loadCachedAssetThumbnail(root, cachedAsset, cache);
    const auto entries = QDir(cache).entryList({QStringLiteral("*.png")}, QDir::Files);
    if (cached.isNull() || entries.size() != 1) return false;
    QFile cachedFile(QDir(cache).filePath(entries.front()));
    const auto cacheTime = QDateTime::fromMSecsSinceEpoch(1'000'000'000'000);
    if (!cachedFile.open(QIODevice::ReadWrite) || !cachedFile.setFileTime(cacheTime, QFileDevice::FileModificationTime)) return false;
    cachedFile.close();
    const auto loadedAgain = qt::loadCachedAssetThumbnail(root, cachedAsset, cache);
    if (loadedAgain.pixelColor(16, 8) != cached.pixelColor(16, 8) ||
        QFileInfo(cachedFile.fileName()).lastModified() != cacheTime) return false;
    QImage replacement(12, 21, QImage::Format_RGBA8888);
    replacement.fill(QColor(223, 54, 31));
    if (!replacement.save(folder.filePath(QStringLiteral("color.png")))) return false;
    const auto refreshed = qt::loadCachedAssetThumbnail(root, cachedAsset, cache);
    if (refreshed.isNull() || refreshed.pixelColor(16, 8) != replacement.pixelColor(0, 0)) return false;

    QImage rgba(160, 160, QImage::Format_RGBA8888);
    rgba.fill(QColor(144, 58, 220));
    ktxTextureCreateInfo textureInfo{};
    textureInfo.vkFormat = 37; // VK_FORMAT_R8G8B8A8_UNORM
    textureInfo.baseWidth = rgba.width();
    textureInfo.baseHeight = rgba.height();
    textureInfo.numDimensions = 2;
    textureInfo.baseDepth = textureInfo.numLevels = textureInfo.numLayers = textureInfo.numFaces = 1;
    ktxTexture2* raw = nullptr;
    if (ktxTexture2_Create(&textureInfo, KTX_TEXTURE_CREATE_ALLOC_STORAGE, &raw) != KTX_SUCCESS) return false;
    const auto ktxPath = folder.filePath(QStringLiteral("color.ktx2"));
    const bool written = ktxTexture_SetImageFromMemory(ktxTexture(raw), 0, 0, 0, rgba.constBits(), rgba.sizeInBytes()) == KTX_SUCCESS
        && ktxTexture_WriteToNamedFile(ktxTexture(raw), QFile::encodeName(ktxPath).constData()) == KTX_SUCCESS;
    ktxTexture2_Destroy(raw);
    if (!written) return false;
    const auto cookedTexture = thumbnailFor("cooked-color", "color.ktx2");
    if (cookedTexture != rgba) return false;

    QFile jpeg(folder.filePath(QStringLiteral("color.jpg")));
    if (!jpeg.open(QIODevice::WriteOnly) || !stbi_write_jpg_to_func([](void* file, void* data, int size) {
            static_cast<QFile*>(file)->write(static_cast<const char*>(data), size);
        }, &jpeg, image.width(), image.height(), 4, image.constBits(), 90)) return false;
    jpeg.close();
    const auto jpegImage = thumbnailFor("loose-color", "color.jpg");
    const auto jpegColor = jpegImage.pixelColor(16, 8);
    if (!jpegColor.isValid() || std::abs(jpegColor.blue() - 190) > 4) return false;

    const MeshAsset mesh{
        .meshId = "marker", .vertices = {{{-1, -1, 0}}, {{1, -1, 0}}, {{0, 1, 0}}}, .indices = {0, 1, 2},
        .submeshes = {{0, 3, 0}}, .materialSlots = {"marker"}, .bounds = {{-1, -1, 0}, {1, 1, 0}}};
    std::vector<std::uint8_t> meshBytes;
    std::vector<std::uint8_t> prefabBytes;
    if (!encodeMeshAsset(mesh, meshBytes)
        || !encodePrefabArchive("fixture/prop", "Object", "{}", {{"mesh.phmesh", meshBytes}}, prefabBytes)) return false;
    QFile prefab(folder.filePath(QStringLiteral("prop.phlo")));
    const auto byteCount = static_cast<qint64>(prefabBytes.size());
    if (!prefab.open(QIODevice::WriteOnly) ||
        prefab.write(reinterpret_cast<const char*>(prefabBytes.data()), byteCount) != byteCount) return false;
    prefab.close();
    const auto thumbnail = thumbnailFor("fixture/prop", "prop.phlo");
    return !thumbnail.isNull() && thumbnail.pixelColor(thumbnail.width() / 2, thumbnail.height() / 2).alpha() > 0;
}

bool assetBrowser() {
    QTemporaryDir folder;
    if (!folder.isValid()) {
        return false;
    }
    std::vector<std::uint8_t> bytes;
    if (!engine::assets::phlosion::encodePrefabArchive("fixture/marker-prop", "Object", R"({"source":"marker.glb"})",
            {}, {{"marker.phmesh", 134u}}, bytes)) {
        return false;
    }
    if (!QDir(folder.path()).mkpath(QStringLiteral("props/assemblies"))) return false;
    QFile prefab(folder.filePath(QStringLiteral("props/assemblies/marker_prop.phlo")));
    QFile invalid(folder.filePath(QStringLiteral("broken.phscene")));
    if (!prefab.open(QIODevice::WriteOnly) || !invalid.open(QIODevice::WriteOnly) ||
        prefab.write(reinterpret_cast<const char*>(bytes.data()), static_cast<qint64>(bytes.size())) != static_cast<qint64>(bytes.size()) ||
        invalid.write("bad header") != 10) {
        return false;
    }
    prefab.close();
    invalid.close();

    Runtime runtime;
    ProjectDescriptor descriptor;
    const AssetBrowserSources sources{.workspace = "drafts", .libraryMounts = {"fixture-library"}};
    descriptor.contentMounts.push_back({.id = "fixture", .root = ".", .assetBrowserExcludePatterns = {}});
    descriptor.contentMounts.push_back({.id = "fixture-library", .root = "depot",
        .assetBrowserExcludePatterns = {}});
    const auto descriptorPath = folder.filePath(QStringLiteral("phlosion.project.json"));
    const qt::ProjectBrowserPaths profile{folder.filePath(QStringLiteral("state")), {}, {}};
    qt::ProjectWindow window(descriptorPath, QStringLiteral("Fixture"), profile, true);
    window.recordProjectOpened();
    auto* dock = qt::addAssetBrowser(window, runtime, descriptor, QDir(folder.path()).filesystemPath(), {}, {},
        false, {}, {}, {}, [](const IEditorProjectRuntime*, std::string* records) {
            *records = R"({"used_ids":["fixture/marker","drafts/draft.png","depot/shared.png"]})";
        }, sources);
    window.addContentDrawer(*window.menuBar()->addMenu(QStringLiteral("View")), *dock);
    const QKeyEvent drawerKey(QEvent::KeyPress, Qt::Key_Space, Qt::ControlModifier);
    if (!window.triggerWorkspaceShortcut(drawerKey) || !dock->isHidden() ||
        !window.triggerWorkspaceShortcut(drawerKey) || dock->isHidden()) return false;
    auto* results = dock->findChild<QTreeWidget*>(QStringLiteral("AssetCatalogResults"));
    auto* tiles = dock->findChild<QListView*>(QStringLiteral("AssetCatalogTiles"));
    auto* folders = dock->findChild<QTreeWidget*>(QStringLiteral("AssetCatalogFolders"));
    const auto action = [dock](const char* name) { return dock->findChild<QAction*>(QString::fromLatin1(name)); };
    auto* list = action("AssetDisplay1");
    auto* large = action("AssetTileSize2");
    auto* paths = action("AssetGrouping1");
    auto* detailsMenu = action("AssetDetailsPane");
    auto* back = dock->findChild<QToolButton*>(QStringLiteral("ContentBrowserBack"));
    auto* forward = dock->findChild<QToolButton*>(QStringLiteral("ContentBrowserForward"));
    auto* up = dock->findChild<QToolButton*>(QStringLiteral("ContentBrowserUp"));
    auto* package = dock->findChild<QTreeWidget*>(QStringLiteral("CookedPackageFiles"));
    auto* search = dock->findChild<QLineEdit*>(QStringLiteral("AssetSearch"));
    auto* folderSearch = dock->findChild<QLineEdit*>(QStringLiteral("AssetFolderSearch"));
    auto* chips = dock->findChild<QToolBar*>(QStringLiteral("ActiveAssetFilters"));
    auto* details = dock->findChild<QPlainTextEdit*>();
    auto* inspect = dock->findChild<QPushButton*>(QStringLiteral("InspectCookedAsset"));
    auto* refresh = dock->findChild<QPushButton*>(QStringLiteral("RefreshAssetCatalog"));
    auto* favorite = dock->findChild<QPushButton*>(QStringLiteral("FavoriteAsset"));
    if (!results || !tiles || !folders || !list || !large || !paths || !detailsMenu || !back || !forward || !up
        || !package || !search || !folderSearch || !chips || !details || !inspect || !refresh || !favorite
        || results->topLevelItemCount() != 3 || favorite->isEnabled()
        || tiles->viewMode() != QListView::IconMode || tiles->selectionModel() != results->selectionModel()
        || list->isChecked() || detailsMenu->isChecked() || back->isEnabled() || forward->isEnabled() || up->isEnabled()) {
        return false;
    }
    auto* root = folders->topLevelItem(2);
    if (!root || root->childCount() != 3 || root->child(0)->text(0) != QStringLiteral("Project Content")
        || root->child(1)->text(0) != QStringLiteral("Libraries")
        || root->child(2)->text(0) != QStringLiteral("Workspace")) return false;
    auto* project = root->child(0);
    auto* markers = project->child(0);
    if (!markers || markers->text(0) != QStringLiteral("Markers")
        || results->topLevelItem(0)->text(1) != QStringLiteral("Folder")) return false;
    folderSearch->setText(QStringLiteral("runtime"));
    if (markers->isHidden() || !project->child(1)->isHidden()) return false;
    folderSearch->clear();
    if (project->child(1)->isHidden()) return false;
    window.show();
    window.activateWindow();
    QApplication::processEvents();
    search->setText(QStringLiteral("No matching asset 5738"));
    search->setFocus();
    const auto downFromSearch = [&] {
        QKeyEvent down(QEvent::KeyPress, Qt::Key_Down, Qt::NoModifier);
        QApplication::sendEvent(search, &down);
    };
    downFromSearch();
    if (window.focusWidget() != search) return false;
    search->setText(QStringLiteral("Runtime Marker"));
    downFromSearch();
    if (window.focusWidget() != tiles || !tiles->currentIndex().isValid()) return false;
    QKeyEvent find(QEvent::KeyPress, Qt::Key_F, Qt::ControlModifier);
    QApplication::sendEvent(tiles, &find);
    if (window.focusWidget() != search || search->selectedText() != search->text()) return false;
    list->trigger();
    search->setFocus();
    downFromSearch();
    if (window.focusWidget() != results || !results->currentIndex().isValid()) return false;
    auto* tileDisplay = action("AssetDisplay0");
    if (!tileDisplay) return false;
    tileDisplay->trigger();
    search->clear();
    window.hide();
    tiles->activated(tiles->model()->index(0, 0));
    if (folders->currentItem() != project) return false;
    tiles->activated(tiles->model()->index(0, 0));
    if (folders->currentItem() != markers || results->topLevelItemCount() != 1
        || results->topLevelItem(0)->text(0) != QStringLiteral("Runtime") || !back->isEnabled()) return false;
    search->setText(QStringLiteral("Runtime Marker"));
    if (results->topLevelItemCount() != 1 || results->topLevelItem(0)->text(1) != QStringLiteral("Mesh")) return false;
    search->clear();
    back->click();
    if (folders->currentItem() != project || !forward->isEnabled()) return false;
    forward->click();
    if (folders->currentItem() != markers || !up->isEnabled()) return false;
    tiles->activated(tiles->model()->index(0, 0));
    if (folders->currentItem() != markers->child(0)) return false;
    up->click();
    if (folders->currentItem() != markers) return false;
    for (auto* crumb : dock->findChildren<QToolButton*>()) {
        if (!crumb->isHidden() && crumb->text() == QStringLiteral("Content")) crumb->click();
    }
    const auto oldSize = tiles->gridSize();
    large->trigger();
    if (folders->currentItem() != root || results->topLevelItemCount() != 3 || tiles->gridSize().width() <= oldSize.width()) {
        return false;
    }
    auto* subfolders = action("AssetSubfolders");
    if (!subfolders) return false;
    subfolders->trigger();
    if (results->topLevelItemCount() != 6) return false;
    subfolders->trigger();
    paths->trigger();
    root = folders->topLevelItem(2);
    project = root->child(0);
    if (project->childCount() != 2 || project->child(1)->text(0) != QStringLiteral("props")
        || project->child(1)->child(0)->text(0) != QStringLiteral("assemblies") || results->topLevelItemCount() != 3) return false;
    QAction* mesh = nullptr;
    QAction* objectPrefab = nullptr;
    for (auto* type : dock->findChildren<QAction*>(QStringLiteral("AssetTypeFilter"))) {
        if (type->text() == QStringLiteral("Mesh")) mesh = type;
        if (type->text() == QStringLiteral("Object Prefab")) objectPrefab = type;
    }
    if (!mesh || !objectPrefab) return false;
    mesh->trigger();
    if (results->topLevelItemCount() != 1 || results->topLevelItem(0)->text(1) != QStringLiteral("Mesh")) return false;
    objectPrefab->trigger();
    if (results->topLevelItemCount() != 2) return false;
    const auto chipActions = chips->actions();
    const auto prefabChip = std::ranges::find_if(chipActions, [](const QAction* chip) {
        return chip->text().startsWith(QStringLiteral("Object Prefab"));
    });
    if (prefabChip == chipActions.end() || !(*prefabChip)->isVisible()) return false;
    (*prefabChip)->trigger();
    if (objectPrefab->isChecked() || results->topLevelItemCount() != 1) return false;
    mesh->trigger();
    action("AssetUse2")->trigger();
    if (results->topLevelItemCount() != 1 || results->topLevelItem(0)->text(0) != QStringLiteral("Runtime Marker")) {
        return false;
    }
    tiles->setCurrentIndex(tiles->model()->index(0, 0));
    list->trigger();
    if (results->currentItem() != results->topLevelItem(0)) return false;
    if (inspect->isEnabled() || !favorite->isEnabled() || favorite->isChecked()) {
        return false;
    }
    favorite->click();
    const qt::ProjectWindow reopened(descriptorPath, QStringLiteral("Fixture"), profile, true);
    const qt::ProjectWindow other(folder.filePath(QStringLiteral("other.project.json")), QStringLiteral("Other"), profile, true);
    const qt::ProjectWindow bounded(descriptorPath, QStringLiteral("Fixture"), profile, false);
    if (!favorite->isChecked() || reopened.favoriteAssets().size() != 1 ||
        !other.favoriteAssets().isEmpty() || !bounded.favoriteAssets().isEmpty()
        || !reopened.contentBrowserLayout().mountedFolders || !reopened.contentBrowserLayout().listView
        || reopened.contentBrowserLayout().tileSize != tiles->gridSize().width()
        || other.contentBrowserLayout().listView || bounded.contentBrowserLayout().mountedFolders) {
        return false;
    }
    folders->setCurrentItem(folders->topLevelItem(0));
    action("AssetUse0")->trigger();
    if (results->topLevelItemCount() != 1 || !results->currentItem() || !favorite->isChecked()) {
        return false;
    }
    search->setText(QStringLiteral("not an asset"));
    if (results->topLevelItemCount() != 0 || favorite->isEnabled()) {
        return false;
    }
    search->clear();
    results->setCurrentItem(results->topLevelItem(0));
    favorite->click();
    if (results->topLevelItemCount() != 0 || !reopened.favoriteAssets().isEmpty()) {
        return false;
    }
    if (reopened.contentBrowserLayout().folder.isEmpty()) return false;
    folders->setCurrentItem(root);
    action("AssetUse2")->trigger();
    action("AssetSource1")->trigger();
    if (results->topLevelItemCount() != 0) {
        return false;
    }
    action("AssetUse1")->trigger();
    search->setText(QStringLiteral("MARKER_PROP.PHLO"));
    if (results->topLevelItemCount() != 1) {
        return false;
    }
    results->setCurrentItem(results->topLevelItem(0));
    const auto addedPath = folder.filePath(QStringLiteral("new_prop.phlo"));
    if (!QFile::copy(prefab.fileName(), addedPath)) {
        return false;
    }
    const auto awaitRefresh = [&] {
        QEventLoop wait;
        QTimer poll;
        QObject::connect(&poll, &QTimer::timeout, &wait, [&] {
            if (refresh->isEnabled()) wait.quit();
        });
        QTimer::singleShot(8000, &wait, &QEventLoop::quit);
        poll.start(10);
        wait.exec();
        return refresh->isEnabled();
    };
    qt::reloadAssetBrowser(*dock, true);
    if (refresh->isEnabled() || !inspect->isEnabled() || !results->currentItem() || !awaitRefresh() ||
        !inspect->isEnabled() || !results->currentItem()) {
        return false;
    }
    search->setText(QStringLiteral("NEW_PROP.PHLO"));
    if (results->topLevelItemCount() != 1 || !QFile::remove(addedPath)) {
        return false;
    }
    refresh->click();
    if (results->topLevelItemCount() != 1 || !awaitRefresh() || results->topLevelItemCount() != 0) {
        return false;
    }
    search->setText(QStringLiteral("MARKER_PROP.PHLO"));
    if (results->topLevelItemCount() != 1) {
        return false;
    }
    results->setCurrentItem(results->topLevelItem(0));
    const auto inspectFile = [&] {
        QEventLoop wait;
        QTimer poll;
        QObject::connect(&poll, &QTimer::timeout, &wait, [&] {
            if (inspect->isEnabled()) wait.quit();
        });
        QTimer::singleShot(8000, &wait, &QEventLoop::quit);
        inspect->click();
        poll.start(10);
        wait.exec();
        return details->toPlainText();
    };
    const auto manifest = inspectFile();
    if (!manifest.contains(QStringLiteral("Cooked archive\n")) || !manifest.contains(QStringLiteral("marker.phmesh")) ||
        !manifest.contains(QStringLiteral("marker.glb")) || package->topLevelItemCount() != 1 ||
        package->topLevelItem(0)->text(0) != QStringLiteral("marker.phmesh") ||
        package->topLevelItem(0)->text(1) != QStringLiteral("Required") ||
        package->topLevelItem(0)->text(3) != QStringLiteral("86")) {
        return false;
    }
    if (!detailsMenu->isChecked()) return false;
    action("AssetUse0")->trigger();
    search->setText(QStringLiteral("broken"));
    if (results->topLevelItemCount() != 1) {
        return false;
    }
    results->setCurrentItem(results->topLevelItem(0));
    if (!inspectFile().contains(QStringLiteral("Cooked file inspection failed"))) return false;
    folders->setCurrentItem(folders->topLevelItem(0));
    dock->hide();
    if (qt::revealAssetInBrowser(*dock, "unknown") || !dock->isHidden() ||
        !qt::revealAssetInBrowser(*dock, "fixture/marker") || dock->isHidden()) return false;
    if (!(search->text().isEmpty() &&
        folders->currentItem()->text(0) == QStringLiteral("Runtime") &&
        tiles->currentIndex().data().toString() == QStringLiteral("Runtime Marker") && list->isChecked())) return false;

    const auto writeTexture = [&](const QString& dir, const QString& name) {
        if (!QDir(folder.path()).mkpath(dir)) return false;
        QImage texture(4, 4, QImage::Format_RGBA8888);
        texture.fill(Qt::white);
        return texture.save(folder.filePath(dir + u'/' + name));
    };
    if (!writeTexture(QStringLiteral("depot"), QStringLiteral("shared.png"))
        || !writeTexture(QStringLiteral("drafts"), QStringLiteral("draft.png"))) return false;
    action("AssetGrouping0")->trigger();
    qt::reloadAssetBrowser(*dock, true);
    if (!awaitRefresh()) return false;
    root = folders->topLevelItem(2);
    folders->setCurrentItem(root->child(1));
    if (results->topLevelItemCount() != 1 ||
        !results->topLevelItem(0)->text(0).contains(QStringLiteral("shared"), Qt::CaseInsensitive)) return false;
    folders->setCurrentItem(root->child(2));
    if (results->topLevelItemCount() != 1 ||
        !results->topLevelItem(0)->text(0).contains(QStringLiteral("draft"), Qt::CaseInsensitive)) return false;
    folders->setCurrentItem(folders->topLevelItem(1));
    if (results->topLevelItemCount() != 2) return false;
    search->setText(QStringLiteral("draft"));
    if (results->topLevelItemCount() != 0) return false;
    folders->setCurrentItem(root);
    auto* validate = action("ValidateCookedAssets");
    if (results->topLevelItemCount() != 1 || !validate) return false;
    const auto validationReport = [&]() -> QDialog* {
        QEventLoop wait;
        QTimer poll;
        QObject::connect(&poll, &QTimer::timeout, &wait, [&] {
            if (validate->isEnabled()) wait.quit();
        });
        validate->trigger();
        if (validate->isEnabled()) return nullptr;
        QTimer::singleShot(8000, &wait, &QEventLoop::quit);
        poll.start(10);
        wait.exec();
        return dock->findChild<QDialog*>(QStringLiteral("CookedAssetValidation"));
    };
    auto* report = validationReport();
    if (!report) return false;
    auto* issues = report->findChild<QTreeWidget*>(QStringLiteral("CookedAssetValidationIssues"));
    auto* browse = report->findChild<QPushButton*>(QStringLiteral("BrowseInvalidCookedAsset"));
    if (!issues || issues->topLevelItemCount() != 1 ||
        issues->topLevelItem(0)->text(0) != QStringLiteral("broken.phscene") || !browse || !browse->isEnabled()) return false;
    browse->click();
    if (report->isVisible() || !results->currentItem() ||
        !results->currentItem()->text(0).contains(QStringLiteral("broken"), Qt::CaseInsensitive) || !invalid.remove()) return false;
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    report = validationReport();
    if (!report) return false;
    auto* summary = report->findChild<QLabel*>(QStringLiteral("CookedAssetValidationSummary"));
    return summary && summary->text().contains(QStringLiteral("No issues found.")) &&
        !report->findChild<QTreeWidget*>(QStringLiteral("CookedAssetValidationIssues"));
}

bool backgroundAssetCatalog() {
    QTemporaryDir sandbox;
    if (!sandbox.isValid()) return false;
    const QDir root(sandbox.path());
    if (!root.mkpath(QStringLiteral("content/props"))) return false;
    QFile asset(root.filePath(QStringLiteral("content/props/new_prop.phlo")));
    std::vector<std::uint8_t> bytes;
    if (!engine::assets::phlosion::encodePrefabArchive("fixture/new-prop", "Object", "{}",
            {}, {{"fixture.phmesh", 1u}}, bytes) || !asset.open(QIODevice::WriteOnly) ||
        asset.write(reinterpret_cast<const char*>(bytes.data()), static_cast<qint64>(bytes.size())) !=
            static_cast<qint64>(bytes.size())) return false;
    asset.close();

    Runtime runtime;
    ProjectDescriptor descriptor;
    descriptor.contentMounts.push_back({.id = "fixture", .root = "content", .assetBrowserExcludePatterns = {}});
    descriptor.contentMounts.push_back({.id = "library", .root = "missing-library"});
    descriptor.contentMounts.push_back({.id = "optional", .root = "optional-content", .required = false});
    qt::ProjectWindow window(root.filePath(QStringLiteral("phlosion.project.json")), QStringLiteral("Catalog Fixture"),
        {root.filePath(QStringLiteral("state")), {}, {}}, false);
    auto* dock = qt::addAssetBrowser(window, runtime, descriptor, root.filesystemPath(), {}, {},
        false, {}, {}, {}, nullptr, {}, qt::AssetCatalogStartup::Background);
    const auto initial = qt::assetBrowserAssets(*dock);
    auto* missing = dock->findChild<QPushButton*>(QStringLiteral("MissingContentMounts"));
    auto* refresh = dock->findChild<QPushButton*>(QStringLiteral("RefreshAssetCatalog"));
    if (!missing || !missing->isHidden() || !refresh || initial.size() != 1 || initial.front().id != "fixture/marker" || qt::assetBrowserStartupTimings(*dock) ||
        !qt::revealAssetInBrowser(*dock, "content/props/new_prop.phlo")) return false;

    QEventLoop wait;
    QTimer poll;
    QObject::connect(&poll, &QTimer::timeout, &wait, [&] {
        if (qt::assetBrowserStartupTimings(*dock)) wait.quit();
    });
    QTimer::singleShot(5000, &wait, &QEventLoop::quit);
    poll.start(10);
    wait.exec();
    const auto timing = qt::assetBrowserStartupTimings(*dock);
    const auto* results = dock->findChild<QTreeWidget*>(QStringLiteral("AssetCatalogResults"));
    if (!timing || !timing->background || timing->cookedCount != 1 || timing->totalCount != 2 ||
        timing->discoveryMs < 0 || timing->publishMs < 0 || !results || !results->currentItem() ||
        !results->currentItem()->text(0).contains(QStringLiteral("new prop"), Qt::CaseInsensitive) ||
        qt::revealAssetInBrowser(*dock, "unknown") || missing->isHidden() ||
        !missing->accessibleDescription().contains(QDir::toNativeSeparators(root.filePath(QStringLiteral("missing-library")))) ||
        missing->accessibleDescription().contains(QStringLiteral("optional-content"))) return false;
    if (!root.mkdir(QStringLiteral("missing-library"))) return false;
    QEventLoop refreshWait;
    QTimer refreshPoll;
    QObject::connect(&refreshPoll, &QTimer::timeout, &refreshWait, [&] {
        if (refresh->isEnabled()) refreshWait.quit();
    });
    refresh->click();
    if (refresh->isEnabled()) return false;
    QTimer::singleShot(5000, &refreshWait, &QEventLoop::quit);
    refreshPoll.start(10);
    refreshWait.exec();
    return refresh->isEnabled() && missing->isHidden() && missing->accessibleDescription().isEmpty();
}

bool importModel() {
    QTemporaryDir sandbox;
    if (!sandbox.isValid()) return false;
    const QDir root(sandbox.path());
    const auto candidatePath = QStringLiteral("drafts/\u5834\u666f/preview-prop.gltf");
    if (!root.mkpath(QStringLiteral("drafts/\u5834\u666f")) || !root.mkpath(QStringLiteral("content"))) return false;
    const auto source = root.filePath(candidatePath);
    QFile model(source);
    if (!model.open(QIODevice::WriteOnly)) return false;
    const QByteArray positions = QByteArray::fromHex(
        "0000000000000000000000000000803f0000000000000000000000000000803f00000000");
    const auto document = QByteArray(R"({
        "asset":{"version":"2.0"},"scenes":[{"nodes":[0]}],"scene":0,"nodes":[{"mesh":0}],
        "meshes":[{"primitives":[{"attributes":{"POSITION":0}}]}],
        "accessors":[{"bufferView":0,"componentType":5126,"count":3,"type":"VEC3","min":[0,0,0],"max":[1,1,0]}],
        "bufferViews":[{"buffer":0,"byteLength":36}],
        "buffers":[{"byteLength":36,"uri":"data:application/octet-stream;base64,)")
        + positions.toBase64() + "\"}]}";
    if (model.write(document) != document.size()) return false;
    model.close();
    if (!QFile::copy(source, root.filePath(QStringLiteral("content/uncooked.glb")))) return false;
    const bool nativeDialogs = !QCoreApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
    QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    const auto restoreDialogPreference = qScopeGuard([nativeDialogs] {
        QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs, !nativeDialogs);
    });
    Runtime runtime;
    ProjectDescriptor descriptor;
    descriptor.contentMounts.push_back({.id = "project", .root = "content", .assetBrowserExcludePatterns = {}});
    qt::ProjectWindow window(root.filePath(QStringLiteral("phlosion.project.json")), QStringLiteral("Import Fixture"),
        {root.filePath(QStringLiteral("state")), {}, {}}, false);
    std::vector<std::string> refreshed;
    engine::render::gltf::scene::CookedStaticScene placed;
    auto* dock = qt::addAssetBrowser(window, runtime, descriptor, root.filesystemPath(), {}, {},
        false, {}, {}, {}, [](const IEditorProjectRuntime*, std::string* records) {
            *records = R"({"placeable_static_mounts":["project"]})";
        }, {.workspace = "drafts"}, qt::AssetCatalogStartup::Synchronous, [&](const char* path, std::string* error) {
            refreshed.emplace_back(path);
            return engine::render::gltf::scene::loadCookedStaticScene(root.filesystemPath() / path, placed, error);
        });
    auto* import = dock->findChild<QPushButton*>(QStringLiteral("ImportStaticModel"));
    auto* catalog = dock->findChild<QTreeWidget*>(QStringLiteral("AssetCatalogResults"));
    if (!import || !catalog || !import->isEnabled()) return false;
    const auto draftAssets = qt::assetBrowserAssets(*dock);
    const auto candidate = std::ranges::find(draftAssets, candidatePath.toStdString(), &WorkspaceAsset::id);
    if (candidate == draftAssets.end() || !candidate->modelSource || candidate->origin != AssetOrigin::Workspace ||
        candidate->previewable3d || candidate->sceneInstantiable ||
        std::ranges::find(draftAssets, "content/uncooked.glb", &WorkspaceAsset::id) != draftAssets.end() ||
        !filterAssetBrowser(draftAssets, "", "preview-prop", 0, {.source = AssetBrowserSource::Cooked}).empty() ||
        !qt::revealAssetInBrowser(*dock, candidate->id)) return false;
    auto* review = dock->findChild<QPushButton*>(QStringLiteral("OpenCatalogAsset"));
    if (!review || !review->isEnabled() || !review->text().startsWith(QStringLiteral("Review Import"))) return false;
    bool workspaceReviewed = false;
    QTimer cancelReview;
    QObject::connect(&cancelReview, &QTimer::timeout, &window, [&] {
        auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if (!dialog) return;
        const auto* id = dialog->findChild<QLineEdit*>(QStringLiteral("StaticModelImportId"));
        const auto* summary = dialog->findChild<QLabel*>(QStringLiteral("StaticModelCandidateSummary"));
        if (!id || !summary || !summary->text().contains(QStringLiteral("Vertices 3"))) return;
        workspaceReviewed = id->text() == QStringLiteral("preview-prop");
        dialog->reject();
    });
    QTimer reviewTimeout;
    reviewTimeout.setSingleShot(true);
    QObject::connect(&reviewTimeout, &QTimer::timeout, &window, [] {
        if (auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget())) dialog->reject();
    });
    cancelReview.start(10);
    reviewTimeout.start(5000);
    review->click();
    cancelReview.stop();
    reviewTimeout.stop();
    if (!workspaceReviewed || root.exists(QStringLiteral("content/Imported"))) return false;
    catalog->setCurrentItem(nullptr);

    bool choseSource = false;
    bool choseTarget = false;
    bool choseReimport = false;
    auto selectedSource = source;
    QTimer driveDialogs;
    QObject::connect(&driveDialogs, &QTimer::timeout, &window, [&] {
        if (!choseReimport) {
            for (auto* menu : catalog->findChildren<QMenu*>()) {
                if (!menu->isVisible()) continue;
                for (auto* action : menu->actions()) {
                    if (!action->text().startsWith(QStringLiteral("Reimport Model"))) continue;
                    const auto item = menu->actionGeometry(action).center();
                    const QPointF local(item);
                    const QPointF global(menu->mapToGlobal(item));
                    choseReimport = true;
                    QCoreApplication::postEvent(menu, new QMouseEvent(QEvent::MouseButtonPress, local, global,
                        Qt::LeftButton, Qt::LeftButton, Qt::NoModifier));
                    QCoreApplication::postEvent(menu, new QMouseEvent(QEvent::MouseButtonRelease, local, global,
                        Qt::LeftButton, Qt::NoButton, Qt::NoModifier));
                    return;
                }
            }
        }
        auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if (auto* sourceDialog = qobject_cast<QFileDialog*>(dialog)) {
            auto* input = sourceDialog->findChild<QLineEdit*>(QStringLiteral("fileNameEdit"));
            auto* buttons = sourceDialog->findChild<QDialogButtonBox*>();
            auto* openSource = buttons ? buttons->button(QDialogButtonBox::Open) : nullptr;
            if (!input || !openSource) return;
            const auto absoluteSource = QDir::toNativeSeparators(selectedSource);
            if (input->text() != absoluteSource) input->setText(absoluteSource);
            if (openSource->isEnabled()) {
                choseSource = true;
                openSource->click();
            }
        } else if (dialog && !choseTarget) {
            const auto* id = dialog->findChild<QLineEdit*>(QStringLiteral("StaticModelImportId"));
            auto* buttons = dialog->findChild<QDialogButtonBox*>();
            const auto* summary = dialog->findChild<QLabel*>(QStringLiteral("StaticModelCandidateSummary"));
            auto* confirm = buttons ? buttons->button(QDialogButtonBox::Ok) : nullptr;
            if (!id || id->text() != QStringLiteral("preview-prop") || !summary ||
                !summary->text().contains(QStringLiteral("Vertices 3")) || !confirm || !confirm->isEnabled()) return;
            choseTarget = true;
            confirm->click();
        }
    });
    QTimer timeout;
    timeout.setSingleShot(true);
    QObject::connect(&timeout, &QTimer::timeout, &window, [] {
        if (auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget())) {
            std::cerr << "Timed out in " << dialog->windowTitle().toStdString() << '\n';
            if (const auto* picker = qobject_cast<QFileDialog*>(dialog)) {
                std::cerr << "Selected source " << picker->selectedFiles().join(QStringLiteral(", ")).toStdString() << '\n';
            }
            if (const auto* summary = dialog->findChild<QLabel*>(QStringLiteral("StaticModelCandidateSummary"))) {
                std::cerr << summary->text().toStdString() << '\n';
            }
            dialog->reject();
        }
        if (auto* menu = qobject_cast<QMenu*>(QApplication::activePopupWidget())) menu->close();
    });
    driveDialogs.start(10);
    timeout.start(5000);
    import->click();
    driveDialogs.stop();
    timeout.stop();
    if (!choseSource || !choseTarget) return false;

    QEventLoop wait;
    QTimer poll;
    QObject::connect(&poll, &QTimer::timeout, &wait, [&] {
        if (catalog->currentItem()) wait.quit();
    });
    QTimer::singleShot(8000, &wait, &QEventLoop::quit);
    poll.start(10);
    wait.exec();
    poll.stop();
    const auto assets = qt::assetBrowserAssets(*dock);
    const auto imported = std::ranges::find_if(assets, [](const WorkspaceAsset& asset) {
        return asset.typeName == "Static Mesh" && asset.path.starts_with("content/Imported/objects/");
    });
    if (!import->isEnabled() || !catalog->currentItem() || imported == assets.end() ||
        !catalog->currentItem()->text(0).contains(QStringLiteral("preview"), Qt::CaseInsensitive)) return false;
    if (!imported->sceneInstantiable || !refreshed.empty() ||
        !engine::render::gltf::scene::loadCookedStaticScene(root.filesystemPath() / imported->path, placed)) return false;
    const auto original = placed.asset;
    const auto importedId = imported->id;
    const auto contentHash = [&] {
        const auto current = qt::assetBrowserAssets(*dock);
        const auto asset = std::ranges::find(current, importedId, &WorkspaceAsset::id);
        if (asset == current.end()) return std::string{};
        const auto hash = std::ranges::find(asset->properties, "Declared content hash", &WorkspaceProperty::name);
        return hash == asset->properties.end() ? std::string{} : hash->value;
    };
    const auto originalHash = contentHash();
    auto revision = document;
    revision.replace(R"("POSITION":0}})", R"("POSITION":0},"material":0})");
    revision.replace(R"("buffers":[)",
        R"("materials":[{"pbrMetallicRoughness":{"baseColorFactor":[0.1,0.8,0.2,1]}}],"buffers":[)");
    selectedSource = root.filePath(QStringLiteral("revised-prop.gltf"));
    QFile revisedSource(selectedSource);
    if (originalHash.empty() || revision == document || !revisedSource.open(QIODevice::WriteOnly) ||
        revisedSource.write(revision) != revision.size()) return false;
    revisedSource.close();

    auto* displayList = dock->findChild<QAction*>(QStringLiteral("AssetDisplay1"));
    if (!displayList) return false;
    displayList->trigger();
    window.resize(1000, 700);
    window.show();
    dock->show();
    QCoreApplication::processEvents();
    const auto assetRect = catalog->visualItemRect(catalog->currentItem());
    if (!assetRect.isValid()) return false;
    choseSource = false;
    choseTarget = false;
    driveDialogs.start(10);
    timeout.start(5000);
    const bool menuOpened = QMetaObject::invokeMethod(catalog, "customContextMenuRequested", Qt::DirectConnection,
        Q_ARG(QPoint, assetRect.center()));
    driveDialogs.stop();
    timeout.stop();
    if (!menuOpened || !choseReimport || !choseSource || !choseTarget) {
        std::cerr << "Reimport did not complete its menu and dialogs. Menu " << menuOpened
                  << ", action " << choseReimport << ", source " << choseSource << ", review " << choseTarget << '\n';
        return false;
    }

    QEventLoop waitRevision;
    QTimer trackRevision;
    QObject::connect(&trackRevision, &QTimer::timeout, &waitRevision, [&] {
        if (contentHash() != originalHash && import->isEnabled()) waitRevision.quit();
    });
    QTimer::singleShot(8000, &waitRevision, &QEventLoop::quit);
    trackRevision.start(10);
    waitRevision.exec();
    const auto revised = contentHash();
    return refreshed == std::vector<std::string>{importedId} && placed.asset != original &&
        placed.asset->primitives.at(0).vertices.at(0).g == 0.8f &&
        !revised.empty() && revised != originalHash && catalog->currentItem() &&
        catalog->currentItem()->text(0).contains(QStringLiteral("preview"), Qt::CaseInsensitive);
}

bool commands() {
    Runtime runtime;
    QMainWindow window;
    auto* menu = window.menuBar()->addMenu(QStringLiteral("Project Commands"));
    int calls = 0;
    bool valuesMatch = false;
    bool described = false;
    auto* dock = qt::addProjectCommands(window, runtime,
        [&](const QByteArray& id, std::span<const EditorProjectCommandValue> values) {
            ++calls;
            valuesMatch = id == "apply" && values.size() == 2 && QByteArray(values[0].id) == "include"
                && !values[0].booleanValue && QByteArray(values[1].id) == "amount" && values[1].floatValue == 1.125f;
            described = id == "describe" && values.empty();
        }, menu);
    auto* picker = dock->findChild<QComboBox*>();
    auto* include = dock->findChild<QCheckBox*>();
    auto* amount = dock->findChild<QDoubleSpinBox*>();
    auto* apply = dock->findChild<QPushButton*>();
    if (!picker || picker->count() != 2 || !include || !include->isChecked() || !amount || amount->value() != 0.5
        || amount->minimum() != -1 || amount->maximum() != 2 || amount->singleStep() != 0.125 || !apply) {
        return false;
    }
    if (!menu->isEnabled() || menu->actions().size() != 2) {
        return false;
    }
    dock->hide();
    menu->actions().front()->trigger();
    if (dock->isHidden() || calls != 0) {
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
    menu->actions().back()->trigger();
    if (calls != 2 || !described) {
        return false;
    }
    dock->widget()->setEnabled(false);
    qt::reloadProjectCommands(*dock);
    if (menu->isEnabled()) {
        return false;
    }
    dock->widget()->setEnabled(true);
    runtime.enabled = false;
    qt::reloadProjectCommands(*dock);
    return dock->isHidden() && !dock->toggleViewAction()->isEnabled() && !menu->isEnabled() && menu->actions().empty();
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
    if (runtime.options.playbackSpeed != 1.5f) return false;
    const auto soundProvider = [](IEditorProjectRuntime* provider, EditorAssetPreviewSoundAction action) {
        auto& fixture = *static_cast<Runtime*>(provider);
        if (action != EditorAssetPreviewSoundAction::Query)
            fixture.previewSoundEnabled = action == EditorAssetPreviewSoundAction::Enable;
        return EditorAssetPreviewSoundInfo{.cueCount = fixture.previewHasSound ? 1u : 0u,
            .enabled = fixture.previewSoundEnabled};
    };
    panel.open(runtime, QStringLiteral("With cues"), nullptr, soundProvider);
    QCheckBox* sound = nullptr;
    for (auto* check : panel.findChildren<QCheckBox*>()) {
        if (check->text() == QStringLiteral("Preview sound")) sound = check;
    }
    if (!sound || sound->isHidden() || sound->isChecked() || runtime.previewSoundEnabled) return false;
    sound->click();
    if (!runtime.previewSoundEnabled) return false;
    panel.closePreview();
    if (runtime.previewSoundEnabled) return false;
    runtime.previewHasSound = false;
    panel.open(runtime, QStringLiteral("Silent asset"), nullptr, soundProvider);
    if (!sound->isHidden() || runtime.previewSoundEnabled) return false;
    runtime.previewHasSound = true;
    panel.open(runtime, QStringLiteral("Another effect"), nullptr, soundProvider);
    if (sound->isHidden() || !sound->isChecked() || !runtime.previewSoundEnabled) return false;
    panel.closePreview();
    return !runtime.previewSoundEnabled;
}

bool projectBrowser(const QString& fixture) {
    QTemporaryDir sandbox;
    if (!sandbox.isValid()) {
        return false;
    }
    const QDir root(sandbox.path());
    const auto local = root.filePath(QStringLiteral("Games/B Local/phlosion.project.json"));
    const auto current = root.filePath(QStringLiteral("Games/A Current/phlosion.project.json"));
    const auto recent = root.filePath(QStringLiteral("Elsewhere/Recent.phlosion.project.json"));
    const auto sample = root.filePath(QStringLiteral("Fixture.phlosion.project.json"));
    for (const auto& target : {local, current, recent, sample}) {
        if (!QDir().mkpath(QFileInfo(target).absolutePath()) || !QFile::copy(fixture, target)) {
            return false;
        }
    }
    if (!root.mkpath(QStringLiteral("Games/Broken"))) {
        return false;
    }
    QFile broken(root.filePath(QStringLiteral("Games/Broken/phlosion.project.json")));
    if (!broken.open(QIODevice::WriteOnly) || broken.write("{}") != 2) {
        return false;
    }
    broken.close();
    const auto state = root.filePath(QStringLiteral("Workspace"));
    QSettings settings(QDir(state).filePath(QStringLiteral("workspace.ini")), QSettings::IniFormat);
    const auto saveRecent = [&](const QString& key, const QString& path, int timestamp) {
        settings.beginGroup(QStringLiteral("projects/") + key);
        settings.setValue(QStringLiteral("descriptor"), path);
        settings.setValue(QStringLiteral("name"), key);
        settings.setValue(QStringLiteral("lastOpened"), timestamp);
        settings.endGroup();
    };
    saveRecent(QStringLiteral("First"), recent, 3);
    saveRecent(QStringLiteral("Second"), root.filePath(QStringLiteral("Games/B Local/../B Local/phlosion.project.json")), 2);
    saveRecent(QStringLiteral("Current"), current, 1);
    saveRecent(QStringLiteral("Missing"), root.filePath(QStringLiteral("Missing.phlosion.project.json")), 4);
    saveRecent(QStringLiteral("Sample"), sample, 5);
    settings.sync();

    QWidget parent;
    bool rowsMatch = false;
    const auto checkProjects = [&](const QStringList& expected, int select) {
        auto* dialog = parent.findChild<QDialog*>();
        auto* projects = dialog->findChild<QListWidget*>(QStringLiteral("projectPickerList"));
        QStringList paths;
        for (int index = 0; index < projects->count(); ++index) {
            paths.append(projects->item(index)->data(Qt::UserRole).toString());
        }
        const auto* buttons = dialog->findChild<QDialogButtonBox*>();
        rowsMatch = paths == expected && buttons->button(QDialogButtonBox::Open)->isEnabled() == !expected.isEmpty();
        if (rowsMatch && select >= 0) {
            projects->setCurrentRow(select);
            QKeyEvent enter(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
            QApplication::sendEvent(projects, &enter);
            if (dialog->result() == QDialog::Accepted) {
                return;
            }
        }
        dialog->reject();
    };
    const auto paths = [&](const QStringList& files) {
        QStringList canonical;
        for (const auto& file : files) {
            canonical.append(QFileInfo(file).canonicalFilePath());
        }
        return canonical;
    };
    const qt::ProjectBrowserPaths browserPaths{state, root.filePath(QStringLiteral("Games")), sample};
    QTimer::singleShot(0, &parent, [&] { checkProjects(paths({recent, local, current}), 1); });
    if (qt::chooseProject(&parent, browserPaths) != QFileInfo(local).canonicalFilePath() || !rowsMatch) {
        return false;
    }
    QTimer::singleShot(0, &parent, [&] { checkProjects(paths({recent, local}), -1); });
    if (!qt::chooseProject(&parent, browserPaths, current).isEmpty() || !rowsMatch) {
        return false;
    }
    const qt::ProjectBrowserPaths sampleOnly{root.filePath(QStringLiteral("Empty workspace")), {}, sample};
    QTimer::singleShot(0, &parent, [&] { checkProjects(paths({sample}), 0); });
    if (qt::chooseProject(&parent, sampleOnly) != QFileInfo(sample).canonicalFilePath() || !rowsMatch) {
        return false;
    }
    QTimer::singleShot(0, &parent, [&] { checkProjects({}, -1); });
    if (!qt::chooseProject(&parent, sampleOnly, current).isEmpty() || !rowsMatch) {
        return false;
    }
#ifdef __linux__
    const auto caseVariant = root.filePath(QStringLiteral("Games/b local/phlosion.project.json"));
    if (!QDir().mkpath(QFileInfo(caseVariant).absolutePath()) || !QFile::copy(fixture, caseVariant)) {
        return false;
    }
    QTimer::singleShot(0, &parent, [&] { checkProjects(paths({recent, local, caseVariant}), -1); });
    return qt::chooseProject(&parent, browserPaths, current).isEmpty() && rowsMatch;
#else
    return true;
#endif
}

bool projectSetup() {
    QTemporaryDir sandbox;
    if (!sandbox.isValid()) {
        return false;
    }
    const QDir project(sandbox.filePath(QStringLiteral("Project's tools with spaces")));
    const auto descriptor = project.filePath(QStringLiteral("phlosion.project.json"));
    const qt::ProjectBrowserPaths paths{sandbox.filePath(QStringLiteral("Workspace profile")), sandbox.path(), {}};
    QWidget parent;
    if (!project.mkpath(QStringLiteral("tools")) ||
        qt::launchProjectSetup(&parent, descriptor, paths) != qt::ProjectSetupResult::Unavailable) {
        return false;
    }
    QFile projectFile(descriptor);
    if (!projectFile.open(QIODevice::WriteOnly) || projectFile.write("{}") != 2) {
        return false;
    }
    projectFile.close();
    QString setupError;
    QString setupDetails;
    QTimer inspect;
    QObject::connect(&inspect, &QTimer::timeout, &parent, [&] {
        if (auto* error = parent.findChild<QMessageBox*>()) {
            setupError = error->informativeText();
            setupDetails = error->detailedText();
            error->accept();
        }
    });
    const auto runSetup = [&] {
        setupError.clear();
        setupDetails.clear();
        inspect.start(10);
        const auto result = qt::launchProjectSetup(&parent, descriptor, paths);
        inspect.stop();
        return result;
    };
    const auto reportedScriptFailure = [&] {
        return setupError.contains(QStringLiteral("code 7")) && setupDetails.contains(QStringLiteral("Fixture setup failed"));
    };
    const auto writeLauncher = [&](const QByteArray& body) {
        QFile script(project.filePath(QStringLiteral("tools/Launch-QtEditor.ps1")));
        const QByteArray parameters = "param([string]$EditorExecutable, [string]$Configuration, "
                                      "[string]$StateDirectory, [string]$ProjectsDirectory)\r\n";
        return script.open(QIODevice::WriteOnly | QIODevice::Truncate) &&
            script.write(parameters) == parameters.size() && script.write(body) == body.size();
    };
#if defined(__linux__)
    if (!writeLauncher("exit 7\n") ||
        qt::launchProjectSetup(&parent, descriptor, paths) != qt::ProjectSetupResult::Unavailable) {
        return false;
    }
    const auto shellPath = project.filePath(QStringLiteral("tools/Launch-QtEditor.sh"));
    const auto writeShell = [&](const QByteArray& body) {
        QFile script(shellPath);
        const QByteArray shebang = "#!/bin/sh\n";
        return script.open(QIODevice::WriteOnly | QIODevice::Truncate) &&
            script.write(shebang) == shebang.size() && script.write(body) == body.size() &&
            script.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
    };
    const auto alternate = project.filePath(QStringLiteral("review.phlosion.project.json"));
    if (!writeShell("printf '%s\\n' \"$PWD\" \"$@\" > setup-result.txt\n") ||
        !QFile::copy(descriptor, alternate) ||
        qt::launchProjectSetup(&parent, alternate, paths) != qt::ProjectSetupResult::Unavailable ||
        runSetup() != qt::ProjectSetupResult::Launched) {
        return false;
    }
    QFile report(project.filePath(QStringLiteral("setup-result.txt")));
    const QStringList expected{
        QFileInfo(project.path()).canonicalFilePath(),
        QStringLiteral("--editor-executable"), QCoreApplication::applicationFilePath(),
        QStringLiteral("--configuration"), QStringLiteral(PHLOSION_EDITOR_BUILD_CONFIGURATION),
        QStringLiteral("--state-directory"), paths.stateDirectory,
        QStringLiteral("--projects-directory"), paths.projectsDirectory, {}
    };
    if (!report.open(QIODevice::ReadOnly) || QString::fromUtf8(report.readAll()).split(u'\n') != expected ||
        !writeShell("printf 'Fixture setup failed\\n' >&2\nexit 7\n")) {
        return false;
    }
    return runSetup() == qt::ProjectSetupResult::Failed && reportedScriptFailure();
#elif !defined(_WIN32)
    return writeLauncher("exit 7\n") &&
        qt::launchProjectSetup(&parent, descriptor, paths) == qt::ProjectSetupResult::Unavailable;
#else
    const auto legacyPath = project.filePath(QStringLiteral("tools/launch_editor.ps1"));
    const auto writeLegacyLauncher = [&](const QByteArray& body) {
        QFile script(legacyPath);
        return script.open(QIODevice::WriteOnly | QIODevice::Truncate) && script.write(body) == body.size();
    };
    if (qt::launchProjectSetup(&parent, descriptor, paths) != qt::ProjectSetupResult::Unavailable ||
        !writeLegacyLauncher(R"(
        param([switch]$Detached)
        if (!$Detached -or $env:PHLOSION_LEGACY_PROJECT_LAUNCHER) { throw 'Legacy handoff mismatch' }
        [IO.File]::WriteAllText((Join-Path (Get-Location).Path 'legacy-result.txt'), 'detached')
)")) {
        return false;
    }
    if (!writeLauncher(R"(
        $result = @{
            editor=$EditorExecutable; config=$Configuration
            state=$StateDirectory; projects=$ProjectsDirectory; directory=(Get-Location).Path
        }
        [IO.File]::WriteAllText((Join-Path (Get-Location).Path 'setup-result.json'), ($result | ConvertTo-Json))
)")) {
        return false;
    }
    QFile report(project.filePath(QStringLiteral("setup-result.json")));
    const auto legacyResult = project.filePath(QStringLiteral("legacy-result.txt"));
    const auto initial = runSetup();
    const auto blockedByPolicy = [&] {
        const bool securityError = setupDetails.contains(QStringLiteral("PSSecurityException")) ||
            setupDetails.contains(QStringLiteral("SecurityError"));
        return securityError && setupDetails.contains(QStringLiteral("UnauthorizedAccess"));
    };
    if (initial == qt::ProjectSetupResult::Failed && blockedByPolicy()) {
        // Restricted and signed-script policies can block unsigned fixture scripts.
        // Both launchers must report the policy error and leave the project closed.
        if (report.exists() || QFileInfo::exists(legacyResult) ||
            !QFile::remove(project.filePath(QStringLiteral("tools/Launch-QtEditor.ps1")))) return false;
        const bool rejected = runSetup() == qt::ProjectSetupResult::Failed && blockedByPolicy() &&
            !QFileInfo::exists(legacyResult);
        if (rejected) std::cout << "Qt reported the Windows script policy for both project launchers.\n";
        return rejected;
    }
    if (initial != qt::ProjectSetupResult::Launched || !report.open(QIODevice::ReadOnly)) {
        std::cerr << setupError.toStdString() << '\n' << setupDetails.toStdString() << '\n';
        return false;
    }
    const auto values = QJsonDocument::fromJson(report.readAll()).object();
    if (values.value(QStringLiteral("editor")).toString() != QCoreApplication::applicationFilePath() ||
        values.value(QStringLiteral("config")).toString() != QStringLiteral(PHLOSION_EDITOR_BUILD_CONFIGURATION) ||
        values.value(QStringLiteral("state")).toString() != paths.stateDirectory ||
        values.value(QStringLiteral("projects")).toString() != paths.projectsDirectory ||
        QDir::fromNativeSeparators(values.value(QStringLiteral("directory")).toString()) != project.path() ||
        QFileInfo::exists(legacyResult)) {
        return false;
    }
    if (!writeLauncher("Write-Output 'Fixture setup failed'\r\nexit 7\r\n")) {
        return false;
    }
    if (runSetup() != qt::ProjectSetupResult::Failed || !reportedScriptFailure() ||
        QFileInfo::exists(legacyResult) || !QFile::remove(project.filePath(QStringLiteral("tools/Launch-QtEditor.ps1"))) ||
        runSetup() != qt::ProjectSetupResult::Launched) {
        return false;
    }
    QFile legacy(legacyResult);
    if (!legacy.open(QIODevice::ReadOnly) || legacy.readAll() != "detached") {
        return false;
    }
    legacy.close();
    if (!QFile::remove(legacyResult) || !writeLegacyLauncher(R"(
        [IO.File]::WriteAllText((Join-Path (Get-Location).Path 'legacy-result.txt'), 'plain')
)") || runSetup() != qt::ProjectSetupResult::Launched ||
        !legacy.open(QIODevice::ReadOnly) || legacy.readAll() != "plain") {
        return false;
    }
    if (!writeLegacyLauncher("Write-Output 'Fixture setup failed'\r\nexit 7\r\n")) {
        return false;
    }
    return runSetup() == qt::ProjectSetupResult::Failed && reportedScriptFailure();
#endif
}

bool cookAndPlay(const QString& descriptor, const QString& fixture) {
    qt::ProjectWindow window(descriptor, QStringLiteral("Fixture"), {}, false);
    auto* view = window.menuBar()->addMenu(QStringLiteral("View"));
    const qt::CookAndPlayPrograms programs{fixture, fixture, true, true};
    int standaloneStarts = 0;
    const auto play = qt::addProjectPlayControls(window, *view, programs, {}, {},
        QFileInfo(descriptor).filesystemFilePath(), QStringLiteral("vulkan"), "fixture/scene",
        [&] { ++standaloneStarts; });
    play.selectScene("fixture/alternate");
    QAction* cook = nullptr;
    QAction* stop = nullptr;
    for (auto* action : window.findChildren<QAction*>()) {
        if (action->text() == QStringLiteral("Cook && Play")) {
            cook = action;
        } else if (action->text() == QStringLiteral("Stop")) {
            stop = action;
        }
    }
    auto* output = window.findChild<QPlainTextEdit*>();
    if (!cook || !cook->isEnabled() || !stop || !output) {
        return false;
    }

    QEventLoop wait;
    QTimer poll;
    QObject::connect(&poll, &QTimer::timeout, &wait, [&] {
        if (!play.busy()) {
            wait.quit();
        }
    });
    QTimer::singleShot(8000, &wait, &QEventLoop::quit);
    cook->trigger();
    poll.start(20);
    wait.exec();
    const auto log = output->toPlainText();
    if (play.busy() || !cook->isEnabled() || standaloneStarts != 1 ||
        !log.contains(QStringLiteral("Cooked --scene=fixture/alternate")) ||
        !log.contains(QStringLiteral("Playing --api=vulkan --scene=fixture/alternate"))) {
        return false;
    }

    QTemporaryDir destination;
    if (!destination.isValid()) {
        return false;
    }
    const auto prefix = destination.filePath(QStringLiteral("capture result"));
    const auto png = prefix + QStringLiteral(".png");
    const auto json = prefix + QStringLiteral(".json");
    const auto manifestPath = prefix + QStringLiteral(".cook.json");
    const auto resultOf = [](const auto& start) {
        std::optional<bool> result;
        QEventLoop completed;
        QTimer::singleShot(8000, &completed, &QEventLoop::quit);
        start([&](bool success) {
            result = success;
            completed.quit();
        });
        if (!result) completed.exec();
        return result;
    };
    const auto capture = [&](const QByteArray& behavior = {}, const QByteArray& collision = {}) {
        qputenv("PHLOSION_PLAY_TEST_CAPTURE", behavior);
        if (!collision.isEmpty()) qputenv("PHLOSION_PLAY_TEST_COLLISION", collision);
        const auto result = resultOf([&](qt::PlayLaunchResult done) {
            play.captureCooked({prefix, QSize(128, 72), std::nullopt, true}, std::move(done));
        });
        qunsetenv("PHLOSION_PLAY_TEST_CAPTURE");
        qunsetenv("PHLOSION_PLAY_TEST_COLLISION");
        return result;
    };
    const auto cleaned = [&] {
        return QDir(destination.path()).entryList({QStringLiteral(".phlosion-capture-*")}, QDir::Dirs | QDir::Hidden).isEmpty();
    };
    if (capture("partial") != false || QFile::exists(png) || QFile::exists(json) || QFile::exists(manifestPath) || !cleaned()) {
        return false;
    }
    if (capture({}, json.toLocal8Bit()) != false || QFile::exists(png) || QFile::exists(manifestPath) || !cleaned()) {
        return false;
    }
    QFile existing(json);
    if (!existing.open(QIODevice::ReadOnly) || existing.readAll().trimmed() != "existing report") {
        return false;
    }
    existing.close();
    QFile manifest(manifestPath);
    if (!existing.remove() || capture() != true || !QFile::exists(png) || !QFile::exists(json) ||
        !manifest.open(QIODevice::ReadOnly) || !cleaned() || standaloneStarts != 1) {
        return false;
    }
    const auto manifestBytes = manifest.readAll();
    const auto inventory = QJsonDocument::fromJson(manifestBytes).object();
    const auto files = inventory.value(QStringLiteral("files")).toArray();
    if (files.size() != 1) {
        return false;
    }
    const auto first = files.first().toObject();
    if (inventory.value(QStringLiteral("schema")).toString() != QStringLiteral("phlosion-cook-manifest-v1") ||
        inventory.value(QStringLiteral("scene_id")).toString() != QStringLiteral("fixture/alternate") ||
        first.value(QStringLiteral("path")).toString() != QStringLiteral("scene.txt") ||
        first.value(QStringLiteral("bytes")).toInt() <= 0 || first.value(QStringLiteral("sha256")).toString().size() != 64) {
        return false;
    }

    const auto package = destination.filePath(QStringLiteral("exported scene"));
    const auto exportPackage = [&] {
        return resultOf([&](qt::PlayLaunchResult done) { play.exportCooked(package, std::move(done)); });
    };
    qputenv("PHLOSION_PLAY_TEST_CAPTURE", "cook-failed");
    const auto failedCook = exportPackage();
    qunsetenv("PHLOSION_PLAY_TEST_CAPTURE");
    if (failedCook != false || QFileInfo::exists(package)) {
        return false;
    }
    qputenv("PHLOSION_PLAY_TEST_EXPORT_COLLISION", package.toLocal8Bit());
    const auto collision = exportPackage();
    qunsetenv("PHLOSION_PLAY_TEST_EXPORT_COLLISION");
    const QDir existingFolder(package);
    if (collision != false || !existingFolder.exists() || !existingFolder.isEmpty() || !QDir().rmdir(package)) {
        return false;
    }
    const auto exported = resultOf([&](qt::PlayLaunchResult done) {
        play.exportCooked(package, std::move(done));
        play.selectScene("fixture/scene");
    });
    if (exported != true || exportPackage() != false || standaloneStarts != 1 ||
        !QDir(destination.path()).entryList({QStringLiteral(".phlosion-cook-*")}, QDir::Dirs | QDir::Hidden).isEmpty()) {
        return false;
    }
    QFile exportedInventory(existingFolder.filePath(QStringLiteral("phlosion-cook.json")));
    if (!exportedInventory.open(QIODevice::ReadOnly) || exportedInventory.readAll() != manifestBytes) {
        return false;
    }
    const auto verifyPackage = [&] {
        return resultOf([&](qt::PlayLaunchResult done) { play.verifyCooked(package, std::move(done)); });
    };
    const auto cancelled = resultOf([&](qt::PlayLaunchResult done) {
        play.verifyCooked(package, std::move(done));
        stop->trigger();
    });
    if (cancelled != false || play.busy() || !cook->isEnabled()) {
        return false;
    }
    if (verifyPackage() != true || !output->toPlainText().contains(QStringLiteral("Cooked files match the manifest."))) {
        return false;
    }
    QFile sceneData(existingFolder.filePath(QStringLiteral("scene.txt")));
    if (!sceneData.open(QIODevice::Append) || sceneData.write("changed") != 7) {
        return false;
    }
    sceneData.close();
    QFile extra(existingFolder.filePath(QStringLiteral("extra.txt")));
    if (!extra.open(QIODevice::WriteOnly)) {
        return false;
    }
    extra.close();
    if (verifyPackage() != false || !output->toPlainText().contains(QStringLiteral("Changed files (1)\n  scene.txt")) ||
        !output->toPlainText().contains(QStringLiteral("Unexpected files (1)\n  extra.txt"))) {
        return false;
    }
    return sceneData.remove() && extra.remove() && verifyPackage() == false &&
        output->toPlainText().contains(QStringLiteral("Missing files (1)\n  scene.txt")) && standaloneStarts == 1;
}

bool reviewExport(const QString& descriptor, const QString& fixture) {
    constexpr auto config = R"({"review_export":{"program_environment":"PHLOSION_TEST_REVIEW_PROGRAM",
        "arguments":["--review-fixture"],"folder_name":"review with spaces","entrypoint":"Launch review.cmd",
        "linux_entrypoint":"Launch review.sh"}})";
    if (qt::readReviewExportProgram(config)) {
        return false;
    }
    qputenv("PHLOSION_TEST_REVIEW_PROGRAM", QFile::encodeName(fixture));
    const auto program = qt::readReviewExportProgram(config);
    qunsetenv("PHLOSION_TEST_REVIEW_PROGRAM");

#ifdef __linux__
    const auto platformEntrypoint = QStringLiteral("Launch review.sh");
#else
    const auto platformEntrypoint = QStringLiteral("Launch review.cmd");
#endif
    QTemporaryDir root;
    if (!root.isValid() || !program || program->entrypoint != platformEntrypoint) {
        return false;
    }
    const bool skipNative = QCoreApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
    QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    const auto restoreDialogs = qScopeGuard([&] { QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs, skipNative); });
    const qt::ProjectBrowserPaths paths{root.path(), {}, {}};
    qt::ProjectWindow window(descriptor, QStringLiteral("Fixture"), paths, true);
    window.recordProjectOpened();
    auto* view = window.menuBar()->addMenu(QStringLiteral("View"));
    int standaloneStarts = 0;
    const auto controls = qt::addProjectPlayControls(window, *view, {}, program, {},
        QFileInfo(descriptor).filesystemFilePath(), QStringLiteral("vulkan"), "fixture/scene",
        [&] { ++standaloneStarts; });
    const auto actions = controls.profilesMenu->actions();
    if (actions.size() != 3 || actions[0]->text() != QStringLiteral("Export Review Build…")) {
        return false;
    }
    controls.selectScene("fixture/alternate");
    if (actions[0]->isEnabled() || actions[1]->isEnabled() || actions[2]->isEnabled()) {
        return false;
    }
    controls.selectScene("fixture/scene");
    const auto package = root.filePath(QStringLiteral("review with spaces"));
    const auto launch = QDir(package).filePath(platformEntrypoint);
    const auto record = root.filePath(QStringLiteral("staging.txt"));
    const auto pollExport = [&](const QByteArray& behavior, bool collide = false) {
        bool folderSelected = false;
        qputenv("PHLOSION_PLAY_TEST_REVIEW", behavior);
        if (collide) {
            qputenv("PHLOSION_PLAY_TEST_EXPORT_COLLISION", QFile::encodeName(package));
        }
        qputenv("PHLOSION_PLAY_TEST_STAGE_RECORD", QFile::encodeName(record));
        QTimer::singleShot(0, &window, [&] {
            if (auto* picker = window.findChild<QFileDialog*>()) {
                picker->selectFile(package);
                folderSelected = QMetaObject::invokeMethod(picker, "accept");
            }
        });
        actions[0]->trigger();
        QEventLoop wait;
        QTimer poll;
        bool canceled = false;
        QObject::connect(&poll, &QTimer::timeout, &wait, [&] {
            if (behavior == "block" && QFile::exists(record) && actions[1]->isEnabled()) {
                actions[1]->trigger();
                canceled = true;
            }
            if (!controls.busy()) {
                wait.quit();
            }
        });
        if (controls.busy()) {
            poll.start(20);
            QTimer::singleShot(8000, &wait, &QEventLoop::quit);
            wait.exec();
        }
        qunsetenv("PHLOSION_PLAY_TEST_REVIEW");
        qunsetenv("PHLOSION_PLAY_TEST_EXPORT_COLLISION");
        qunsetenv("PHLOSION_PLAY_TEST_STAGE_RECORD");
        return folderSelected && (behavior != "block" || canceled) && !controls.busy() &&
            QDir(root.path()).entryList({QStringLiteral(".phlosion-review-*")}, QDir::Dirs | QDir::Hidden).isEmpty();
    };
    for (const auto& behavior : {QByteArray("fail"), QByteArray("missing"), QByteArray("block")}) {
        if (!pollExport(behavior) || QFileInfo::exists(package) || actions[2]->isEnabled()) {
            return false;
        }
    }
    const auto sentinel = QDir(package).filePath(QStringLiteral("sentinel.txt"));
    if (!pollExport({}, true) || !QFile::exists(sentinel) || QFile::exists(launch) ||
        !QFile::remove(sentinel) || !QDir().rmdir(package)) {
        return false;
    }
    if (!pollExport({}) || !QFile::exists(launch) || !actions[2]->isEnabled() || standaloneStarts != 0) {
        return false;
    }
    qt::ProjectWindow reopened(descriptor, QStringLiteral("Fixture"), paths, true);
    qt::ProjectWindow other(root.filePath(QStringLiteral("other.project.json")), QStringLiteral("Other"), paths, true);
    qt::ProjectWindow bounded(descriptor, QStringLiteral("Fixture"), paths, false);
    if (reopened.lastReviewFolder() != package || !other.lastReviewFolder().isEmpty() || !bounded.lastReviewFolder().isEmpty()) {
        return false;
    }
    auto* reopenedView = reopened.menuBar()->addMenu(QStringLiteral("View"));
    const auto restored = qt::addProjectPlayControls(reopened, *reopenedView, {}, program, {},
        QFileInfo(descriptor).filesystemFilePath(), QStringLiteral("vulkan"), "fixture/scene", [] {});
    const auto restoredActions = restored.profilesMenu->actions();
    if (!restoredActions[2]->isEnabled()) {
        return false;
    }
    bool suggestedNewFolder = false;
    QTimer::singleShot(0, &reopened, [&] {
        if (auto* picker = reopened.findChild<QFileDialog*>()) {
            suggestedNewFolder = picker->selectedFiles().value(0) == package + QStringLiteral(" (2)");
            picker->reject();
        }
    });
    restoredActions[0]->trigger();
    if (!QFile::remove(launch)) {
        return false;
    }
    restored.selectScene("fixture/scene");
    return suggestedNewFolder && !restoredActions[2]->isEnabled();
}

#ifdef __linux__
bool cookedLinks() {
    QTemporaryDir sandbox;
    const QDir package(sandbox.filePath(QStringLiteral("cooked scene")));
    QDir parent(sandbox.path());
    if (!sandbox.isValid() || !package.mkpath(QStringLiteral("models"))) {
        return false;
    }
    QFile model(package.filePath(QStringLiteral("models/prop.phlo")));
    if (!model.open(QIODevice::WriteOnly) || model.write("prop") != 4) {
        return false;
    }
    model.close();
    const auto link = package.filePath(QStringLiteral("current.phlo"));
    const auto receipt = QStringLiteral("phlosion-cook.json");
    const auto makeLink = [&](const std::filesystem::path& target, const QString& location) {
        std::error_code error;
        std::filesystem::create_symlink(target, QFileInfo(location).filesystemFilePath(), error);
        return !error;
    };
    if (!makeLink("models/prop.phlo", link) ||
        !qt::writeCookManifest(package.path(), "fixture/scene", package.filePath(receipt), {}).isEmpty()) {
        return false;
    }
    const auto moved = QStringLiteral("relocated scene");
    if (!parent.rename(QStringLiteral("cooked scene"), moved)) {
        return false;
    }
    const QDir relocated(parent.filePath(moved));
    const auto movedLink = relocated.filePath(QStringLiteral("current.phlo"));
    const auto output = parent.filePath(QStringLiteral("failed-receipt.json"));
    if (!qt::verifyCookManifest(relocated.path()).matches || !QFile::remove(movedLink)) {
        return false;
    }
    QFile outside(parent.filePath(QStringLiteral("outside.phlo")));
    if (!outside.open(QIODevice::WriteOnly)) {
        return false;
    }
    outside.close();
    const auto rejects = [&](const std::filesystem::path& target, const QString& problem) {
        if (!makeLink(target, movedLink)) {
            return false;
        }
        const auto written = qt::writeCookManifest(relocated.path(), "fixture/scene", output, {});
        const auto verification = qt::verifyCookManifest(relocated.path());
        return written.contains(problem) && !verification.matches && verification.report.contains(problem) &&
            !QFileInfo::exists(output) && QFile::remove(movedLink);
    };
    return rejects(QFileInfo(outside.fileName()).filesystemFilePath(), QStringLiteral("relative target")) &&
        rejects("../outside.phlo", QStringLiteral("outside the package")) &&
        rejects("models/absent.phlo", QStringLiteral("Could not resolve cooked link"));
}
#endif

bool rendererPreferences(const QString& fixture) {
    QTemporaryDir sandbox;
    if (!sandbox.isValid()) {
        return false;
    }
    const auto first = sandbox.filePath(QStringLiteral("First.phlosion.project.json"));
    const auto second = sandbox.filePath(QStringLiteral("Second.phlosion.project.json"));
    const auto state = sandbox.filePath(QStringLiteral("Workspace"));
    if (!QFile::copy(fixture, first) || !QFile::copy(fixture, second)) {
        return false;
    }
    const qt::ProjectBrowserPaths paths{state, {}, {}};
    qt::ProjectWindow window(first, QStringLiteral("First"), paths, true);
    qt::ProjectWindow bounded(first, QStringLiteral("First"), paths, false);
    return qt::savedRendererPreference(first, state) == QStringLiteral("auto") &&
        window.saveRendererPreference(QStringLiteral("vulkan")) &&
        !bounded.saveRendererPreference(QStringLiteral("d3d12")) &&
        qt::savedRendererPreference(first, state) == QStringLiteral("vulkan") &&
        qt::savedRendererPreference(second, state) == QStringLiteral("auto");
}

bool workspaceNavigation(const QString& fixture) {
    QTemporaryDir state;
    if (!state.isValid()) {
        return false;
    }
    const qt::ProjectBrowserPaths paths{state.path(), {}, {}};
    const auto addOutliner = [](qt::ProjectWindow& workspace) {
        workspace.setAttribute(Qt::WA_DontShowOnScreen);
        auto* dock = new QDockWidget(QStringLiteral("Outliner"), &workspace);
        dock->setObjectName(QStringLiteral("HierarchyDock"));
        dock->setWidget(new QWidget(dock));
        workspace.addDockWidget(Qt::RightDockWidgetArea, dock);
        dock->show();
        return dock;
    };
    qt::ProjectWindow first(fixture, QStringLiteral("Fixture"), paths, true);
    auto* hierarchy = addOutliner(first);
    auto* view = first.menuBar()->addMenu(QStringLiteral("View"));
    auto& resetLayout = first.addResetDockLayoutAction(*view);
    first.show();
    first.recordScenePresented(QStringLiteral("fixture/dead"));
    if (!qt::savedStartupScene(fixture, paths.stateDirectory).isEmpty()) {
        return false;
    }
    first.recordProjectOpened();
    first.recordScenePresented(QStringLiteral("fixture/alternate"));
    const engine::editor::EditorSceneCameraPose camera{.position = {2.0f, 4.0f, 6.0f}, .target = {1.0f, -2.0f, 3.0f}};
    first.saveSceneCamera(QStringLiteral("fixture/scene"), camera);
    first.addDockWidget(Qt::LeftDockWidgetArea, hierarchy);
    hierarchy->hide();
    resetLayout.trigger();
    if (first.dockWidgetArea(hierarchy) != Qt::RightDockWidgetArea || hierarchy->isHidden()) {
        return false;
    }

    first.addDockWidget(Qt::LeftDockWidgetArea, hierarchy);
    bool closed = false;
    first.setBeforeClose([&] { closed = true; });
    auto* closeProject = first.findChild<QAction*>(QStringLiteral("CloseProjectAction"));
    if (!closeProject) {
        return false;
    }
    closeProject->trigger();
    if (!closed || first.isVisible() || !first.returnsToProjectBrowser()) {
        return false;
    }

    qt::ProjectWindow reopened(fixture, QStringLiteral("Fixture"), paths, true);
    auto* reopenedHierarchy = addOutliner(reopened);
    auto* reopenedView = reopened.menuBar()->addMenu(QStringLiteral("View"));
    auto& reopenedReset = reopened.addResetDockLayoutAction(*reopenedView);
    reopened.restoreWorkspace();
    if (reopened.dockWidgetArea(reopenedHierarchy) != Qt::LeftDockWidgetArea) {
        return false;
    }
    reopenedReset.trigger();
    const auto restored = reopened.sceneCamera(QStringLiteral("fixture/scene"));
    qt::ProjectWindow bounded(fixture, QStringLiteral("Fixture"), paths, false);
    bounded.recordProjectOpened();
    bounded.recordScenePresented(QStringLiteral("fixture/scene"));
    return reopened.dockWidgetArea(reopenedHierarchy) == Qt::RightDockWidgetArea &&
        !reopened.returnsToProjectBrowser() && restored && restored->position == camera.position &&
        restored->target == camera.target && !reopened.sceneCamera(QStringLiteral("fixture/Scene")) &&
        qt::savedStartupScene(fixture, paths.stateDirectory) == QStringLiteral("fixture/alternate") &&
        qt::savedStartupScene(QDir(state.path()).filePath(QStringLiteral("unrelated.project.json")),
            paths.stateDirectory).isEmpty() &&
        !bounded.sceneCamera(QStringLiteral("fixture/scene"));
}

bool workspaceFocusShortcuts(const QString& fixture) {
    qt::ProjectWindow window(fixture, QStringLiteral("Fixture"), {}, false);
    window.setAttribute(Qt::WA_DontShowOnScreen);
    auto* viewport = new QLineEdit(&window);
    window.setCentralWidget(viewport);
    auto* panel = new QDockWidget(QStringLiteral("Assets"), &window);
    auto* search = new QLineEdit(panel);
    panel->setWidget(search);
    window.addDockWidget(Qt::BottomDockWidgetArea, panel);
    auto* focus = window.menuBar()->addMenu(QStringLiteral("Focus"));
    auto& returnToViewport = window.addFocusAction(*focus, QStringLiteral("Viewport"),
        QKeySequence(QStringLiteral("Ctrl+Shift+F6")), *viewport);
    window.addFocusAction(*focus, QStringLiteral("Assets"),
        QKeySequence(QStringLiteral("Ctrl+Shift+F9")), *search, panel);

    window.show();
    window.activateWindow();
    panel->hide();
    viewport->setFocus();
    QApplication::processEvents();
    const Qt::KeyboardModifiers modifiers = Qt::ControlModifier | Qt::ShiftModifier;
    const QKeyEvent gameKey(QEvent::KeyPress, Qt::Key_F9, Qt::NoModifier);
    const QKeyEvent focusKey(QEvent::KeyPress, Qt::Key_F9, modifiers);
    const QKeyEvent repeatedKey(QEvent::KeyPress, Qt::Key_F9, modifiers, {}, true);
    if (window.triggerWorkspaceShortcut(gameKey) || !window.triggerWorkspaceShortcut(repeatedKey) || !panel->isHidden()
        || !window.triggerWorkspaceShortcut(focusKey) || panel->isHidden() || window.focusWidget() != search) {
        return false;
    }
    returnToViewport.trigger();
    return window.focusWidget() == viewport;
}

bool workspaceCommandPalette(const QString& fixture) {
    qt::ProjectWindow window(fixture, QStringLiteral("Fixture"), {}, false);
    auto* tools = window.menuBar()->addMenu(QStringLiteral("&Tools"));
    auto* frameViewport = tools->addAction(QStringLiteral("&Frame Viewport"));
    auto* frameSelection = tools->addAction(QStringLiteral("Frame && Select"));
    tools->addAction(QStringLiteral("Frame Disabled"))->setEnabled(false);
    tools->addAction(QStringLiteral("Frame Hidden"))->setVisible(false);
    auto* view = window.menuBar()->addMenu(QStringLiteral("View"));
    window.addCommandPaletteAction(*view);
    int invoked = 0;
    QObject::connect(frameViewport, &QAction::triggered, &window, [&] { invoked = 1; });
    QObject::connect(frameSelection, &QAction::triggered, &window, [&] { invoked = 2; });
    bool filtered = false;
    QTimer::singleShot(0, &window, [&] {
        auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if (!dialog) {
            return;
        }
        auto* search = dialog->findChild<QLineEdit*>();
        auto* results = dialog->findChild<QListWidget*>();
        if (!search || !results) {
            dialog->reject();
            return;
        }
        search->setText(QStringLiteral("tools frame"));
        if (results->count() != 2 || results->currentRow() != 0) {
            dialog->reject();
            return;
        }
        QKeyEvent down(QEvent::KeyPress, Qt::Key_Down, Qt::NoModifier);
        QApplication::sendEvent(search, &down);
        filtered = results->currentItem()->text() == QStringLiteral("Tools › Frame & Select");
        QKeyEvent accept(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
        QApplication::sendEvent(search, &accept);
    });
    QTimer::singleShot(2000, &window, [&] {
        if (auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget())) {
            dialog->reject();
        }
    });
    const QKeyEvent gameKey(QEvent::KeyPress, Qt::Key_P, Qt::NoModifier);
    const QKeyEvent paletteKey(QEvent::KeyPress, Qt::Key_P, Qt::ControlModifier | Qt::ShiftModifier);
    return !window.triggerWorkspaceShortcut(gameKey) && window.triggerWorkspaceShortcut(paletteKey) && filtered && invoked == 2;
}

bool sceneSourceMonitor() {
    QTemporaryDir folder;
    if (!folder.isValid()) {
        return false;
    }
    const auto path = folder.filePath(QStringLiteral("authored scene.json"));
    const auto source = QFileInfo(path).filesystemFilePath();
    const auto write = [&](const QByteArray& bytes) {
        QSaveFile file(path);
        return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size() && file.commit();
    };
    bool changed = false;
    int notifications = 0;
    qt::SceneSourceMonitor monitor([&](bool externalChange) { changed = externalChange; ++notifications; });
    const auto awaitNotice = [&](bool expected) {
        QEventLoop wait;
        QTimer poll;
        QObject::connect(&poll, &QTimer::timeout, &wait, [&] {
            if (changed == expected) wait.quit();
        });
        QTimer::singleShot(3000, &wait, &QEventLoop::quit);
        poll.start(10);
        wait.exec();
        return changed == expected;
    };
    if (!write("loaded")) {
        return false;
    }
    const auto originallyLoaded = qt::snapshotSceneSource(source);
    if (!write("external while opening")) {
        return false;
    }
    monitor.sceneLoaded(originallyLoaded);
    if (!changed || notifications != 1) {
        return false;
    }
    monitor.sceneLoaded(qt::snapshotSceneSource(source));
    if (changed || !write("editor save")) {
        return false;
    }
    monitor.sceneSaved();
    QEventLoop localSave;
    QTimer::singleShot(250, &localSave, &QEventLoop::quit);
    localSave.exec();
    if (changed || notifications != 2 || !write("external after save") || !awaitNotice(true)) {
        return false;
    }
    monitor.sceneLoaded(qt::snapshotSceneSource(source));
    if (!QFile::remove(path) || !awaitNotice(true) || !write("external after save") || !awaitNotice(false)) {
        return false;
    }
    if (!write("external after replacement") || !awaitNotice(true)) {
        return false;
    }
    monitor.sceneLoaded({});
    if (changed) {
        return false;
    }
    const auto pending = folder.filePath(QStringLiteral("new source/scene.json"));
    monitor.sceneLoaded(qt::snapshotSceneSource(QFileInfo(pending).filesystemFilePath()));
    QSaveFile destination(pending);
    return QDir().mkpath(QFileInfo(pending).absolutePath()) && destination.open(QIODevice::WriteOnly) &&
        destination.write("{}") == 2 && destination.commit() && awaitNotice(true);
}

bool sceneCameraBookmarks(const QString& fixture) {
    QTemporaryDir state;
    if (!state.isValid()) {
        return false;
    }
    const qt::ProjectBrowserPaths paths{state.path(), {}, {}};
    const auto scene = QStringLiteral("fixture/scene");
    const auto alternate = QStringLiteral("fixture/alternate");
    const auto north = QStringLiteral("North / A&B");
    const EditorSceneCameraPose first{.position = {2.0f, 4.0f, 6.0f}, .target = {1.0f, -2.0f, 3.0f}};
    const EditorSceneCameraPose second{.position = {3.0f, 5.0f, 7.0f}, .target = {2.0f, 0.0f, 1.0f}};
    const EditorSceneCameraPose invalid{.position = {1.0f, 2.0f, 3.0f}, .target = {1.0f, 2.0f, 3.0f}};
    qt::ProjectWindow writer(fixture, QStringLiteral("Fixture"), paths, true);
    if (writer.saveSceneCameraBookmark(scene, north, first)) {
        return false;
    }
    writer.recordProjectOpened();
    writer.saveSceneCamera(scene, first);
    if (writer.saveSceneCameraBookmark(scene, QStringLiteral("   "), first) ||
        writer.saveSceneCameraBookmark(scene, north, invalid) ||
        !writer.saveSceneCameraBookmark(scene, QStringLiteral("  North / A&B "), first) ||
        !writer.saveSceneCameraBookmark(scene, north.toLower(), second) ||
        !writer.saveSceneCameraBookmark(alternate, north, first)) {
        return false;
    }
    qt::ProjectWindow reader(fixture, QStringLiteral("Fixture"), paths, true);
    reader.recordProjectOpened();
    const auto bookmarks = reader.sceneCameraBookmarks(scene);
    const auto other = reader.sceneCameraBookmarks(alternate);
    const auto lastView = reader.sceneCamera(scene);
    qt::ProjectWindow otherProject(QDir(state.path()).filePath(QStringLiteral("other.project.json")),
        QStringLiteral("Other project"), paths, true);
    qt::ProjectWindow bounded(fixture, QStringLiteral("Fixture"), paths, false);
    bounded.recordProjectOpened();
    if (bookmarks.size() != 1 || bookmarks.front().name != north.toLower() ||
        bookmarks.front().pose.position != second.position || bookmarks.front().pose.target != second.target ||
        other.size() != 1 || other.front().pose.position != first.position ||
        !lastView || lastView->position != first.position ||
        !otherProject.sceneCameraBookmarks(scene).empty() || !bounded.sceneCameraBookmarks(scene).empty() ||
        bounded.removeSceneCameraBookmark(scene, north) || !reader.removeSceneCameraBookmark(scene, north)) {
        return false;
    }
    return writer.sceneCameraBookmarks(scene).empty() && writer.sceneCameraBookmarks(alternate).size() == 1 &&
        !reader.removeSceneCameraBookmark(scene, north);
}

bool sceneSelectionSets(const QString& fixture) {
    QTemporaryDir state;
    if (!state.isValid()) {
        return false;
    }
    const qt::ProjectBrowserPaths paths{state.path(), {}, {}};
    const auto scene = QStringLiteral("fixture/scene");
    const auto alternate = QStringLiteral("fixture/alternate");
    const auto label = QStringLiteral("Props / A&B");
    const QByteArray accent = QByteArray::fromHex("636166c3a9");
    qt::ProjectWindow writer(fixture, QStringLiteral("Fixture"), paths, true);
    if (writer.saveSceneSelectionSet(scene, label, {"first"})) {
        return false;
    }
    writer.recordProjectOpened();
    if (writer.saveSceneSelectionSet(scene, QStringLiteral("   "), {"first"}) ||
        writer.saveSceneSelectionSet(scene, label, {{}}) ||
        !writer.saveSceneSelectionSet(scene, label, {"first"}) ||
        !writer.saveSceneSelectionSet(scene, QStringLiteral(" props / a&b "), {"second", accent, "second", {}}) ||
        !writer.saveSceneSelectionSet(alternate, label, {"third"})) {
        return false;
    }
    qt::ProjectWindow reader(fixture, QStringLiteral("Fixture"), paths, true);
    reader.recordProjectOpened();
    qt::ProjectWindow otherProject(QDir(state.path()).filePath(QStringLiteral("other.project.json")),
        QStringLiteral("Other project"), paths, true);
    qt::ProjectWindow bounded(fixture, QStringLiteral("Fixture"), paths, false);
    bounded.recordProjectOpened();
    const auto sets = reader.sceneSelectionSets(scene);
    const auto other = reader.sceneSelectionSets(alternate);
    if (sets.size() != 1 || sets.front().name != label.toLower() ||
        sets.front().objectIds != QList<QByteArray>{accent, "second"} ||
        other.size() != 1 || other.front().objectIds != QList<QByteArray>{"third"} ||
        !otherProject.sceneSelectionSets(scene).empty() || !bounded.sceneSelectionSets(scene).empty() ||
        bounded.removeSceneSelectionSet(scene, label) || !reader.removeSceneSelectionSet(scene, label)) {
        return false;
    }
    return writer.sceneSelectionSets(scene).empty() && writer.sceneSelectionSets(alternate).size() == 1 &&
        !reader.removeSceneSelectionSet(scene, label);
}

} // namespace

int main(int argc, char** argv) {
    QApplication app(argc, argv);
    if (app.arguments().size() == 2 && app.arguments().at(1) == QStringLiteral("--check-static-model-import")) {
        if (importModel()) return 0;
        std::cerr << "Qt static model review and reimport did not select the published revision.\n";
        return 1;
    }
    if (!commands()) {
        std::cerr << "Qt project command fields, confirmation, or catalog refresh failed.\n";
        return 1;
    }
    if (!assetPreview()) {
        std::cerr << "Qt asset preview did not deliver the selected playback or display options.\n";
        return 1;
    }
    if (!assetBrowser()) {
        std::cerr << "Qt asset filtering, selection refresh, or cooked-file inspection failed.\n";
        return 1;
    }
    if (!backgroundAssetCatalog()) {
        std::cerr << "The background Content Browser did not preserve its startup reveal.\n";
        return 1;
    }
    if (!assetThumbnails()) {
        std::cerr << "Qt asset thumbnails failed to display a texture, authored image, or cooked mesh.\n";
        return 1;
    }
    if (!viewportImageComparison(app.arguments().value(3))) {
        std::cerr << "Qt viewport image comparison lost a pixel or channel difference.\n";
        return 1;
    }
    if (!groupRepeat(false) || !groupRepeat(true) || !groupRepeat(true, true) || !groupRepeat(false, true)) {
        std::cerr << "Repeat selection did not validate, release the preview or save the copies together.\n";
        return 1;
    }
    if (!checkAttachmentDialog()) {
        std::cerr << "Attachment review lost a nested link, selection or cancellation.\n";
        return 1;
    }
    for (auto result : {PlacementResult::Save, PlacementResult::Cancel, PlacementResult::SelectFlagged,
                        PlacementResult::FramePair, PlacementResult::Stale}) {
        if (!checkPlacementDialog(result)) {
            std::cerr << "Placement review did not isolate preview, select issues or recheck the saved transforms.\n";
            return 1;
        }
    }
    if (!groupTranslation(false, true) || !groupTranslation(true, true) || !groupTranslation(true, false) ||
        !groupTranslation(true, true, true) || !groupTranslation(false, true, true) ||
        !groupTranslation(true, true, true, true) || !groupTranslation(false, true, true, true)) {
        std::cerr << "Qt group translation failed to preview, discard, or save the selection.\n";
        return 1;
    }
    if (!groupArrangement(false, true) || !groupArrangement(true, true) || !groupArrangement(true, false) ||
        !groupArrangement(true, true, true) || !groupArrangement(false, true, true)) {
        std::cerr << "Qt group arrangement failed to respect axes, preview, discard, or save the selection.\n";
        return 1;
    }
    if (!sceneSurfacePicks()) {
        std::cerr << "Qt surface selection or layer menu failed.\n";
        return 1;
    }
    if (!sharedProperties(SharedAction::Cancel) || !sharedProperties(SharedAction::Save) ||
        !sharedProperties(SharedAction::Stale)) {
        std::cerr << "Qt shared property validation, preview, save or cancellation failed.\n";
        return 1;
    }
    if (!fixtureLights(LightResult::Cancel) || !fixtureLights(LightResult::Save) ||
        !fixtureLights(LightResult::Emitters) || !fixtureLights(LightResult::Stale)) {
        std::cerr << "Qt fixture light preview, selection or save failed.\n";
        return 1;
    }
    if (!reviewTransformPlan(false) || !reviewTransformPlan(true) ||
        !reviewTransformPlan(false, true) || !reviewTransformPlan(true, true) ||
        !reviewMeasuredArrangement(false) || !reviewMeasuredArrangement(true) ||
        !reviewLinkedTransform(false) || !reviewLinkedTransform(true)) {
        std::cerr << "Qt failed to review, cancel, or save a guarded scene transform plan.\n";
        return 1;
    }
    if (!projectBrowser(app.arguments().value(1))) {
        std::cerr << "Qt project browser did not merge, order, or open the expected projects.\n";
        return 1;
    }
    if (!projectSetup()) {
        std::cerr << "Qt project setup did not forward launch settings or report the setup failure.\n";
        return 1;
    }
    if (!cookAndPlay(app.arguments().value(1), app.arguments().value(2))) {
        std::cerr << "Qt Cook & Play did not cook and play the selected scene.\n";
        return 1;
    }
    if (!reviewExport(app.arguments().value(1), app.arguments().value(2))) {
        std::cerr << "Qt review export did not validate, cancel, or publish the project package.\n";
        return 1;
    }
#ifdef __linux__
    if (!cookedLinks()) {
        std::cerr << "Qt cook verification did not distinguish relocatable and external links.\n";
        return 1;
    }
#endif
    if (!rendererPreferences(app.arguments().value(1))) {
        std::cerr << "Qt renderer preferences did not stay scoped to the interactive project's workspace.\n";
        return 1;
    }
    if (!workspaceNavigation(app.arguments().value(1))) {
        std::cerr << "Qt failed to save a closed project or restore the default dock layout.\n";
        return 1;
    }
    if (!workspaceFocusShortcuts(app.arguments().value(1))) {
        std::cerr << "Qt workspace focus did not reveal the dock or return focus to the viewport.\n";
        return 1;
    }
    if (!workspaceCommandPalette(app.arguments().value(1))) {
        std::cerr << "Qt command search did not find actionable menu commands or handle keyboard selection.\n";
        return 1;
    }
    if (!sceneSourceMonitor()) {
        std::cerr << "Qt did not reconcile saved scene files across local saves, external replacement and reload.\n";
        return 1;
    }
    if (!sceneCameraBookmarks(app.arguments().value(1))) {
        std::cerr << "Qt scene camera bookmarks failed to persist or stay in their project and scene.\n";
        return 1;
    }
    if (!sceneSelectionSets(app.arguments().value(1))) {
        std::cerr << "Qt workspace selection sets did not stay scoped to the project, scene and interactive profile.\n";
        return 1;
    }
    return 0;
}
