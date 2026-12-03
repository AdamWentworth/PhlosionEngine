#include "FixtureScenePlacement.h"

#include "engine/core/ConditionalFileWrite.h"

#include <algorithm>
#include <fstream>
#include <set>
#include <sstream>
#include <utility>

namespace engine::fixture {
namespace {

using namespace engine::assets::phlosion;

constexpr char kCoordinateSystem[] = "fixture_world";
constexpr char kTargetKind[] = "fixture_mesh";
constexpr AuthoredSceneTransform kSourceTransform{};
constexpr std::string_view kFolderIdPrefix = "folder/";

bool fail(std::string* error, std::string message) {
    if (error) {
        *error = std::move(message);
    }
    return false;
}

bool validFolderPath(std::string_view path) {
    if (path.ends_with('/')) {
        return false;
    }
    while (!path.empty()) {
        const auto slash = path.find('/');
        const auto part = path.substr(0, slash);
        if (part.empty() || part == "." || part == ".." || part.front() == ' ' || part.back() == ' '
            || std::ranges::any_of(part, [](unsigned char ch) { return ch < 32 || ch == 127; })) {
            return false;
        }
        path.remove_prefix(slash == std::string_view::npos ? path.size() : slash + 1);
    }
    return true;
}

std::string folderId(std::string_view path) {
    return path.empty() ? std::string{} : std::string(kFolderIdPrefix) + std::string(path);
}

std::string_view folderPath(std::string_view id) {
    return id.starts_with(kFolderIdPrefix) ? id.substr(kFolderIdPrefix.size()) : std::string_view{};
}

std::string_view parentFolder(std::string_view path) {
    const auto separator = path.rfind('/');
    return separator == std::string_view::npos ? std::string_view{} : path.substr(0, separator);
}

std::string_view folderName(std::string_view path) {
    const auto separator = path.rfind('/');
    return separator == std::string_view::npos ? path : path.substr(separator + 1);
}

bool readSceneContents(const std::filesystem::path& path, std::optional<std::string>& out, std::string* error) {
    std::error_code statusError;
    const bool exists = std::filesystem::exists(path, statusError);
    if (statusError) {
        return fail(error, "Could not inspect the fixture scene document: " + statusError.message());
    }
    if (!exists) {
        out.reset();
        return true;
    }
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        return fail(error, "Could not open the fixture scene document: " + path.generic_string());
    }
    std::ostringstream contents;
    contents << file.rdbuf();
    if (!contents || file.bad()) {
        return fail(error, "Could not read the fixture scene document: " + path.generic_string());
    }
    out = std::move(contents).str();
    return true;
}

} // namespace

bool FixtureScenePlacement::open(std::filesystem::path path,
                                 std::string_view sceneId,
                                 std::string_view environmentId,
                                 std::uint32_t markerIndex,
                                 std::string* error) {
    AuthoredSceneDocument document{
        .sceneId = std::string(sceneId),
        .baseEnvironmentAssetId = std::string(environmentId),
        .coordinateSystem = kCoordinateSystem,
        .nodes = {}
    };
    Edits initial;
    std::optional<std::string> savedContents;
    if (!path.empty()) {
        if (!readSceneContents(path, savedContents, error)) {
            return false;
        }
        if (savedContents) {
            if (!parseAuthoredSceneDocument(*savedContents, document, error)) {
                return false;
            }
            if (document.sceneId != sceneId || document.baseEnvironmentAssetId != environmentId
                || document.coordinateSystem != kCoordinateSystem) {
                return fail(error, "The authored scene does not match this fixture.");
            }
            const auto source = std::ranges::find(document.nodes, kFixtureMarkerId, &AuthoredSceneNode::id);
            if (source == document.nodes.end()) {
                return fail(error, "The authored scene does not contain the fixture marker placement.");
            }
            const auto& node = *source;
            if (!node.transform
                || !node.importedSource
                || node.importedSource->targetKind != kTargetKind
                || node.importedSource->logicalName != kFixtureMarkerId
                || node.importedSource->recordIndex != markerIndex
                || node.importedSource->expectedSourceTransform != kSourceTransform) {
                return fail(error, "The authored scene does not contain the fixture marker placement.");
            }
            initial.marker = {*node.transform, node.displayName, node.enabled, std::string(folderPath(node.parentId))};
            const auto markerMeshId = fixtureMeshId(kFixtureMarkerId);
            std::ranges::sort(document.nodes, {}, &AuthoredSceneNode::siblingOrder);
            for (const auto& entry : document.nodes) {
                if (entry.id == kFixtureMarkerId) {
                    continue;
                }
                if (entry.folder()) {
                    const auto category = folderPath(entry.id);
                    if (category.empty() || !validFolderPath(category) || entry.parentId != folderId(parentFolder(category))
                        || entry.displayName != folderName(category)) {
                        return fail(error, "Invalid fixture hierarchy folder: " + entry.id);
                    }
                    continue;
                }
                if (!isFixtureMarkerCopyId(entry.id) || !entry.transform
                    || !entry.prefabInstance || entry.prefabInstance->prototypeNodeId != kFixtureMarkerId
                    || entry.prefabInstance->prefabAssetId != markerMeshId) {
                    return fail(error, "Invalid fixture marker copy: " + entry.id);
                }
                initial.copies.push_back({entry.id, {*entry.transform, entry.displayName, entry.enabled,
                                          std::string(folderPath(entry.parentId))}, entry.prefabInstance->creationTransform});
            }
        } else {
            AuthoredSceneNode marker;
            marker.id = kFixtureMarkerId;
            marker.displayName = kFixtureMarkerDisplayName;
            marker.transform = kSourceTransform;
            marker.importedSource = ImportedSourceBinding{
                .targetKind = kTargetKind,
                .logicalName = kFixtureMarkerId,
                .recordIndex = markerIndex,
                .expectedSourceTransform = kSourceTransform
            };
            document.nodes.push_back(std::move(marker));
        }
    }
    path_ = std::move(path);
    savedContents_ = std::move(savedContents);
    document_ = std::move(document);
    history_.assign(1, initial);
    current_ = 0;
    nextCopyNumber_ = 1;
    cancel();
    return true;
}

const FixtureMarkerPlacement* FixtureScenePlacement::find(std::string_view id) const noexcept {
    if (id == kFixtureMarkerId) {
        return &state();
    }
    const auto& items = copies();
    const auto found = std::ranges::find(items, id, &FixtureMarkerCopy::id);
    return found == items.end() ? nullptr : &found->placement;
}

FixtureMarkerPlacement* FixtureScenePlacement::find(Edits& edits, std::string_view id) noexcept {
    if (id == kFixtureMarkerId) {
        return &edits.marker;
    }
    const auto found = std::ranges::find(edits.copies, id, &FixtureMarkerCopy::id);
    return found == edits.copies.end() ? nullptr : &found->placement;
}

const FixtureScenePlacement::Transform* FixtureScenePlacement::resetTarget(std::string_view id) const noexcept {
    if (id == kFixtureMarkerId) {
        return &kSourceTransform;
    }
    const auto& items = copies();
    const auto found = std::ranges::find(items, id, &FixtureMarkerCopy::id);
    return found == items.end() ? nullptr : &found->creationTransform;
}

bool FixtureScenePlacement::stageTransform(Edits& edits, const MarkerEdit& change, std::string* error) const {
    auto* marker = find(edits, change.id);
    if (!editable() || !marker) {
        return fail(error, "Select an editable fixture marker.");
    }
    if (!validAuthoredSceneTransform(change.transform)) {
        return fail(error, "The marker requires finite transform values and positive scale on every axis.");
    }
    marker->transform = change.transform;
    marker->enabled = change.enabled;
    return true;
}

bool FixtureScenePlacement::preview(std::string_view id, const Transform& transform, bool enabled, std::string* error) {
    auto next = history_[current_];
    if (!stageTransform(next, {id, transform, enabled}, error)) {
        return false;
    }
    previewId_ = id;
    preview_ = std::move(next);
    return true;
}

std::optional<FixtureScenePlacement::Edits> FixtureScenePlacement::stageTransforms(
    std::span<const MarkerEdit> changes, std::string* error) const {
    if (preview_) {
        fail(error, "Finish or cancel the fixture placement preview first.");
        return std::nullopt;
    }
    auto next = history_[current_];
    for (const auto& change : changes) {
        if (!stageTransform(next, change, error)) {
            return std::nullopt;
        }
    }
    return next;
}

bool FixtureScenePlacement::previewTransforms(std::span<const MarkerEdit> changes, std::string* error) {
    auto next = stageTransforms(changes, error);
    if (!next) {
        return false;
    }
    previewId_.clear();
    preview_ = std::move(next);
    return true;
}

bool FixtureScenePlacement::applyTransforms(std::span<const MarkerEdit> changes, std::string* error) {
    auto next = stageTransforms(changes, error);
    return next && apply(std::move(*next), error);
}

bool FixtureScenePlacement::commit(std::string* error) {
    if (!preview_) {
        return fail(error, "There is no fixture placement to commit.");
    }
    return apply(*preview_, error);
}

bool FixtureScenePlacement::rename(std::string_view id, std::string_view name, std::string* error) {
    auto next = history_[current_];
    auto* marker = find(next, id);
    if (!editable() || !marker) {
        return fail(error, "Select an editable fixture marker.");
    }
    if (name.find_first_not_of(' ') == std::string_view::npos
        || std::ranges::any_of(name, [](unsigned char character) { return character < 32 || character == 127; })) {
        return fail(error, "Enter a non-empty marker name on one line.");
    }
    marker->displayName = name;
    return apply(std::move(next), error);
}

bool FixtureScenePlacement::reparent(std::string_view id, std::string_view folder, std::string* error) {
    auto next = history_[current_];
    auto* marker = find(next, id);
    if (!editable() || !marker) {
        return fail(error, "Select an editable fixture marker.");
    }
    if (!validFolderPath(folder)) {
        return fail(error, "Enter folder names separated by /, or clear the path to move to the scene root.");
    }
    marker->categoryPath = folder;
    return apply(std::move(next), error);
}

bool FixtureScenePlacement::addMarker(std::string* createdId, std::string* error,
                                      std::optional<std::array<float, 3>> offset) {
    if (!editable()) {
        return fail(error, "Adding a marker requires an editable fixture scene.");
    }
    FixtureMarkerPlacement placement;
    placement.displayName += " Instance";
    auto& translation = placement.transform.translation;
    if (offset) {
        translation = *offset;
        return addCopy(std::move(placement), createdId, error);
    }
    constexpr float spacing = 0.5f;
    translation[0] = spacing;
    const auto& current = history_[current_];
    while (translation == current.marker.transform.translation
        || std::ranges::any_of(current.copies, [&](const FixtureMarkerCopy& copy) {
            return copy.placement.transform.translation == translation;
        })) {
        translation[0] += spacing;
    }
    return addCopy(std::move(placement), createdId, error);
}

bool FixtureScenePlacement::duplicate(std::string_view id, std::string* createdId, std::string* error) {
    const auto* source = find(history_[current_], id);
    if (!editable() || !source) {
        return fail(error, "Select an editable fixture marker to duplicate.");
    }
    auto placement = *source;
    placement.displayName += " Copy";
    placement.transform.translation[0] += 0.5f;
    return addCopy(std::move(placement), createdId, error);
}

bool FixtureScenePlacement::addCopy(FixtureMarkerPlacement placement, std::string* createdId, std::string* error) {
    auto next = history_[current_];
    std::string copyId;
    auto number = nextCopyNumber_;
    do {
        copyId = kFixtureMarkerCopyPrefix + std::to_string(number++);
    } while (find(next, copyId));
    const auto creation = placement.transform;
    next.copies.push_back({copyId, std::move(placement), creation});
    if (!apply(std::move(next), error)) {
        return false;
    }
    nextCopyNumber_ = number;
    if (createdId) {
        *createdId = std::move(copyId);
    }
    return true;
}

bool FixtureScenePlacement::remove(std::span<const std::string_view> ids, std::string* error) {
    if (!editable() || ids.empty()) {
        return fail(error, "Select a fixture marker copy to delete.");
    }
    auto next = history_[current_];
    for (const auto id : ids) {
        const auto found = std::ranges::find(next.copies, id, &FixtureMarkerCopy::id);
        if (found == next.copies.end()) {
            return fail(error, "Only existing fixture marker copies can be deleted.");
        }
        next.copies.erase(found);
    }
    return apply(std::move(next), error);
}

bool FixtureScenePlacement::apply(Edits next, std::string* error) {
    if (next != history_[current_]) {
        history_.reserve(current_ + 2);
        if (!save(next, error)) {
            return false;
        }
        history_.resize(current_ + 1);
        history_.push_back(std::move(next));
        ++current_;
    }
    cancel();
    return true;
}

bool FixtureScenePlacement::undo(std::string* error) {
    if (!canUndo()) {
        return fail(error, "There is no fixture placement to undo.");
    }
    if (!save(history_[current_ - 1], error)) {
        return false;
    }
    --current_;
    cancel();
    return true;
}

bool FixtureScenePlacement::redo(std::string* error) {
    if (!canRedo()) {
        return fail(error, "There is no fixture placement to redo.");
    }
    if (!save(history_[current_ + 1], error)) {
        return false;
    }
    ++current_;
    cancel();
    return true;
}

bool FixtureScenePlacement::save(const Edits& next, std::string* error) {
    auto document = document_;
    document.nodes.assign(1, *std::ranges::find(document_.nodes, kFixtureMarkerId, &AuthoredSceneNode::id));
    std::set<std::string> folders;
    const auto collectFolders = [&](std::string_view folder) {
        while (!folder.empty() && folders.emplace(folder).second) {
            folder = parentFolder(folder);
        }
    };
    auto& node = document.nodes.front();
    node.transform = next.marker.transform;
    node.displayName = next.marker.displayName;
    node.enabled = next.marker.enabled;
    node.parentId = folderId(next.marker.categoryPath);
    collectFolders(next.marker.categoryPath);
    const auto markerOrder = node.siblingOrder;
    const auto markerMeshId = fixtureMeshId(kFixtureMarkerId);
    std::uint32_t siblingOrder = 0u;
    const auto nextOrder = [&] {
        if (siblingOrder == markerOrder) {
            ++siblingOrder;
        }
        return siblingOrder++;
    };
    for (const auto& copy : next.copies) {
        const auto original = std::ranges::find(document_.nodes, copy.id, &AuthoredSceneNode::id);
        auto instance = original == document_.nodes.end() ? AuthoredSceneNode{} : *original;
        instance.id = copy.id;
        instance.displayName = copy.placement.displayName;
        instance.enabled = copy.placement.enabled;
        instance.transform = copy.placement.transform;
        instance.parentId = folderId(copy.placement.categoryPath);
        instance.siblingOrder = nextOrder();
        instance.prefabInstance = PrefabInstanceBinding{kFixtureMarkerId, markerMeshId, copy.creationTransform};
        document.nodes.push_back(std::move(instance));
        collectFolders(copy.placement.categoryPath);
    }
    for (const std::string_view path : folders) {
        const auto id = folderId(path);
        const auto original = std::ranges::find(document_.nodes, id, &AuthoredSceneNode::id);
        auto folder = original == document_.nodes.end() ? AuthoredSceneNode{} : *original;
        folder.id = id;
        folder.displayName = folderName(path);
        folder.parentId = folderId(parentFolder(path));
        folder.siblingOrder = nextOrder();
        document.nodes.push_back(std::move(folder));
    }
    std::string contents;
    try {
        contents = serializeAuthoredSceneDocument(document);
    } catch (const std::exception& exception) {
        return fail(error, "Could not serialize the fixture scene: " + std::string(exception.what()));
    }
    using engine::files::ConditionalWriteResult;
    const auto saved = engine::files::writeTextFileIfUnchanged(path_, savedContents_, contents);
    if (saved == ConditionalWriteResult::Changed) {
        return fail(error, "The fixture scene changed on disk. Reopen it before editing.");
    }
    if (saved == ConditionalWriteResult::Busy) {
        return fail(error, "Another editor is saving the fixture scene. Try again.");
    }
    if (saved != ConditionalWriteResult::Saved) {
        return fail(error, "Could not save fixture placement to " + path_.generic_string());
    }
    savedContents_ = std::move(contents);
    return true;
}

} // namespace engine::fixture
