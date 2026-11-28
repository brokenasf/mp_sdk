#include "dynamic_library.hpp"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <dlfcn.h>
#endif

namespace mp {

DynamicLibrary::~DynamicLibrary() { reset(); }

bool DynamicLibrary::open(const std::filesystem::path& path, std::string& error)
{
    if (handle_ || !path.is_absolute()) {
        error = "An empty library handle and an absolute path are required";
        return false;
    }
#ifdef _WIN32
    handle_ = LoadLibraryExW(path.c_str(), nullptr,
        LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
    if (!handle_) error = "LoadLibraryExW error " + std::to_string(GetLastError());
#else
    handle_ = dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
    if (!handle_) {
        const auto* detail = dlerror();
        error = detail ? detail : "dlopen failed";
    }
#endif
    return handle_ != nullptr;
}

void* DynamicLibrary::find(const char* name) const noexcept
{
    if (!handle_) return nullptr;
#ifdef _WIN32
    const auto symbol = GetProcAddress(static_cast<HMODULE>(handle_), name);
    void* result{};
    static_assert(sizeof(result) == sizeof(symbol));
    if (symbol) std::memcpy(&result, &symbol, sizeof(result));
    return result;
#else
    return dlsym(handle_, name);
#endif
}

void DynamicLibrary::reset() noexcept
{
    if (!handle_) return;
#ifdef _WIN32
    FreeLibrary(static_cast<HMODULE>(handle_));
#else
    dlclose(handle_);
#endif
    handle_ = nullptr;
}

}
