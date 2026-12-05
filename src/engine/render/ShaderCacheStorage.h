#pragma once
#include "engine/core/AtomicFile.h"
#include "engine/core/Environment.h"
#include "engine/core/Paths.h"
#include <array>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <span>
#include <sstream>
#include <mutex>
#include <utility>
#include <vector>

namespace engine::render::shader_cache {
inline std::uint64_t hashBytes(std::span<const std::uint8_t> bytes, std::uint64_t hash=14695981039346656037ull) {
    for (auto b:bytes) hash=(hash^b)*1099511628211ull;
    return hash;
}
struct Key {
    std::uint64_t value=14695981039346656037ull;
    void bytes(const void* data,std::size_t size) {
        const auto count=static_cast<std::uint64_t>(size);
        value=hashBytes({reinterpret_cast<const std::uint8_t*>(&count),sizeof(count)},value);
        if (size) value=hashBytes({static_cast<const std::uint8_t*>(data),size},value);
    }
    template<class T> void field(const T& v) { bytes(&v,sizeof(v)); }
    void text(std::string_view s) { bytes(s.data(),s.size()); }
};
inline std::string name(std::uint64_t key) {
    std::ostringstream out;out<<std::hex<<std::setw(16)<<std::setfill('0')<<key;return out.str();
}
inline std::filesystem::path writableRoot() {
    if (auto root=engine::env::get("PHLOSION_SHADER_CACHE_DIR");root&&!root->empty()) return *root;
#ifdef _WIN32
    if (auto root=engine::env::get("LOCALAPPDATA");root&&!root->empty()) return std::filesystem::path(*root)/"Phlosion"/"ShaderCache";
#else
    if (auto root=engine::env::get("XDG_CACHE_HOME");root&&!root->empty()) return std::filesystem::path(*root)/"phlosion"/"shaders";
    if (auto root=engine::env::get("HOME");root&&!root->empty()) return std::filesystem::path(*root)/".cache"/"phlosion"/"shaders";
#endif
    return std::filesystem::path(engine::paths::data("cache/shaders"));
}
// The editor owns one project at a time. Preparation workers consult the same
// project directory while the workspace and its renderers are alive.
class ProjectPackageScope {
public:
    explicit ProjectPackageScope(const std::filesystem::path& projectDirectory) {
        auto package = projectDirectory / ".phlosion" / "shaders";
        std::lock_guard lock(mutex_);
        previous_ = std::exchange(active_, std::move(package));
    }

    ~ProjectPackageScope() {
        std::lock_guard lock(mutex_);
        active_ = std::move(previous_);
    }

    ProjectPackageScope(const ProjectPackageScope&) = delete;
    ProjectPackageScope& operator=(const ProjectPackageScope&) = delete;

    static std::filesystem::path current() {
        std::lock_guard lock(mutex_);
        return active_;
    }

private:
    inline static std::mutex mutex_;
    inline static std::filesystem::path active_;
    std::filesystem::path previous_;
};

inline std::filesystem::path preparedRoot() {
    if (auto root = engine::env::get("PHLOSION_PREPARED_SHADER_DIR")) return *root;
    if (auto project = ProjectPackageScope::current(); !project.empty()) return project;
    return std::filesystem::path(engine::paths::data(".phlosion/shaders"));
}
using engine::files::atomicWrite;
inline constexpr std::uint64_t magic=0x3250485348434143ull;
inline constexpr std::uint64_t version=1;
inline constexpr std::size_t maxShaderBytes=16u*1024u*1024u;
using Header=std::array<std::uint64_t,6>;
inline std::vector<std::uint8_t> encode(std::uint64_t kind,std::uint64_t key,std::span<const std::uint8_t> payload) {
    Header header{magic,version,kind,key,payload.size(),hashBytes(payload)};
    std::vector<std::uint8_t> file(sizeof(header)+payload.size());
    std::memcpy(file.data(),header.data(),sizeof(header));
    std::memcpy(file.data()+sizeof(header),payload.data(),payload.size());return file;
}
inline std::span<const std::uint8_t> decode(std::span<const std::uint8_t> file,std::uint64_t kind,std::uint64_t key,std::size_t maximum) {
    if(file.size()<sizeof(Header)||file.size()-sizeof(Header)>maximum)return {};
    Header h{};std::memcpy(h.data(),file.data(),sizeof(h));
    const auto payload=file.subspan(sizeof(h));
    if(h[0]!=magic||h[1]!=version||h[2]!=kind||h[3]!=key||h[4]!=payload.size()||h[5]!=hashBytes(payload))return {};
    return payload;
}
inline std::vector<std::uint8_t> read(const std::filesystem::path& path,std::uint64_t kind,std::uint64_t key,std::size_t maximum) noexcept {
    try {
        std::ifstream in(path,std::ios::binary|std::ios::ate);if(!in)return {};
        const auto size=in.tellg();if(size<static_cast<std::streamoff>(sizeof(Header))||size>static_cast<std::streamoff>(maximum+sizeof(Header)))return {};
        std::vector<std::uint8_t> file(static_cast<std::size_t>(size));in.seekg(0);
        if(!in.read(reinterpret_cast<char*>(file.data()),size))return {};
        auto payload=decode(file,kind,key,maximum);return {payload.begin(),payload.end()};
    } catch (...) { return {}; }
}
inline bool write(const std::filesystem::path& path,std::uint64_t kind,std::uint64_t key,std::span<const std::uint8_t> payload) noexcept {
    try { return atomicWrite(path,encode(kind,key,payload)); } catch (...) { return false; }
}
}
