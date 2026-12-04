#pragma once
#include <vulkan/vulkan.h>
#include <array>
#include <cstdint>
#include <cstring>
#include <istream>
#include <ostream>
#include <span>
#include <vector>

namespace engine::render::vulkan_backend {
// Composed world/character programs now exceed 256 MiB. Keep disk input bounded
// without silently preventing updated production pipelines from being retained.
inline constexpr std::size_t kMaxPipelineCacheBytes = 512u * 1024u * 1024u;
inline constexpr std::uint64_t kPipelineCacheFileVersion = 0x50484c4f564b0001ull;
using PipelineCacheFileHeader = std::array<std::uint64_t,4>;
inline std::uint64_t pipelineCacheChecksum(std::span<const std::uint8_t> data) {
    std::uint64_t hash=14695981039346656037ull;
    for(auto byte:data) hash=(hash^byte)*1099511628211ull;
    return hash;
}
inline bool compatiblePipelineCache(std::span<const std::uint8_t> data,const VkPhysicalDeviceProperties& device) {
    if(data.size()<sizeof(VkPipelineCacheHeaderVersionOne)||data.size()>kMaxPipelineCacheBytes) return false;
    VkPipelineCacheHeaderVersionOne header{};std::memcpy(&header,data.data(),sizeof(header));
    return header.headerSize==sizeof(header)&&header.headerVersion==VK_PIPELINE_CACHE_HEADER_VERSION_ONE&&
        header.vendorID==device.vendorID&&header.deviceID==device.deviceID&&
        std::memcmp(header.pipelineCacheUUID,device.pipelineCacheUUID,VK_UUID_SIZE)==0;
}
inline std::vector<std::uint8_t> readPipelineCacheFile(std::istream& input,
    const VkPhysicalDeviceProperties& device) {
    PipelineCacheFileHeader header{};
    input.seekg(0, std::ios::end);
    const auto size = input.tellg();
    if (size < static_cast<std::streamoff>(sizeof(header) + sizeof(VkPipelineCacheHeaderVersionOne)) ||
        size > static_cast<std::streamoff>(sizeof(header) + kMaxPipelineCacheBytes)) return {};
    const auto payloadBytes = static_cast<std::size_t>(size) - sizeof(header);
    input.seekg(0);
    if (!input.read(reinterpret_cast<char*>(header.data()), sizeof(header)) ||
        header[0] != kPipelineCacheFileVersion || header[1] != device.driverVersion || header[2] != payloadBytes) return {};

    std::vector<std::uint8_t> data(payloadBytes);
    if (!input.read(reinterpret_cast<char*>(data.data()), static_cast<std::streamsize>(data.size())) ||
        !compatiblePipelineCache(data, device) || header[3] != pipelineCacheChecksum(data)) return {};
    return data;
}

inline bool writePipelineCacheFile(std::ostream& output, std::span<const std::uint8_t> data,
    const VkPhysicalDeviceProperties& device) {
    if (!compatiblePipelineCache(data, device)) return false;
    const PipelineCacheFileHeader header{kPipelineCacheFileVersion, device.driverVersion, data.size(), pipelineCacheChecksum(data)};
    output.write(reinterpret_cast<const char*>(header.data()), sizeof(header));
    return static_cast<bool>(output.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size())));
}

} // namespace engine::render::vulkan_backend
