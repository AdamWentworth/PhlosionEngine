#pragma once

#include "FixtureData.h"

#include <filesystem>

namespace engine::fixture {

bool writeCookedFixture(const FixtureBundle& bundle,
                        const std::filesystem::path& output,
                        std::string* error = nullptr);

} // namespace engine::fixture
