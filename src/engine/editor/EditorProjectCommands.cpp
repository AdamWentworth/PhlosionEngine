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

} // namespace

std::vector<ProjectCommandDefinition> projectCommandCatalog(const IEditorProjectRuntime& runtime) {
    std::vector<ProjectCommandDefinition> commands;
    std::unordered_set<std::string> ids;
    const auto count = runtime.projectCommandCount();
    for (std::size_t index = 0; index < count; ++index) {
        const auto input = runtime.projectCommand(index);
        if (!*text(input.id) || !*text(input.displayName) || (input.fieldCount && !input.fields) || ids.contains(input.id)) {
            continue;
        }
        ProjectCommandDefinition command{input.id, input.displayName, text(input.category), text(input.description),
            text(input.buttonLabel), text(input.confirmationText), input.confirmationRequired, {}};
        std::unordered_set<std::string_view> fieldIds;
        for (std::size_t fieldIndex = 0; fieldIndex < input.fieldCount; ++fieldIndex) {
            const auto& field = input.fields[fieldIndex];
            if (!validField(field) || !fieldIds.insert(field.id).second) {
                break;
            }
            const auto value = field.kind == EditorProjectCommandFieldKind::Float
                ? std::clamp(field.defaultFloat, field.minimumFloat, field.maximumFloat) : 0.0f;
            command.fields.push_back({field.id, field.displayName, text(field.description), field.kind, field.defaultBoolean,
                value, field.minimumFloat, field.maximumFloat, field.stepFloat});
        }
        if (command.fields.size() == input.fieldCount) {
            ids.insert(command.id);
            commands.push_back(std::move(command));
        }
    }
    return commands;
}

} // namespace engine::editor
