#include "FixtureCookedScene.h"

#include "engine/core/AtomicFile.h"

namespace engine::fixture {

bool writeCookedFixture(const FixtureBundle& bundle,
                        const std::filesystem::path& output,
                        std::string* error) {
    const auto write = [&](const std::string& name, std::span<const std::uint8_t> bytes) {
        const auto path = output / name;
        if (engine::files::atomicWrite(path, bytes)) {
            return true;
        }
        if (error) {
            *error = "Could not write cooked fixture resource " + path.generic_string();
        }
        return false;
    };

    // Marker-only recooks share the same loose dependencies. Publish the new scene last.
    if (bundle.dependencyPresent && !write(bundle.dependencyVirtualPath, fixtureDependencyBytes())) {
        return false;
    }
    for (const auto& mesh : bundle.meshes) {
        if (!write(mesh.virtualPath, mesh.bytes)) {
            return false;
        }
    }
    return write(bundle.virtualPath, bundle.archiveBytes);
}

} // namespace engine::fixture
