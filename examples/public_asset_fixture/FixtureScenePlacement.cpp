#include "FixtureScenePlacement.h"

#include "FixtureData.h"
#include "engine/core/AtomicFile.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <sstream>
#include <utility>

namespace engine::fixture {
namespace {

using namespace engine::assets::phlosion;

constexpr char kCoordinateSystem[] = "fixture_world";
constexpr char kTargetKind[] = "fixture_mesh";
constexpr AuthoredSceneTransform kSourceTransform{};

bool fail(std::string* error, std::string message) {
    if (error) {
        *error = std::move(message);
    }
    return false;
}

bool translationOnly(const AuthoredSceneTransform& transform) {
    return transform.rotationDegrees == kSourceTransform.rotationDegrees
        && transform.scale == kSourceTransform.scale;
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
    Translation initial{};
    if (!path.empty()) {
        std::error_code statusError;
        const bool exists = std::filesystem::exists(path, statusError);
        if (statusError) {
            return fail(error, "Could not inspect the fixture scene document: " + statusError.message());
        }
        if (exists) {
            std::ifstream file(path, std::ios::binary);
            if (!file) {
                return fail(error, "Could not open the fixture scene document: " + path.generic_string());
            }
            std::ostringstream contents;
            contents << file.rdbuf();
            if (!parseAuthoredSceneDocument(contents.str(), document, error)) {
                return false;
            }
            if (document.sceneId != sceneId || document.baseEnvironmentAssetId != environmentId
                || document.coordinateSystem != kCoordinateSystem || document.nodes.size() != 1) {
                return fail(error, "The authored scene does not match this fixture.");
            }
            const auto& node = document.nodes.front();
            if (node.id != kFixtureMarkerId || !node.enabled || !node.transform
                || !translationOnly(*node.transform) || !node.importedSource
                || node.importedSource->targetKind != kTargetKind
                || node.importedSource->logicalName != kFixtureMarkerId
                || node.importedSource->recordIndex != markerIndex
                || !translationOnly(node.importedSource->expectedSourceTransform)
                || node.importedSource->expectedSourceTransform.translation != kSourceTransform.translation) {
                return fail(error, "The authored scene does not contain the fixture marker placement.");
            }
            initial = node.transform->translation;
        } else {
            AuthoredSceneNode marker;
            marker.id = kFixtureMarkerId;
            marker.displayName = "Marker";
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
    document_ = std::move(document);
    history_.assign(1, initial);
    current_ = 0;
    cancel();
    return true;
}

bool FixtureScenePlacement::preview(const Translation& translation, std::string* error) {
    if (!editable() || !std::ranges::all_of(translation, [](float value) { return std::isfinite(value); })) {
        return fail(error, "The fixture marker requires an editable scene and a finite translation.");
    }
    preview_ = translation;
    return true;
}

bool FixtureScenePlacement::commit(std::string* error) {
    if (!preview_) {
        return fail(error, "There is no fixture placement to commit.");
    }
    const auto next = *preview_;
    if (next != history_[current_]) {
        history_.reserve(current_ + 2);
        if (!save(next, error)) {
            return false;
        }
        history_.resize(current_ + 1);
        history_.push_back(next);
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

bool FixtureScenePlacement::save(const Translation& translation, std::string* error) const {
    auto document = document_;
    document.nodes.front().transform->translation = translation;
    const std::string contents = serializeAuthoredSceneDocument(document);
    if (!engine::files::atomicWrite(path_, {
            reinterpret_cast<const std::uint8_t*>(contents.data()), contents.size()})) {
        return fail(error, "Could not save fixture placement to " + path_.generic_string());
    }
    return true;
}

} // namespace engine::fixture
