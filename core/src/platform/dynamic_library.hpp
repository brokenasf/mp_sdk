#pragma once

#include <cstring>
#include <filesystem>
#include <string>

namespace mp {

class DynamicLibrary {
public:
    DynamicLibrary() = default;
    ~DynamicLibrary();
    DynamicLibrary(const DynamicLibrary&) = delete;
    DynamicLibrary& operator=(const DynamicLibrary&) = delete;

    bool open(const std::filesystem::path&, std::string& error);
    void reset() noexcept;
    // Keep code mapped if the caller cannot safely stop its native callbacks.
    void retain_until_process_exit() noexcept { handle_ = nullptr; }
    explicit operator bool() const noexcept { return handle_ != nullptr; }

    template<class Function>
    Function function(const char* name) const noexcept
    {
        const auto symbol = find(name);
        Function result{};
        static_assert(sizeof(result) == sizeof(symbol));
        if (symbol) std::memcpy(&result, &symbol, sizeof(result));
        return result;
    }

private:
    void* find(const char* name) const noexcept;
    void* handle_{};
};

}
