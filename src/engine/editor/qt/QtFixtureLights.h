#pragma once

#include "engine/editor/EditorFixtureLights.h"

class QWidget;

namespace engine::editor::qt {

bool editFixtureLights(QWidget& owner, IEditorProjectRuntime& runtime, const EditorFixtureLightTools& tools,
                       std::span<const char* const> selection, std::vector<std::string>& select);

} // namespace engine::editor::qt
