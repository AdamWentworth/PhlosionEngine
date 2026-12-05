#pragma once

#include <cstdint>

namespace engine::render {

struct D3D12ShaderPreparationCounts {
    std::uint64_t preparedHits = 0;
    std::uint64_t writableHits = 0;
    std::uint64_t sourceCompileAttempts = 0;

    D3D12ShaderPreparationCounts since(const D3D12ShaderPreparationCounts& baseline) const {
        return {preparedHits - baseline.preparedHits, writableHits - baseline.writableHits,
                sourceCompileAttempts - baseline.sourceCompileAttempts};
    }
};

#ifdef _WIN32
D3D12ShaderPreparationCounts d3d12ShaderPreparationCounts();
#endif

} // namespace engine::render
