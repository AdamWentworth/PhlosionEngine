#pragma once

#include "engine/assets/phlosion/PhlosionAuthoredScene.h"

#include <filesystem>
#include <string_view>

namespace engine::fixture {

// The fixture authors one placement through the project scene document.
class FixtureScenePlacement {
public:
    using Transform = engine::assets::phlosion::AuthoredSceneTransform;

    bool open(std::filesystem::path path,
              std::string_view sceneId,
              std::string_view environmentId,
              std::uint32_t markerIndex,
              std::string* error);

    bool editable() const noexcept { return !path_.empty(); }
    const Transform& transform() const noexcept { return preview_ ? *preview_ : history_[current_]; }
    bool hasOverride() const noexcept { return transform() != Transform{}; }
    bool preview(const Transform& transform, std::string* error);
    void cancel() noexcept { preview_.reset(); }
    bool commit(std::string* error);
    bool canUndo() const noexcept { return current_ > 0; }
    bool canRedo() const noexcept { return current_ + 1 < history_.size(); }
    bool undo(std::string* error);
    bool redo(std::string* error);

private:
    bool save(const Transform& transform, std::string* error) const;

    std::filesystem::path path_;
    engine::assets::phlosion::AuthoredSceneDocument document_;
    std::vector<Transform> history_{Transform{}};
    std::size_t current_ = 0;
    std::optional<Transform> preview_;
};

} // namespace engine::fixture
