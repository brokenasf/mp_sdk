#include <windows.h>

#include <array>
#include <cstdio>
#include <filesystem>

extern "C" __declspec(dllimport) int gta6_run_server(const wchar_t*, int, wchar_t**) noexcept;

int wmain(int argc, wchar_t** argv)
{
    std::array<wchar_t, 32768> executable{};
    const auto length = GetModuleFileNameW(nullptr, executable.data(),
                                           static_cast<DWORD>(executable.size()));
    if (!length || length == executable.size()) {
        std::fputs("Could not resolve the server executable path.\n", stderr);
        return 1;
    }
    const auto config = std::filesystem::path(executable.data()).parent_path() / L"resources.json";
    return gta6_run_server(config.c_str(), argc, argv);
}
