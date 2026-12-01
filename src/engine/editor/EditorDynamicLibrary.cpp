#include "EditorDynamicLibrary.h"

#if defined(_WIN32)
#include <windows.h>
#else
#include <dlfcn.h>
#endif

namespace engine::editor {

DynamicLibrary::~DynamicLibrary() {
    close();
}

bool DynamicLibrary::open(const std::filesystem::path& path, std::string& outError) {
    close();
#if defined(_WIN32)
    auto nativePath = path;
    nativePath.make_preferred();
    handle_ = LoadLibraryExW(nativePath.c_str(), nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
    if (!handle_) {
        outError = "Could not load dynamic editor module (Windows error " + std::to_string(GetLastError())
            + "): " + path.generic_string();
        return false;
    }
#else
    handle_ = dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
    if (!handle_) {
        const auto* message = dlerror();
        outError = "Could not load dynamic editor module: " + std::string(message ? message : "unknown error")
            + " (" + path.generic_string() + ")";
        return false;
    }
#endif
    outError.clear();
    return true;
}

void* DynamicLibrary::symbol(const char* name) const {
    if (!handle_) {
        return nullptr;
    }
#if defined(_WIN32)
    return reinterpret_cast<void*>(GetProcAddress(static_cast<HMODULE>(handle_), name));
#else
    return dlsym(handle_, name);
#endif
}

void DynamicLibrary::close() {
    if (!handle_) {
        return;
    }
#if defined(_WIN32)
    FreeLibrary(static_cast<HMODULE>(handle_));
#else
    dlclose(handle_);
#endif
    handle_ = nullptr;
}

} // namespace engine::editor
