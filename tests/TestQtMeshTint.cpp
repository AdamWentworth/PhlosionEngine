#include "../src/engine/editor/qt/QtMeshTint.h"

#include <QApplication>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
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
std::optional<MeshTintEdit> choose(const MeshTintSelection& state, Action action) {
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
    auto result = qt::chooseMeshTint(nullptr, state, 2);
    if (failure) std::rethrow_exception(failure);
    return result;
}

int main(int argc, char** argv) try {
    QApplication app(argc, argv);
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
    CHECK(created && created->operation == Operation::Create && created->name == "Cooler");
    CHECK(std::abs(created->color[0] - .21586f) < .0001f && created->color[1] == 1.f && created->color[2] == 0.f);
    auto assigned = choose(state, [](auto& scope, auto&, auto& hex, auto& palette, auto& ok) {
        scope.setCurrentIndex(scope.findData(int(Operation::Assign)));
        palette.setCurrentIndex(1);
        CHECK(ok.isEnabled() && !hex.isVisible());
        ok.click();
    });
    CHECK(assigned && assigned->operation == Operation::Assign && assigned->name == "Indigo");
    auto unlinked = choose(state, [](auto& scope, auto&, auto&, auto&, auto& ok) {
        scope.setCurrentIndex(scope.findData(int(Operation::Unlink)));
        ok.click();
    });
    CHECK(unlinked && unlinked->operation == Operation::Unlink);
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
    CHECK(exact && exact->color == state.color);
    auto shared = choose(state, [](auto& scope, auto&, auto& hex, auto&, auto& ok) {
        scope.setCurrentIndex(scope.findData(int(Operation::EditShared)));
        CHECK(!ok.isEnabled());
        hex.setText("00FF00");
        ok.click();
    });
    CHECK(shared && shared->operation == Operation::EditShared && shared->name == "Honey");
    CHECK(shared->color == MeshTintColor({0,1,0}));
    auto local = choose(state, [](auto&, auto&, auto& hex, auto&, auto& ok) {
        hex.setText("oops");
        CHECK(!ok.isEnabled());
        hex.setText("FFFFFF");
        ok.click();
    });
    CHECK(local && local->operation == Operation::SetLocal && local->color == MeshTintColor({1,1,1}));
    CHECK(!choose(state, [](auto&, auto&, auto&, auto&, auto&) {}));
    std::cout << "Mesh tint selection, scope, color precision and cancellation passed\n";
    return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
