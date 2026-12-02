#pragma once

#include "engine/editor/EditorProjectPlugin.h"

#include <filesystem>
#include <memory>
#include <string>

namespace engine::editor {

class DynamicLibrary;
using EditorProjectRuntimePtr = std::unique_ptr<IEditorProjectRuntime, DestroyEditorProjectRuntimeFn>;

bool validateEditorProjectPluginContract(
    const EditorProjectPluginContract* contract,
    const char* expectedBuildConfiguration,
    std::string& outError);

// Keep the module alive until the returned runtime has been destroyed.
EditorProjectRuntimePtr createEditorProjectRuntime(DynamicLibrary& module, const std::filesystem::path& path,
                                                  const char* buildConfiguration);

} // namespace engine::editor
