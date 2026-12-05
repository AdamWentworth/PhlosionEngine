#include "engine/editor/EditorProjectCommands.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>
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

ProjectCommandField copyField(const EditorProjectCommandField& field, bool clampDefault = false) {
    const auto value = field.kind == EditorProjectCommandFieldKind::Float
        ? (clampDefault ? std::clamp(field.defaultFloat, field.minimumFloat, field.maximumFloat) : field.defaultFloat)
        : 0.0f;
    return {field.id, field.displayName, text(field.description), field.kind, field.defaultBoolean,
        value, field.minimumFloat, field.maximumFloat, field.stepFloat};
}

std::optional<std::vector<ProjectCommandField>> copyFields(const EditorProjectCommand& input, bool clampDefaults) {
    if (input.fieldCount && !input.fields) return std::nullopt;
    std::vector<ProjectCommandField> fields;
    std::unordered_set<std::string_view> ids;
    for (std::size_t index = 0; index < input.fieldCount; ++index) {
        const auto& field = input.fields[index];
        if (!validField(field) || !ids.insert(field.id).second) return std::nullopt;
        fields.push_back(copyField(field, clampDefaults));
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

std::optional<ActorDetails> readActorDetails(const IEditorProjectRuntime& runtime,
    const EditorSceneActorTools* tools, EditorSceneInspectorFn inspector, const char* actorId) {
    ActorDetails result;
    if (inspector) {
        const auto declared = inspector(&runtime, actorId);
        if (declared.size > 4096 || (declared.size && !declared.data)) return std::nullopt;
        if (declared.size) {
            std::unordered_set<std::string_view> ids;
            result.fields.reserve(declared.size);
            for (std::size_t i = 0; i < declared.size; ++i) {
                const auto& item = declared.data[i];
                if (!*text(item.section) || !validField(item.field) || !ids.insert(item.field.id).second)
                    return std::nullopt;
                result.fields.push_back({copyField(item.field), item.section,
                    item.textValue ? std::optional<std::string>(item.textValue) : std::nullopt,
                    item.readOnly || item.textValue != nullptr});
            }
            return result;
        }
    }
    if (!tools || !tools->details) return result;
    const auto declaration = tools->details(&runtime, actorId);
    if (declaration.fieldCount > 32) return std::nullopt;
    auto fields = copyFields(declaration, false);
    if (!fields) return std::nullopt;
    result.category = text(declaration.category);
    for (auto& field : *fields) result.fields.push_back({std::move(field), {}, std::nullopt, false});
    return result;
}

ActorFieldEditResult editActorField(IEditorProjectRuntime& runtime, const EditorSceneActorTools* tools,
    EditorSceneInspectorFn inspector, const std::string& actorId, const std::string& fieldId,
    ActorFieldValue expected, ActorFieldValue value, bool apply) {
    if (!tools || !tools->setDetail) throw std::runtime_error("This project does not support saving Inspector fields.");
    const auto currentValue = [](const ProjectCommandField& field) -> ActorFieldValue {
        if (field.kind == EditorProjectCommandFieldKind::Boolean) return field.defaultBoolean;
        return field.defaultFloat;
    };
    const auto details = readActorDetails(runtime, tools, inspector, actorId.c_str());
    if (!details) throw std::runtime_error("The project returned invalid Inspector fields for " + actorId + ".");
    const auto field = std::ranges::find(details->fields, fieldId, &ProjectCommandField::id);
    if (field == details->fields.end()) throw std::runtime_error("Unknown Inspector field " + fieldId + " on " + actorId + ".");
    if (field->readOnly) throw std::runtime_error("This Inspector field is read-only.");
    const auto before = currentValue(*field);
    if (before.index() != expected.index() || before.index() != value.index()) {
        throw std::runtime_error("The expected and new values must match the Inspector field type.");
    }
    if (before != expected) throw std::runtime_error("The Inspector field changed. Inspect it again before editing.");
    EditorProjectCommandValue input{.id = fieldId.c_str()};
    if (const auto* number = std::get_if<float>(&value)) {
        if (!std::isfinite(*number) || *number < field->minimum || *number > field->maximum) {
            throw std::runtime_error("The new value is outside the Inspector field range.");
        }
        input.floatValue = *number;
    } else {
        input.booleanValue = std::get<bool>(value);
    }
    if (!apply || before == value) return {before, value};

    std::string error;
    if (!tools->setDetail(&runtime, actorId.c_str(), input, &error)) {
        throw std::runtime_error(error.empty() ? "The project rejected the Inspector field edit." : error);
    }
    const auto updated = readActorDetails(runtime, tools, inspector, actorId.c_str());
    if (updated) {
        const auto match = std::ranges::find(updated->fields, fieldId, &ProjectCommandField::id);
        if (match != updated->fields.end() && match->kind == field->kind) return {before, currentValue(*match)};
    }
    return {before, std::nullopt};
}

} // namespace engine::editor
