#pragma once

#include "FixtureData.h"

#include <filesystem>
#include <string_view>

namespace engine::fixture {

// The fixture authors its marker through the project scene document.
class FixtureScenePlacement {
public:
    using Transform = engine::assets::phlosion::AuthoredSceneTransform;
    struct MarkerEdit {
        std::string_view id;
        Transform transform;
        bool enabled;
    };

    bool open(std::filesystem::path path,
              std::string_view sceneId,
              std::string_view environmentId,
              std::uint32_t markerIndex,
              std::string* error);

    bool editable() const noexcept { return !path_.empty(); }
    const FixtureMarkerPlacement& state() const noexcept { return edits().marker; }
    const std::vector<FixtureMarkerCopy>& copies() const noexcept { return edits().copies; }
    const FixtureMarkerPlacement* find(std::string_view id) const noexcept;
    const Transform* resetTarget(std::string_view id) const noexcept;
    const Transform& transform() const noexcept { return state().transform; }
    bool hasOverride() const noexcept { return transform() != Transform{}; }
    bool hasCookedOverrides() const noexcept {
        return !copies().empty() || hasOverride() || !state().enabled
            || state().displayName != kFixtureMarkerDisplayName;
    }
    bool preview(const Transform& transform, std::string* error) { return preview(transform, state().enabled, error); }
    bool preview(const Transform& transform, bool enabled, std::string* error) {
        return preview(kFixtureMarkerId, transform, enabled, error);
    }
    bool preview(std::string_view id, const Transform& transform, bool enabled, std::string* error);
    bool previewTransforms(std::span<const MarkerEdit> changes, std::string* error);
    bool applyTransforms(std::span<const MarkerEdit> changes, std::string* error);
    bool rename(std::string_view name, std::string* error) { return rename(kFixtureMarkerId, name, error); }
    bool rename(std::string_view id, std::string_view name, std::string* error);
    bool reparent(std::string_view id, std::string_view folder, std::string* error);
    bool addMarker(std::string* createdId, std::string* error,
                   std::optional<std::array<float, 3>> offset = std::nullopt);
    bool duplicate(std::string_view id, std::string* createdId, std::string* error);
    bool remove(std::string_view id, std::string* error) { return remove({&id, 1}, error); }
    bool remove(std::span<const std::string_view> ids, std::string* error);
    bool previewing(std::string_view id) const noexcept { return preview_ && previewId_ == id; }
    void cancel() noexcept { preview_.reset(); }
    bool commit(std::string* error);
    bool canUndo() const noexcept { return current_ > 0; }
    bool canRedo() const noexcept { return current_ + 1 < history_.size(); }
    bool undo(std::string* error);
    bool redo(std::string* error);

private:
    struct Edits {
        FixtureMarkerPlacement marker;
        std::vector<FixtureMarkerCopy> copies;

        bool operator==(const Edits&) const = default;
    };

    const Edits& edits() const noexcept { return preview_ ? *preview_ : history_[current_]; }
    static FixtureMarkerPlacement* find(Edits& edits, std::string_view id) noexcept;
    bool stageTransform(Edits& edits, const MarkerEdit& change, std::string* error) const;
    std::optional<Edits> stageTransforms(std::span<const MarkerEdit> changes, std::string* error) const;
    bool addCopy(FixtureMarkerPlacement placement, std::string* createdId, std::string* error);
    bool apply(Edits next, std::string* error);
    bool save(const Edits& next, std::string* error);

    std::filesystem::path path_;
    std::optional<std::string> savedContents_;
    engine::assets::phlosion::AuthoredSceneDocument document_;
    std::vector<Edits> history_{Edits{}};
    std::size_t current_ = 0;
    std::size_t nextCopyNumber_ = 1;
    std::optional<Edits> preview_;
    std::string previewId_;
};

} // namespace engine::fixture
