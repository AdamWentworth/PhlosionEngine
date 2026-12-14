#include "../src/engine/editor/qt/QtMeshMaterial.h"
#include "../src/engine/editor/qt/QtMeshTint.h"

#include <QApplication>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QLabel>
#include <QListWidget>
#include <QLineEdit>
#include <QPushButton>
#include <QTimer>
#include <cmath>
#include <iostream>
#include <stdexcept>

using namespace engine::editor;
using Operation = MeshTintOperation;

#define CHECK(condition) do { if (!(condition)) throw std::runtime_error(#condition); } while (false)

template<class Action>
std::optional<qt::MeshTintChoice> choose(const MeshTintSelection& state, Action action,
                                        const MeshTintSurfaces& surfaces = {}) {
    std::exception_ptr failure;
    QTimer::singleShot(0, [&] {
        auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        try {
            CHECK(dialog);
            auto* scope = dialog->findChild<QComboBox*>("tintScope");
            auto* name = dialog->findChild<QLineEdit*>("tintName");
            auto* hex = dialog->findChild<QLineEdit*>("tintHex");
            auto* palette = dialog->findChild<QComboBox*>("tintChoices");
            auto* buttons = dialog->findChild<QDialogButtonBox*>();
            CHECK(scope && name && hex && palette && buttons);
            action(*scope, *name, *hex, *palette, *buttons->button(QDialogButtonBox::Ok));
            if (dialog->isVisible()) dialog->reject();
        } catch (...) {
            failure = std::current_exception();
            if (dialog) dialog->reject();
        }
    });
    auto result = qt::chooseMeshTint(nullptr, state, 2, surfaces);
    if (failure) std::rethrow_exception(failure);
    return result;
}

template<class Action>
std::optional<MeshMaterialEdit> chooseMaterial(const MeshMaterialSelection& state, Action action,
                                               qt::PublishedMeshMaterials* library = nullptr) {
    std::exception_ptr failure;
    QTimer::singleShot(0, [&] {
        auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        try {
            CHECK(dialog);
            auto* target = dialog->findChild<QComboBox*>("materialSlot");
            auto* part = dialog->findChild<QComboBox*>("materialPart");
            auto* search = dialog->findChild<QLineEdit*>("materialSearch");
            auto* current = dialog->findChild<QLabel*>("currentMaterial");
            auto* list = dialog->findChild<QListWidget*>("materialSources");
            auto* restore = dialog->findChild<QPushButton*>("restoreMaterial");
            auto* buttons = dialog->findChild<QDialogButtonBox*>();
            CHECK(target && part && search && current && list && restore && buttons);
            action(*target, *part, *search, *list, *current, *restore, *buttons->button(QDialogButtonBox::Ok));
            if (dialog->isVisible()) dialog->reject();
        } catch (...) {
            failure = std::current_exception();
            if (dialog) dialog->reject();
        }
    });
    auto result = qt::chooseMeshMaterial(nullptr, state, library);
    if (failure) std::rethrow_exception(failure);
    return result;
}

void materialAssignments() {
    CHECK(!qt::chooseMeshMaterial(nullptr, {}));
    MeshMaterialSelection state;
    state.asset = "chair.phlo";
    state.targets = {"a", "b"};
    MeshMaterialLink old{"shelf.phlo", 4};
    state.slotsByIndex = {{2, "Seat", true, {std::nullopt, std::nullopt}},
                          {5, "Leg", true, {std::nullopt, old}},
                          {7, "Missing", false, {old, old}},
                          {11, "Trim", true, {old, old}}};
    state.sources = {{state.asset, "1", 2, "Seat", true, {}},
                     {old.asset, "2", 4, "Wood", true, std::vector<std::uint8_t>(48*48*3, 80)},
                     {"lamp.phlo", "3", 1, "Brass", false, {}}};
    static int inspections = 0;
    qt::PublishedMeshMaterials published;
    published.assets = {"rack.phlo", "bad.phlo"};
    published.inspect = [](const IEditorProjectRuntime*, const char* id, std::vector<MeshMaterialSource>* out,
                           std::string* error) {
        ++inspections;
        out->push_back({id, "4", 3, "Paint", true, {}});
        if (std::string_view(id) == "bad.phlo") {
            *error = "Cannot load this mesh";
            return false;
        }
        out->push_back({id, "4", 9, "Chalk", false, {}});
        return true;
    };
    const auto fromLibrary = chooseMaterial(state, [](auto&, auto& part, auto& search, QListWidget& list,
                                                     auto&, auto&, auto& ok) {
        auto* source = list.window()->findChild<QComboBox*>("materialLibrary");
        auto* ids = list.window()->findChild<QListWidget*>("materialTargets");
        CHECK(ids && ids->count() == 2 && ids->item(1)->text() == "b");
        CHECK(source && !inspections && list.count() == 2);
        list.setCurrentRow(1);
        source->setCurrentIndex(source->findData("bad.phlo"));
        CHECK(list.count() == 0 && !ok.isEnabled());
        source->setCurrentIndex(source->findData("rack.phlo"));
        CHECK(inspections == 2 && !ok.isEnabled() && list.count() == 2);
        search.setText("chalk");
        CHECK(list.count() == 1);
        part.setCurrentIndex(1);
        CHECK(list.count() == 0);
        search.clear();
        CHECK(inspections == 2 && list.count() == 1);
        list.setCurrentRow(0);
        ok.click();
    }, &published);
    CHECK(fromLibrary && fromLibrary->assignment == (MeshMaterialLink{"rack.phlo", 3, true}));
    CHECK(published.chosen.size() == 2 && published.chosen[1].slot == 9);
    CHECK(!chooseMaterial(state, [](auto&, auto&, auto&, QListWidget& list, auto&, auto&, auto& ok) {
        auto* source = list.window()->findChild<QComboBox*>("materialLibrary");
        source->setCurrentIndex(source->findData("rack.phlo"));
        list.setCurrentRow(0);
        source->setCurrentIndex(0);
        CHECK(!ok.isEnabled() && list.count() == 2 && list.item(0)->text().contains("Wood"));
    }, &published));
    CHECK(published.chosen.empty() && inspections == 3);
    const auto base = chooseMaterial(state, [](auto&, auto& part, auto& search, auto& list, auto&,
                                               auto& restore, auto& ok) {
        CHECK(!restore.isEnabled() && !ok.isEnabled() && list.count() == 2);
        list.setCurrentRow(1);
        CHECK(ok.isEnabled());
        part.setCurrentIndex(1);
        CHECK(!ok.isEnabled() && list.count() == 1);
        search.setText("lamp");
        CHECK(list.count() == 0);
        search.setText("Wood SHELF");
        CHECK(list.count() == 1 && !list.item(0)->icon().isNull());
        list.setCurrentRow(0);
        CHECK(ok.isEnabled());
        ok.click();
    });
    CHECK(base && base->slot == 2 && base->assignment == (MeshMaterialLink{"shelf.phlo", 4, true}));
    const auto full = chooseMaterial(state, [](auto& slot, auto&, auto&, auto& list, auto& current,
                                               auto& restore, auto& ok) {
        slot.setCurrentIndex(1);
        CHECK(restore.isEnabled() && current.text().contains("Mixed") && list.count() == 3);
        list.setCurrentRow(2);
        ok.click();
    });
    CHECK(full && full->slot == 5 && full->assignment == (MeshMaterialLink{"lamp.phlo", 1, false}));
    auto stale = state;
    for (auto& link : stale.slotsByIndex.back().assignments) link->needsReview = true;
    const auto rebound = chooseMaterial(stale, [](auto& slot, auto&, auto&, auto& list, auto& current,
                                                  auto& restore, auto& ok) {
        slot.setCurrentIndex(3);
        CHECK(restore.isEnabled() && current.text().contains("2 inactive"));
        list.setCurrentRow(1);
        CHECK(ok.isEnabled());
        ok.click();
    });
    CHECK(rebound && rebound->slot == 11 && rebound->assignment == old);
    const auto restored = chooseMaterial(state, [](auto& slot, auto& part, auto&, auto& list, auto&,
                                                   auto& restore, auto& ok) {
        slot.setCurrentIndex(2);
        CHECK(!part.isEnabled() && !list.count() && !ok.isEnabled() && restore.isEnabled());
        restore.click();
    });
    CHECK(restored && restored->slot == 7 && !restored->assignment);
    CHECK(!chooseMaterial(state, [](auto& slot, auto&, auto&, auto& list, auto&, auto&, auto& ok) {
        slot.setCurrentIndex(3);
        list.setCurrentRow(1);
        CHECK(!ok.isEnabled());
        list.setCurrentRow(2);
        CHECK(ok.isEnabled());
    }));
}

int main(int argc, char** argv) try {
    QApplication app(argc, argv);
    materialAssignments();
    MeshTintSelection state;
    state.sameMeshIds = {"a", "b", "c"};
    QWidget owner;
    QPushButton edit(&owner), select(&owner);
    qt::showMeshTintButtons(edit, select, nullptr, 0);
    CHECK(edit.isHidden() && select.isHidden());
    qt::showMeshTintButtons(edit, select, &state, 2);
    CHECK(!edit.isHidden() && !select.isHidden() && select.text().contains("3"));
    qt::showMeshTintButtons(edit, select, &state, 3);
    CHECK(select.isHidden());

    state.mixedColor = true;
    state.mixedSource = true;
    state.choices = {{"Honey", {1, .73f, .11f}, 4}, {"Indigo", {.1f, .03f, .8f}, 3}};
    auto created = choose(state, [](auto& scope, auto& name, auto& hex, auto&, auto& ok) {
        CHECK(!ok.isEnabled() && scope.findData(int(Operation::EditShared)) == -1);
        scope.setCurrentIndex(scope.findData(int(Operation::Create)));
        hex.setText("#80ff00");
        name.setText("Honey");
        CHECK(!ok.isEnabled());
        name.setText("Cooler");
        CHECK(ok.isEnabled());
        ok.click();
    });
    CHECK(created && created->edit.operation == Operation::Create && created->edit.name == "Cooler");
    CHECK(std::abs(created->edit.color[0] - .21586f) < .0001f && created->edit.color[1] == 1.f && created->edit.color[2] == 0.f);
    auto assigned = choose(state, [](auto& scope, auto&, auto& hex, auto& palette, auto& ok) {
        scope.setCurrentIndex(scope.findData(int(Operation::Assign)));
        palette.setCurrentIndex(1);
        CHECK(ok.isEnabled() && !hex.isVisible());
        ok.click();
    });
    CHECK(assigned && assigned->edit.operation == Operation::Assign && assigned->edit.name == "Indigo");
    auto unlinked = choose(state, [](auto& scope, auto&, auto&, auto&, auto& ok) {
        scope.setCurrentIndex(scope.findData(int(Operation::Unlink)));
        ok.click();
    });
    CHECK(unlinked && unlinked->edit.operation == Operation::Unlink);
    state.sharedName = "Honey";
    state.color = state.choices[0].color;
    state.mixedSource = state.mixedColor = false;
    auto exact = choose(state, [](auto& scope, auto& name, auto&, auto&, auto& ok) {
        CHECK(!ok.isEnabled());
        scope.setCurrentIndex(scope.findData(int(Operation::Assign)));
        CHECK(!ok.isEnabled());
        scope.setCurrentIndex(scope.findData(int(Operation::Create)));
        name.setText("Copy");
        ok.click();
    });
    CHECK(exact && exact->edit.color == state.color);
    auto shared = choose(state, [](auto& scope, auto&, auto& hex, auto&, auto& ok) {
        scope.setCurrentIndex(scope.findData(int(Operation::EditShared)));
        CHECK(!ok.isEnabled());
        hex.setText("00FF00");
        ok.click();
    });
    CHECK(shared && shared->edit.operation == Operation::EditShared && shared->edit.name == "Honey");
    CHECK(shared->edit.color == MeshTintColor({0,1,0}));
    auto local = choose(state, [](auto&, auto&, auto& hex, auto&, auto& ok) {
        hex.setText("oops");
        CHECK(!ok.isEnabled());
        hex.setText("FFFFFF");
        ok.click();
    });
    CHECK(local && local->edit.operation == Operation::SetLocal && local->edit.color == MeshTintColor({1,1,1}));
    CHECK(!choose(state, [](auto&, auto&, auto&, auto&, auto&) {}));
    CHECK(!local->slot);
    MeshTintSurfaces surfaces;
    surfaces.materials.push_back({0, "Slot 0", {}});
    surfaces.materials.push_back({7, "Slot 7", state});
    surfaces.materials.front().preview.resize(MeshSlotTint::previewSize * MeshSlotTint::previewSize * 3, 97);
    surfaces.materials.back().preview = {1, 2};
    surfaces.materials.back().state.mixedColor = true;
    auto specific = choose(state, [](auto& scope, auto& name, auto& hex, auto& palette, auto& ok) {
        auto* surface = scope.window()->template findChild<QComboBox*>("tintSurface");
        CHECK(surface && surface->isVisible() && surface->count() == 3);
        scope.setCurrentIndex(scope.findData(int(Operation::Create)));
        CHECK(!surface->itemIcon(1).isNull() && surface->itemIcon(2).isNull());
        name.setText("Temporary");
        surface->setCurrentIndex(1);
        CHECK(name.text().isEmpty() && hex.text() == "#FFFFFF" && !ok.isEnabled());
        CHECK(palette.count() == 0 && scope.findData(int(Operation::EditShared)) == -1);
        surface->setCurrentIndex(2);
        CHECK(hex.text().isEmpty() && !ok.isEnabled() && palette.count() == 2);
        scope.setCurrentIndex(scope.findData(int(Operation::EditShared)));
        hex.setText("#0080ff");
        CHECK(ok.isEnabled());
        ok.click();
    }, surfaces);
    CHECK(specific && specific->slot == 7 && specific->edit.name == "Honey");
    CHECK(specific->edit.operation == Operation::EditShared);
    auto first = choose(state, [](auto& scope, auto&, auto& hex, auto&, auto& ok) {
        scope.window()->template findChild<QComboBox*>("tintSurface")->setCurrentIndex(1);
        hex.setText("#112233");
        ok.click();
    }, surfaces);
    CHECK(first && first->slot == 0 && first->edit.operation == Operation::SetLocal);
    std::cout << "Mesh tint selection, scope, color precision and cancellation passed\n";
    return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
