#include "QtSceneAttachments.h"

#include <QDialog>
#include <QDialogButtonBox>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <algorithm>

namespace engine::editor::qt {

std::optional<std::string> chooseSceneParent(QWidget* parent, const SceneAttachmentSelection& selection) {
    if (selection.roots.empty()) return std::nullopt;
    QDialog dialog(parent);
    dialog.resize(650, 570);
    dialog.setWindowTitle(QStringLiteral("Edit Attachments"));
    auto* layout = new QVBoxLayout(&dialog);
    auto* title = new QLabel(QStringLiteral("Links to edit  %1      Descendants keeping their links  %2")
        .arg(selection.roots.size()).arg(selection.descendants.size()));
    title->setWordWrap(true);
    layout->addWidget(title);
    auto* targets = new QTreeWidget;
    targets->setObjectName(QStringLiteral("attachmentTargets"));
    targets->setAccessibleName(QStringLiteral("Affected objects"));
    targets->setColumnCount(3);
    targets->setHeaderLabels({QStringLiteral("Object"), QStringLiteral("Current parent"), QStringLiteral("Link")});
    targets->setRootIsDecorated(false);
    targets->setColumnWidth(0, 240);
    targets->setColumnWidth(1, 245);
    const auto add = [&](const SceneAttachmentObject& object, bool root) {
        auto* row = new QTreeWidgetItem(targets, {QString::fromStdString(object.name),
            object.parent.empty() ? QStringLiteral("None") : QString::fromStdString(object.parent),
            root ? QStringLiteral("Edit") : QStringLiteral("Keep")});
        row->setToolTip(0, QString::fromStdString(object.id));
        row->setToolTip(1, row->text(1));
    };
    for (const auto& root : selection.roots) add(root, true);
    for (const auto& child : selection.descendants) add(child, false);
    layout->addWidget(targets, 2);

    auto* search = new QLineEdit;
    search->setObjectName(QStringLiteral("attachmentSearch"));
    search->setPlaceholderText(QStringLiteral("Find a new parent by name or ID"));
    search->setClearButtonEnabled(true);
    layout->addWidget(search);
    auto* choices = new QListWidget;
    choices->setObjectName(QStringLiteral("attachmentParents"));
    choices->setAccessibleName(QStringLiteral("New parent"));
    choices->setUniformItemSizes(true);
    for (const auto& item : selection.candidates) {
        const auto id = QString::fromStdString(item.id);
        auto* row = new QListWidgetItem(QString::fromStdString(item.name) + QStringLiteral("  ·  ") + id, choices);
        row->setData(Qt::UserRole, id);
        row->setToolTip(row->text());
    }
    choices->sortItems();
    layout->addWidget(choices, 3);

    auto* note = new QLabel(QStringLiteral("World transforms stay fixed. Moving the new parent later moves these objects."));
    note->setWordWrap(true);
    layout->addWidget(note);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Cancel);
    auto* detach = buttons->addButton(QStringLiteral("Detach"), QDialogButtonBox::ActionRole);
    detach->setObjectName(QStringLiteral("detachObjects"));
    detach->setAutoDefault(false);
    detach->setEnabled(std::ranges::any_of(selection.roots, [](const auto& root) { return !root.parent.empty(); }));
    auto* accept = buttons->addButton(QStringLiteral("Attach"), QDialogButtonBox::AcceptRole);
    accept->setObjectName(QStringLiteral("attachObjects"));
    accept->setDefault(true);
    accept->setEnabled(false);
    layout->addWidget(buttons);
    std::optional<std::string> result;
    const auto parentId = [&] { return choices->currentItem()->data(Qt::UserRole).toString().toStdString(); };
    QObject::connect(choices, &QListWidget::currentRowChanged, &dialog, [&] {
        accept->setEnabled(choices->currentItem() && std::ranges::any_of(selection.roots,
            [&](const auto& root) { return root.parent != parentId(); }));
    });
    QObject::connect(search, &QLineEdit::textChanged, &dialog, [&](const QString& query) {
        choices->setCurrentRow(-1);
        const auto terms = query.simplified().split(' ', Qt::SkipEmptyParts);
        for (int i = 0; i < choices->count(); ++i) {
            auto* item = choices->item(i);
            item->setHidden(!std::ranges::all_of(terms, [&](const auto& term) {
                return item->text().contains(term, Qt::CaseInsensitive);
            }));
        }
    });
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    QObject::connect(accept, &QPushButton::clicked, &dialog, [&] {
        if (!choices->currentItem() || choices->currentItem()->isHidden()) return;
        result = parentId();
        dialog.accept();
    });
    QObject::connect(detach, &QPushButton::clicked, &dialog, [&] {
        result = std::string{};
        dialog.accept();
    });
    search->setFocus();
    dialog.exec();
    return result;
}

} // namespace engine::editor::qt
