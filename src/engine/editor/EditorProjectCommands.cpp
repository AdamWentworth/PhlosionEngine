#include "engine/editor/EditorProjectCommands.h"

#include <algorithm>
#include <cmath>
#include <string_view>
#include <unordered_set>
#include <utility>

namespace engine::editor {
namespace {

const char* text(const char* value) { return value ? value : ""; }

bool validField(const EditorProjectCommandField& field) {
    if (!*text(field.id) || !*text(field.displayName)) {
        return false;
    }
    return field.kind == EditorProjectCommandFieldKind::Boolean ||
        (field.kind == EditorProjectCommandFieldKind::Float && std::isfinite(field.defaultFloat) &&
         std::isfinite(field.minimumFloat) && std::isfinite(field.maximumFloat) && field.minimumFloat <= field.maximumFloat &&
         std::isfinite(field.stepFloat) && field.stepFloat > 0);
}

std::optional<std::vector<ProjectCommandField>> copyFields(const EditorProjectCommand& input, bool clampDefaults) {
    if (input.fieldCount && !input.fields) return std::nullopt;
    std::vector<ProjectCommandField> fields;
    std::unordered_set<std::string_view> ids;
    for (std::size_t index = 0; index < input.fieldCount; ++index) {
        const auto& field = input.fields[index];
        if (!validField(field) || !ids.insert(field.id).second) return std::nullopt;
        const auto value = field.kind == EditorProjectCommandFieldKind::Float
            ? (clampDefaults ? std::clamp(field.defaultFloat, field.minimumFloat, field.maximumFloat) : field.defaultFloat)
            : 0.0f;
        fields.push_back({field.id, field.displayName, text(field.description), field.kind, field.defaultBoolean,
            value, field.minimumFloat, field.maximumFloat, field.stepFloat});
    }
    return fields;
}

} // namespace

std::vector<ProjectCommandDefinition> projectCommandCatalog(const IEditorProjectRuntime& runtime) {
    std::vector<ProjectCommandDefinition> commands;
    std::unordered_set<std::string> ids;
    const auto count = runtime.projectCommandCount();
    for (std::size_t index = 0; index < count; ++index) {
        const auto input = runtime.projectCommand(index);
        if (!*text(input.id) || !*text(input.displayName) || ids.contains(input.id)) continue;
        auto fields = copyFields(input, true);
        if (!fields) continue;
        ids.insert(input.id);
        commands.push_back({input.id, input.displayName, text(input.category), text(input.description),
            text(input.buttonLabel), text(input.confirmationText), input.confirmationRequired, std::move(*fields)});
    }
    return commands;
}

std::optional<std::vector<ProjectCommandField>> readActorFields(const IEditorProjectRuntime& runtime,
    const EditorSceneActorTools* tools, const char* actorId) {
    if (!tools || !tools->details) return std::vector<ProjectCommandField>{};
    const auto declaration = tools->details(&runtime, actorId);
    if (declaration.fieldCount > 32) return std::nullopt;
    return copyFields(declaration, false);
}

} // namespace engine::editor
