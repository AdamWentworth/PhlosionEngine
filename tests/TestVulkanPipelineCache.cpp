#include "engine/render/vulkan/VulkanPipelineCacheData.h"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>

using namespace engine::render::vulkan_backend;

void check(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}

int main() try {
    VkPhysicalDeviceProperties device{};
    device.vendorID = 4318;
    device.deviceID = 42;
    device.driverVersion = 7;
    device.pipelineCacheUUID[0] = 3;
    VkPipelineCacheHeaderVersionOne header{sizeof(VkPipelineCacheHeaderVersionOne), VK_PIPELINE_CACHE_HEADER_VERSION_ONE, 4318, 42, {3}};
    std::vector<std::uint8_t> data(sizeof(header) + 128, 23);
    std::memcpy(data.data(), &header, sizeof(header));
    std::ostringstream buffer(std::ios::binary);
    check(writePipelineCacheFile(buffer, data, device), "Valid cache could not be written");
    const auto file = std::move(buffer).str();
    const auto read = [](std::string bytes, const auto& properties) {
        std::istringstream input(std::move(bytes), std::ios::binary);
        return readPipelineCacheFile(input, properties);
    };
    const PipelineCacheFileHeader expected{kPipelineCacheFileVersion, device.driverVersion, data.size(), pipelineCacheChecksum(data)};
    check(file.size() == sizeof(expected) + data.size() && !std::memcmp(file.data(), expected.data(), sizeof(expected)),
        "The on-disk cache header changed");
    check(read(file, device) == data, "Round-trip cache changed");
    for (std::size_t size : {0u, 7u, 31u, 32u, 64u}) {
        check(read(file.substr(0, size), device).empty(), "Truncated cache accepted");
    }
    check(read(file + 'a', device).empty(), "Trailing cache data accepted");
    auto corrupt = file;
    corrupt.back() ^= 1;
    check(read(corrupt, device).empty(), "Corrupt payload reached driver");
    corrupt = file;
    corrupt[0] ^= 1;
    check(read(corrupt, device).empty(), "Unknown file version accepted");
    auto other = device;
    ++other.driverVersion;
    check(read(file, other).empty(), "Different driver accepted");
    other = device;
    ++other.deviceID;
    check(read(file, other).empty(), "Different GPU accepted");
    other = device;
    ++other.vendorID;
    check(read(file, other).empty(), "Different vendor accepted");
    other = device;
    ++other.pipelineCacheUUID[0];
    check(read(file, other).empty(), "Different cache UUID accepted");

    // Composed shader caches exceeded the previous 256 MiB disk limit.
    const auto temp = std::filesystem::temp_directory_path() /
        ("phlosion-vulkan-cache-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    struct Cleanup {
        const std::filesystem::path& path;
        ~Cleanup() { std::error_code error; std::filesystem::remove(path, error); }
    } cleanup{temp};
    {
        auto large = data;
        large.resize(257u * 1024u * 1024u, 23);
        std::ofstream output(temp, std::ios::binary);
        check(writePipelineCacheFile(output, large, device), "Production-sized cache could not be written");
        output.close();
        check(static_cast<bool>(output), "Production-sized cache could not be closed");
    }
    std::ifstream input(temp, std::ios::binary);
    const auto large = readPipelineCacheFile(input, device);
    check(large.size() == 257u * 1024u * 1024u && large.back() == 23, "Production-sized cache could not be restored");
    header.headerSize = 0;
    std::memcpy(data.data(), &header, sizeof(header));
    std::ostringstream invalid(std::ios::binary);
    check(!writePipelineCacheFile(invalid, data, device), "Invalid native header accepted");
    std::cout << "PASS pipeline cache payload integrity, version, truncation and device/driver compatibility\n";
    return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
