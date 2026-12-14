#pragma once

#include "engine/editor/EditorSharedProperties.h"

class QWidget;

namespace engine::editor::qt {

struct PropertyTarget {
    std::string id, name;
    ActorDetails details;
};

bool editSharedProperties(QWidget& owner, IEditorProjectRuntime& runtime, const EditorSharedPropertyTools& tools,
                          std::span<const PropertyTarget> targets, std::string& error);

} // namespace engine::editor::qt
