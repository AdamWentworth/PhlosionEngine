#include "engine/editor/EditorProjectPlugin.h"

#include <stdexcept>

namespace {

using namespace engine::editor;

class RejectedRuntime final : public IEditorProjectRuntime {
public:
    bool open(const EditorProjectOpenContext&, std::string*) override { return true; }
    void prewarm(IRenderBackend&, const EditorProjectCameraContext&) override {
        throw std::runtime_error("The replacement fixture failed renderer prewarm.");
    }
    void update(float) override {}
    void render(const EditorProjectRenderContext&) override {}
    EditorProjectStats stats() const override { return {}; }
    const char* status() const noexcept override { return ""; }
};

const EditorProjectPluginContract contract{
    kEditorProjectPluginAbiVersion,
    sizeof(EditorProjectPluginContract),
    kEditorProjectPluginLayoutFingerprint,
    PHLOSION_EDITOR_BUILD_CONFIGURATION,
    kEditorProjectPluginCompilerAbi,
    []() -> IEditorProjectRuntime* { return new RejectedRuntime; },
    [](IEditorProjectRuntime* runtime) { delete runtime; }
};

} // namespace

PHLOSION_EDITOR_PROJECT_EXPORT const engine::editor::EditorProjectPluginContract*
phlosionEditorProjectPluginContract() {
    return &contract;
}
