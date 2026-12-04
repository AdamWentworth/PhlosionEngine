#pragma once

#include <cstdint>
#include <string>

namespace engine::editor {

class IEditorProjectRuntime;

struct EditorAssetPartImage {
    const std::uint8_t* rgba8 = nullptr;
    int width = 0;
    int height = 0;
};

// Optional read-only model inspection. The JSON array contains name, type,
// optional detail and path, and an optional image_key on each part. Image
// storage is tightly packed RGBA8, borrowed until the next runtime call.
inline constexpr char kDescribeEditorAssetPartsSymbol[] = "phlosionDescribeEditorAssetPartsV1";
inline constexpr char kEditorAssetPartImageSymbol[] = "phlosionEditorAssetPartImageV1";
using DescribeEditorAssetPartsFn = bool (*)(const IEditorProjectRuntime*, const char*, std::string*);
using EditorAssetPartImageFn = EditorAssetPartImage (*)(const IEditorProjectRuntime*, const char*, const char*);

} // namespace engine::editor
