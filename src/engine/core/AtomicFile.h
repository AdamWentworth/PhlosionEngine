#pragma once

#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <span>
#include <string>
#include <thread>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace engine::files {

inline bool atomicWrite(const std::filesystem::path& path,
                        std::span<const std::uint8_t> bytes) noexcept {
    std::filesystem::path temporary;
    try {
        std::error_code error;
        std::filesystem::create_directories(path.parent_path(), error);
        if (error) {
            return false;
        }

        static std::atomic_uint64_t serial{0};
        auto suffix = std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())
            + "-" + std::to_string(serial.fetch_add(1));
#ifdef _WIN32
        suffix += "-" + std::to_string(GetCurrentProcessId());
#endif
        temporary = path;
        temporary += "." + suffix + ".tmp";
        std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
        output.write(reinterpret_cast<const char*>(bytes.data()),
                     static_cast<std::streamsize>(bytes.size()));
        output.close();
        if (!output) {
            std::filesystem::remove(temporary, error);
            return false;
        }

#ifdef _WIN32
        static std::mutex replacementMutex;
        std::lock_guard replacement(replacementMutex);
        const auto replace = [&] {
            return MoveFileExW(temporary.c_str(), path.c_str(),
                               MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
        };
        bool replaced = replace();
        for (unsigned attempt = 0; !replaced && attempt < 8; ++attempt) {
            const auto reason = GetLastError();
            if (reason != ERROR_SHARING_VIOLATION && reason != ERROR_ACCESS_DENIED) {
                break;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
            replaced = replace();
        }
#else
        std::filesystem::rename(temporary, path, error);
        const bool replaced = !error;
#endif
        if (!replaced) {
            std::filesystem::remove(temporary, error);
        }
        return replaced;
    } catch (...) {
        std::error_code error;
        if (!temporary.empty()) {
            std::filesystem::remove(temporary, error);
        }
        return false;
    }
}

} // namespace engine::files
