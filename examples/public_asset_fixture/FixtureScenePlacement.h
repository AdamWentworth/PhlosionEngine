#pragma once

#include "engine/assets/phlosion/PhlosionAuthoredScene.h"

#include <filesystem>
#include <string_view>

namespace engine::fixture {

// The fixture authors one placement through the project scene document.
class FixtureScenePlacement {
public:
    using Translation = std::array<float, 3>;

    bool open(std::filesystem::path path,
              std::string_view sceneId,
              std::string_view environmentId,
              std::uint32_t markerIndex,
              std::string* error);

    bool editable() const noexcept { return !path_.empty(); }
    Translation translation() const noexcept { return preview_.value_or(history_[current_]); }
    bool hasOverride() const noexcept { return translation() != Translation{}; }
    bool preview(const Translation& translation, std::string* error);
    void cancel() noexcept { preview_.reset(); }
    bool commit(std::string* error);
    bool canUndo() const noexcept { return current_ > 0; }
    bool canRedo() const noexcept { return current_ + 1 < history_.size(); }
    bool undo(std::string* error);
    bool redo(std::string* error);

private:
    bool save(const Translation& translation, std::string* error) const;

    std::filesystem::path path_;
    engine::assets::phlosion::AuthoredSceneDocument document_;
    std::vector<Translation> history_{Translation{}};
    std::size_t current_ = 0;
    std::optional<Translation> preview_;
};

} // namespace engine::fixture
