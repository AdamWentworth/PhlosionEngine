#pragma once

#include <filesystem>
#include <optional>
#include <string_view>

namespace engine::files {

enum class ConditionalWriteResult { Saved, Changed, Busy, Failed };

// Compare the saved bytes while holding the writer lock. An empty optional
// expects an absent file. All writers to the document must use this operation
// to serialize their comparisons and replacements.
ConditionalWriteResult writeTextFileIfUnchanged(const std::filesystem::path& path,
    std::optional<std::string_view> expected, std::string_view contents) noexcept;

} // namespace engine::files
