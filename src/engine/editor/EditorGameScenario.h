#pragma once

#include <string>

namespace engine::editor {

class IEditorProjectRuntime;
struct EditorProjectGamePreviewContext;

// Optional replacement for initializeGamePreview when costs differ by
// scenario. Qt calls this before selection on first use, on a change of
// scenario, and after invalidation. Repeated starts can reuse a ready preview.
using InitializeGameScenarioFn = bool (*)(IEditorProjectRuntime*, const char* id,
                                         const EditorProjectGamePreviewContext&, std::string* error);
inline constexpr char kInitializeGameScenarioSymbol[] = "phlosionInitializeGameScenarioV1";

} // namespace engine::editor
