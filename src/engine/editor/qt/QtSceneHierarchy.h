#pragma once

#include <QHash>
#include <QList>
#include <QSet>
#include <QWidget>

#include <functional>

class QLineEdit;
class QMenu;
class QTreeWidget;
class QTreeWidgetItem;

namespace engine::editor {

class IEditorProjectRuntime;

namespace qt {

class SceneHierarchy final : public QWidget {
public:
    explicit SceneHierarchy(const IEditorProjectRuntime& runtime, QWidget* parent = nullptr);

    QTreeWidget& tree() const { return *tree_; }
    void setScene(const QString& title);
    QList<QByteArray> refresh(const QList<QByteArray>& selectedIds, bool reveal = false);
    QList<QByteArray> selectedObjectIds() const;
    void selectObject(const QByteArray& id, bool toggle = false);
    void addAttachmentSelectionActions(QMenu& menu, const QTreeWidgetItem& object);
    void addBranchSelectionAction(QMenu& menu, const QTreeWidgetItem& branch);
    void setParentLookup(std::function<QByteArray(const char*)> lookup);
    void setFolderMoveHandler(std::function<bool(const QByteArray&, const QString&)> handler);

private:
    void rebuildObjects();
    QTreeWidgetItem* folder(const QString& path);
    void applyFilter();
    QList<QByteArray> matchingObjects(const QTreeWidgetItem& branch) const;
    void selectMatches(const QList<QByteArray>& ids);
    bool filterBranch(QTreeWidgetItem& item, const QString& query, bool ancestorMatches, bool typeOnly);
    void revealItem(QTreeWidgetItem& item);
    void rememberExpansion(QTreeWidgetItem& item, bool expanded);
    void setBranchesExpanded(bool expanded);

    const IEditorProjectRuntime& runtime_;
    QLineEdit* filter_ = nullptr;
    QTreeWidget* tree_ = nullptr;
    QTreeWidgetItem* root_ = nullptr;
    QHash<QByteArray, QTreeWidgetItem*> objects_;
    QHash<QString, QTreeWidgetItem*> folders_;
    QSet<QString> collapsedBranches_;
    std::function<QByteArray(const char*)> parentLookup_;
};

} // namespace qt
} // namespace engine::editor
