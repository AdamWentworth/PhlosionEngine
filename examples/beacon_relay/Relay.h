#pragma once

#include "engine/assets/phlosion/PhlosionAuthoredScene.h"
#include "engine/assets/phlosion/PhlosionMeshAsset.h"
#include "engine/input/InputEvent.h"
#include "engine/render/RenderBackendTypes.h"

#include <glm/glm.hpp>

#include <array>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

class IRenderBackend;

namespace relay {

namespace assets = engine::assets::phlosion;
inline constexpr char kSceneId[] = "relay/arena";
inline constexpr char kEnvironmentId[] = "relay/field";
inline constexpr char kBeaconId[] = "relay/beacon";
inline constexpr char kLayoutPath[] = "scenes/relay.scene.json";
inline constexpr char kPrefabPath[] = "beacon.phlo";
inline constexpr char kMeshPath[] = "beacon.phmesh";
inline constexpr char kArchivePath[] = "relay.phscene";
inline constexpr float kArenaLimit = 5.4f;
inline constexpr std::array kNodeIds{"relay/spawn", "relay/beacon-one", "relay/beacon-two", "relay/beacon-three", "relay/gate"};

using Layout = assets::AuthoredSceneDocument;
using Transform = assets::AuthoredSceneTransform;

struct Content {
    Layout layout;
    std::vector<engine::render::backend::WorldMeshVertex> beaconVertices;
    std::vector<std::uint32_t> beaconIndices;
    std::string geometryKey;
};

bool validateLayout(const Layout& layout, std::string* error);
Layout parseLayout(std::string_view source);
std::string readText(const std::filesystem::path& root, const std::string& path);
std::vector<std::uint8_t> readBeaconMesh(const std::filesystem::path& contentRoot);
Content openEditorContent(const std::filesystem::path& root, std::string_view layoutText);
Content openCookedContent(const std::filesystem::path& root);
glm::vec2 position(const Layout& layout, std::size_t index);
glm::mat4 gameViewProjection(int width, int height);

class Run {
public:
    void restart(const Layout& layout);
    void input(const InputEvent& event, const Layout& layout);
    void clearInput();
    void step(const Layout& layout, float deltaSeconds);
    glm::vec2 player() const { return player_; }
    std::size_t linked() const { return linked_; }
    bool complete() const { return complete_; }
    float elapsed() const { return elapsed_; }

private:
    std::array<bool, static_cast<std::size_t>(InputEvent::Key::Down) + 1> keys_{};
    glm::vec2 player_{};
    std::size_t linked_ = 0;
    bool complete_ = false;
    float elapsed_ = 0.0f;
};

void draw(IRenderBackend& renderer, const Content& content, const Layout& layout, const Run* run,
          const glm::mat4& viewProjection, int width, int height);

} // namespace relay
