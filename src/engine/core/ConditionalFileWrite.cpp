#include "engine/core/ConditionalFileWrite.h"

#include "engine/core/AtomicFile.h"

#include <iterator>
#include <stdexcept>

#ifndef _WIN32
#include <cerrno>
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#endif

namespace engine::files {
namespace {

enum class FileLockState { Acquired, Busy, Failed };

class FileWriteLock {
public:
    explicit FileWriteLock(const std::filesystem::path& path) {
#ifdef _WIN32
        handle_ = CreateFileW(path.c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                             nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (handle_ == INVALID_HANDLE_VALUE) {
            state_ = GetLastError() == ERROR_SHARING_VIOLATION ? FileLockState::Busy : FileLockState::Failed;
            return;
        }
        if (LockFileEx(handle_, LOCKFILE_EXCLUSIVE_LOCK | LOCKFILE_FAIL_IMMEDIATELY, 0, 1, 0, &range_)) {
            state_ = FileLockState::Acquired;
        } else if (GetLastError() == ERROR_LOCK_VIOLATION) {
            state_ = FileLockState::Busy;
        }
#else
        descriptor_ = open(path.c_str(), O_WRONLY | O_CREAT | O_CLOEXEC, 0600);
        if (descriptor_ < 0) {
            return;
        }
        if (flock(descriptor_, LOCK_EX | LOCK_NB) == 0) {
            state_ = FileLockState::Acquired;
        } else if (errno == EWOULDBLOCK || errno == EAGAIN) {
            state_ = FileLockState::Busy;
        }
#endif
    }

    ~FileWriteLock() {
#ifdef _WIN32
        if (state_ == FileLockState::Acquired) {
            UnlockFileEx(handle_, 0, 1, 0, &range_);
        }
        if (handle_ != INVALID_HANDLE_VALUE) {
            CloseHandle(handle_);
        }
#else
        if (descriptor_ >= 0) {
            close(descriptor_);
        }
#endif
    }

    FileWriteLock(const FileWriteLock&) = delete;
    FileWriteLock& operator=(const FileWriteLock&) = delete;

    FileLockState state() const noexcept { return state_; }

private:
    FileLockState state_ = FileLockState::Failed;
#ifdef _WIN32
    HANDLE handle_ = INVALID_HANDLE_VALUE;
    OVERLAPPED range_{};
#else
    int descriptor_ = -1;
#endif
};

std::optional<std::string> readCurrentText(const std::filesystem::path& path) {
    if (!std::filesystem::exists(path)) {
        return std::nullopt;
    }
    if (!std::filesystem::is_regular_file(path)) {
        throw std::runtime_error("The document path is not a regular file.");
    }
    std::ifstream stream(path, std::ios::binary);
    if (!stream) {
        throw std::runtime_error("Could not open the document for comparison.");
    }
    std::string contents{std::istreambuf_iterator<char>(stream), {}};
    if (stream.bad()) {
        throw std::runtime_error("Could not read the document for comparison.");
    }
    return contents;
}

} // namespace

ConditionalWriteResult writeTextFileIfUnchanged(const std::filesystem::path& path,
    std::optional<std::string_view> expected, std::string_view contents) noexcept {
    try {
        if (!path.has_filename()) {
            return ConditionalWriteResult::Failed;
        }
        const auto destination = std::filesystem::absolute(path);
        const auto directory = destination.parent_path() / ".phlosion" / "write-locks";
        std::filesystem::create_directories(directory);
        // The lock file remains in place so all writers use the same OS file.
        const FileWriteLock lock(directory / destination.filename());
        if (lock.state() != FileLockState::Acquired) {
            return lock.state() == FileLockState::Busy ? ConditionalWriteResult::Busy : ConditionalWriteResult::Failed;
        }
        if (readCurrentText(destination) != expected) {
            return ConditionalWriteResult::Changed;
        }
        const auto* bytes = reinterpret_cast<const std::uint8_t*>(contents.data());
        return atomicWrite(destination, {bytes, contents.size()}) ? ConditionalWriteResult::Saved : ConditionalWriteResult::Failed;
    } catch (...) {
        return ConditionalWriteResult::Failed;
    }
}

} // namespace engine::files
